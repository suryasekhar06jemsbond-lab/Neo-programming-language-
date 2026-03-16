/*
 * NEO Database Engine
 * Zero-Copy Storage Engine Implementation
 *
 * Uses mmap for direct memory-mapped I/O — no buffer copies.
 * Column-oriented storage: each field gets its own file.
 * Data flows directly from disk to CPU registers.
 */

#define _DEFAULT_SOURCE
#include "storage.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <errno.h>
#include <dirent.h>

#define INITIAL_CAPACITY 4096  /* initial rows per column file */
#define STR_SLOT_SIZE    256   /* fixed string slot size       */

/* ── Helpers ─────────────────────────────────────────────────────── */

static NeoResult ensure_dir(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) return neo_ok();
        return neo_error(NEO_ERR_IO, "'%s' exists but is not a directory", path);
    }
    if (mkdir(path, 0755) != 0) {
        return neo_error(NEO_ERR_IO, "cannot create directory '%s': %s",
                         path, strerror(errno));
    }
    return neo_ok();
}

static size_t column_elem_size(const NeoSchemaField *field) {
    if (field->type == NEO_TYPE_STR) return STR_SLOT_SIZE;
    size_t base = neo_type_size(field->type);
    return base * (field->array_size > 0 ? field->array_size : 1);
}

/* ── Column File Operations ──────────────────────────────────────── */

static NeoResult column_open(NeoColumnFile *col, const char *path, size_t elem_size) {
    col->elem_size = elem_size;
    strncpy(col->path, path, sizeof(col->path) - 1);

    /* Open or create the file */
    col->fd = open(path, O_RDWR | O_CREAT, 0644);
    if (col->fd < 0) {
        return neo_error(NEO_ERR_IO, "cannot open '%s': %s", path, strerror(errno));
    }

    /* Get current file size */
    struct stat st;
    if (fstat(col->fd, &st) != 0) {
        close(col->fd);
        return neo_error(NEO_ERR_IO, "fstat failed on '%s': %s", path, strerror(errno));
    }

    /* Determine row count from existing data */
    if (st.st_size > 0 && elem_size > 0) {
        col->row_count = (uint64_t)(st.st_size / elem_size);
    } else {
        col->row_count = 0;
    }

    /* Set initial capacity */
    col->capacity = INITIAL_CAPACITY;
    if (col->row_count > col->capacity) {
        col->capacity = col->row_count * 2;
    }

    /* Extend file to capacity */
    col->map_size = col->capacity * elem_size;
    if (col->map_size == 0) col->map_size = NEO_PAGE_SIZE;

    if (ftruncate(col->fd, (off_t)col->map_size) != 0) {
        close(col->fd);
        return neo_error(NEO_ERR_IO, "ftruncate failed on '%s': %s",
                         path, strerror(errno));
    }

    /* mmap the file — zero-copy direct access */
    col->map = mmap(NULL, col->map_size, PROT_READ | PROT_WRITE,
                    MAP_SHARED, col->fd, 0);
    if (col->map == MAP_FAILED) {
        col->map = NULL;
        close(col->fd);
        return neo_error(NEO_ERR_MMAP, "mmap failed on '%s': %s",
                         path, strerror(errno));
    }

    return neo_ok();
}

static NeoResult column_grow(NeoColumnFile *col) {
    size_t new_cap = col->capacity * 2;
    size_t new_size = new_cap * col->elem_size;

    /* Unmap current region */
    if (col->map) {
        munmap(col->map, col->map_size);
        col->map = NULL;
    }

    /* Extend file */
    if (ftruncate(col->fd, (off_t)new_size) != 0) {
        return neo_error(NEO_ERR_IO, "ftruncate failed: %s", strerror(errno));
    }

    /* Re-map */
    col->map = mmap(NULL, new_size, PROT_READ | PROT_WRITE,
                    MAP_SHARED, col->fd, 0);
    if (col->map == MAP_FAILED) {
        col->map = NULL;
        return neo_error(NEO_ERR_MMAP, "mmap failed after grow: %s", strerror(errno));
    }

    col->capacity = new_cap;
    col->map_size = new_size;
    return neo_ok();
}

static void column_close(NeoColumnFile *col) {
    if (col->map) {
        /* Truncate file to actual data size */
        size_t actual_size = col->row_count * col->elem_size;
        munmap(col->map, col->map_size);
        if (col->fd >= 0 && actual_size > 0) {
            ftruncate(col->fd, (off_t)actual_size);
        }
        col->map = NULL;
    }
    if (col->fd >= 0) {
        close(col->fd);
        col->fd = -1;
    }
}

/* ── Storage Init ────────────────────────────────────────────────── */

NeoResult neo_storage_init(NeoStorage *storage, const char *base_path) {
    memset(storage, 0, sizeof(NeoStorage));
    strncpy(storage->base_path, base_path, sizeof(storage->base_path) - 1);
    return ensure_dir(base_path);
}

/* ── Create Table ────────────────────────────────────────────────── */

NeoResult neo_storage_create_table(NeoStorage *storage, NeoSchema *schema) {
    if (storage->table_count >= NEO_MAX_TABLES) {
        return neo_error(NEO_ERR_OVERFLOW, "maximum table count reached");
    }

    /* Check for duplicate */
    if (neo_storage_find_table(storage, schema->name)) {
        return neo_error(NEO_ERR_DUPLICATE, "table '%s' already exists", schema->name);
    }

    /* Create table directory */
    char dir_path[512];
    snprintf(dir_path, sizeof(dir_path), "%s/%s", storage->base_path, schema->name);
    NeoResult r = ensure_dir(dir_path);
    if (r.status != NEO_OK) return r;

    /* Initialize table */
    NeoTable *table = &storage->tables[storage->table_count];
    memset(table, 0, sizeof(NeoTable));
    strncpy(table->name, schema->name, NEO_MAX_IDENTIFIER - 1);
    strncpy(table->dir_path, dir_path, sizeof(table->dir_path) - 1);
    table->schema = schema;
    table->column_count = schema->field_count;
    table->row_count = 0;

    /* Create column files */
    table->columns = (NeoColumnFile *)neo_calloc(schema->field_count,
                                                  sizeof(NeoColumnFile));

    for (uint32_t i = 0; i < schema->field_count; i++) {
        char col_path[512];
        snprintf(col_path, sizeof(col_path), "%s/%s.col",
                 dir_path, schema->fields[i].name);

        size_t elem = column_elem_size(&schema->fields[i]);
        r = column_open(&table->columns[i], col_path, elem);
        if (r.status != NEO_OK) {
            /* Cleanup on failure */
            for (uint32_t j = 0; j < i; j++) {
                column_close(&table->columns[j]);
            }
            free(table->columns);
            return r;
        }
    }

    /* Sync row count from first column */
    if (schema->field_count > 0) {
        table->row_count = table->columns[0].row_count;
    }

    storage->table_count++;

    /* Save schema metadata */
    char meta_path[512];
    snprintf(meta_path, sizeof(meta_path), "%s/schema.meta", dir_path);
    FILE *f = fopen(meta_path, "w");
    if (f) {
        fprintf(f, "%s\n", schema->name);
        fprintf(f, "%u\n", schema->field_count);
        for (uint32_t i = 0; i < schema->field_count; i++) {
            fprintf(f, "%s %s %u\n",
                    schema->fields[i].name,
                    neo_type_name(schema->fields[i].type),
                    schema->fields[i].array_size);
        }
        fclose(f);
    }

    return neo_ok();
}

/* ── Open Table ──────────────────────────────────────────────────── */

NeoResult neo_storage_open_table(NeoStorage *storage, const char *name,
                                  NeoSchema *schema) {
    if (neo_storage_find_table(storage, name)) {
        return neo_ok(); /* already open */
    }
    return neo_storage_create_table(storage, schema);
}

/* ── Find Table ──────────────────────────────────────────────────── */

NeoTable *neo_storage_find_table(NeoStorage *storage, const char *name) {
    for (uint32_t i = 0; i < storage->table_count; i++) {
        if (strcmp(storage->tables[i].name, name) == 0) {
            return &storage->tables[i];
        }
    }
    return NULL;
}

/* ── Drop Table ──────────────────────────────────────────────────── */

NeoResult neo_storage_drop_table(NeoStorage *storage, const char *name) {
    for (uint32_t i = 0; i < storage->table_count; i++) {
        if (strcmp(storage->tables[i].name, name) == 0) {
            NeoTable *table = &storage->tables[i];

            /* Close and remove column files */
            for (uint32_t j = 0; j < table->column_count; j++) {
                column_close(&table->columns[j]);
                unlink(table->columns[j].path);
            }
            free(table->columns);

            /* Remove metadata */
            char meta_path[512];
            snprintf(meta_path, sizeof(meta_path), "%s/schema.meta", table->dir_path);
            unlink(meta_path);
            rmdir(table->dir_path);

            /* Shift remaining tables */
            for (uint32_t j = i; j < storage->table_count - 1; j++) {
                storage->tables[j] = storage->tables[j + 1];
            }
            storage->table_count--;
            return neo_ok();
        }
    }
    return neo_error(NEO_ERR_NOT_FOUND, "table '%s' not found", name);
}

/* ── Insert ──────────────────────────────────────────────────────── */

NeoResult neo_storage_insert(NeoTable *table, const NeoValue *values,
                              uint32_t count) {
    if (count != table->column_count) {
        return neo_error(NEO_ERR_SCHEMA_MISMATCH,
            "expected %u values, got %u", table->column_count, count);
    }

    uint64_t row = table->row_count;

    /* Write each value to its column */
    for (uint32_t i = 0; i < count; i++) {
        NeoColumnFile *col = &table->columns[i];

        /* Grow column if needed */
        if (row >= col->capacity) {
            NeoResult r = column_grow(col);
            if (r.status != NEO_OK) return r;
        }

        uint8_t *dest = (uint8_t *)col->map + row * col->elem_size;
        const NeoSchemaField *field = &table->schema->fields[i];

        switch (field->type) {
            case NEO_TYPE_U8:   *(uint8_t *)dest  = (uint8_t)values[i].as_u8; break;
            case NEO_TYPE_U16:  *(uint16_t *)dest = (uint16_t)values[i].as_u16; break;
            case NEO_TYPE_U32:  *(uint32_t *)dest = (uint32_t)values[i].as_u32; break;
            case NEO_TYPE_U64:  *(uint64_t *)dest = values[i].as_u64; break;
            case NEO_TYPE_I8:   *(int8_t *)dest   = (int8_t)values[i].as_i8; break;
            case NEO_TYPE_I16:  *(int16_t *)dest  = (int16_t)values[i].as_i16; break;
            case NEO_TYPE_I32:  *(int32_t *)dest  = (int32_t)values[i].as_i32; break;
            case NEO_TYPE_I64:  *(int64_t *)dest  = values[i].as_i64; break;
            case NEO_TYPE_F32:  *(float *)dest    = values[i].as_f32; break;
            case NEO_TYPE_F64:  *(double *)dest   = values[i].as_f64; break;
            case NEO_TYPE_BOOL: *(uint8_t *)dest  = values[i].as_bool ? 1 : 0; break;
            case NEO_TYPE_STR:
                memset(dest, 0, STR_SLOT_SIZE);
                if (values[i].as_str) {
                    strncpy((char *)dest, values[i].as_str, STR_SLOT_SIZE - 1);
                }
                break;
            default:
                return neo_error(NEO_ERR_TYPE, "unsupported type for insert");
        }

        col->row_count = row + 1;
    }

    table->row_count = row + 1;
    return neo_ok();
}

/* ── Read Row (zero-copy pointers into mmap) ─────────────────────── */

NeoResult neo_storage_read_row(const NeoTable *table, uint64_t row_idx,
                                NeoValue *out_values) {
    if (row_idx >= table->row_count) {
        return neo_error(NEO_ERR_NOT_FOUND, "row %lu out of range (max %lu)",
                         (unsigned long)row_idx, (unsigned long)table->row_count);
    }

    for (uint32_t i = 0; i < table->column_count; i++) {
        NeoResult r = neo_storage_read_field(table, row_idx, i, &out_values[i]);
        if (r.status != NEO_OK) return r;
    }

    return neo_ok();
}

/* ── Read Field ──────────────────────────────────────────────────── */

NeoResult neo_storage_read_field(const NeoTable *table, uint64_t row_idx,
                                  uint32_t field_idx, NeoValue *out) {
    if (row_idx >= table->row_count) {
        return neo_error(NEO_ERR_NOT_FOUND, "row out of range");
    }
    if (field_idx >= table->column_count) {
        return neo_error(NEO_ERR_NOT_FOUND, "field index out of range");
    }

    const NeoColumnFile *col = &table->columns[field_idx];
    const NeoSchemaField *field = &table->schema->fields[field_idx];
    const uint8_t *src = (const uint8_t *)col->map + row_idx * col->elem_size;

    memset(out, 0, sizeof(NeoValue));
    out->type = field->type;

    switch (field->type) {
        case NEO_TYPE_U8:   out->as_u8   = *(const uint8_t *)src;  break;
        case NEO_TYPE_U16:  out->as_u16  = *(const uint16_t *)src; break;
        case NEO_TYPE_U32:  out->as_u32  = *(const uint32_t *)src; break;
        case NEO_TYPE_U64:  out->as_u64  = *(const uint64_t *)src; break;
        case NEO_TYPE_I8:   out->as_i8   = *(const int8_t *)src;   break;
        case NEO_TYPE_I16:  out->as_i16  = *(const int16_t *)src;  break;
        case NEO_TYPE_I32:  out->as_i32  = *(const int32_t *)src;  break;
        case NEO_TYPE_I64:  out->as_i64  = *(const int64_t *)src;  break;
        case NEO_TYPE_F32:  out->as_f32  = *(const float *)src;    break;
        case NEO_TYPE_F64:  out->as_f64  = *(const double *)src;   break;
        case NEO_TYPE_BOOL: out->as_bool = *(const uint8_t *)src != 0; break;
        case NEO_TYPE_STR:
            out->as_str = neo_strdup((const char *)src);
            break;
        default:
            return neo_error(NEO_ERR_TYPE, "unsupported type for read");
    }

    return neo_ok();
}

/* ── Delete ──────────────────────────────────────────────────────── */

NeoResult neo_storage_delete(NeoTable *table, const uint64_t *row_indices,
                              uint32_t count) {
    if (count == 0) return neo_ok();

    /* Simple approach: compact by removing deleted rows.
     * For production, a deletion bitmap would be more efficient. */

    /* Sort indices in descending order to delete from end first */
    uint64_t *sorted = (uint64_t *)neo_malloc(count * sizeof(uint64_t));
    memcpy(sorted, row_indices, count * sizeof(uint64_t));

    /* Simple insertion sort (count is typically small) */
    for (uint32_t i = 1; i < count; i++) {
        uint64_t key = sorted[i];
        int j = (int)i - 1;
        while (j >= 0 && sorted[j] < key) {
            sorted[j + 1] = sorted[j];
            j--;
        }
        sorted[j + 1] = key;
    }

    /* Delete from highest index to lowest */
    for (uint32_t d = 0; d < count; d++) {
        uint64_t idx = sorted[d];
        if (idx >= table->row_count) continue;

        /* Shift data in each column */
        for (uint32_t c = 0; c < table->column_count; c++) {
            NeoColumnFile *col = &table->columns[c];
            uint8_t *base = (uint8_t *)col->map;
            size_t elem = col->elem_size;

            if (idx < table->row_count - 1) {
                memmove(base + idx * elem,
                        base + (idx + 1) * elem,
                        (table->row_count - idx - 1) * elem);
            }

            col->row_count--;
        }
        table->row_count--;
    }

    free(sorted);
    return neo_ok();
}

/* ── Row Count ───────────────────────────────────────────────────── */

uint64_t neo_storage_row_count(const NeoTable *table) {
    return table ? table->row_count : 0;
}

/* ── Sync ────────────────────────────────────────────────────────── */

NeoResult neo_storage_sync(NeoStorage *storage) {
    for (uint32_t i = 0; i < storage->table_count; i++) {
        NeoTable *table = &storage->tables[i];
        for (uint32_t j = 0; j < table->column_count; j++) {
            if (table->columns[j].map) {
                msync(table->columns[j].map, table->columns[j].map_size, MS_SYNC);
            }
        }
    }
    return neo_ok();
}

/* ── Shutdown ────────────────────────────────────────────────────── */

void neo_storage_shutdown(NeoStorage *storage) {
    for (uint32_t i = 0; i < storage->table_count; i++) {
        NeoTable *table = &storage->tables[i];
        for (uint32_t j = 0; j < table->column_count; j++) {
            column_close(&table->columns[j]);
        }
        free(table->columns);
        table->columns = NULL;
    }
    storage->table_count = 0;
}

/* ── Load All ────────────────────────────────────────────────────── */

NeoResult neo_storage_load_all(NeoStorage *storage, NeoSchemaRegistry *reg) {
    DIR *dir = opendir(storage->base_path);
    if (!dir) return neo_ok(); /* no data directory yet */

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;

        char meta_path[512];
        snprintf(meta_path, sizeof(meta_path), "%s/%s/schema.meta",
                 storage->base_path, entry->d_name);

        FILE *f = fopen(meta_path, "r");
        if (!f) continue;

        char name[NEO_MAX_IDENTIFIER];
        uint32_t field_count;
        if (fscanf(f, "%255s %u", name, &field_count) != 2) {
            fclose(f);
            continue;
        }

        /* Build schema from metadata if not already registered */
        NeoSchema *schema = neo_schema_lookup(reg, name);
        if (!schema) {
            /* Create a temporary AST node for registration */
            NeoASTNode *node = neo_ast_new(NEO_AST_SCHEMA_DEF, 0, 0);
            node->schema_def.name = neo_strdup(name);
            node->schema_def.field_count = field_count;
            node->schema_def.fields = (NeoFieldDef *)neo_calloc(field_count,
                                                                  sizeof(NeoFieldDef));

            for (uint32_t i = 0; i < field_count; i++) {
                char fname[NEO_MAX_IDENTIFIER];
                char tname[32];
                uint32_t arr_size;
                if (fscanf(f, "%255s %31s %u", fname, tname, &arr_size) != 3) break;
                node->schema_def.fields[i].name = neo_strdup(fname);
                node->schema_def.fields[i].type = neo_type_from_string(tname);
                node->schema_def.fields[i].array_size = arr_size;
            }

            neo_schema_register(reg, node);
            schema = neo_schema_lookup(reg, name);
            neo_ast_free(node);
        }

        fclose(f);

        if (schema) {
            neo_storage_open_table(storage, name, schema);
        }
    }

    closedir(dir);
    return neo_ok();
}
