/*
 * NEO Database Engine
 * Schema System Implementation
 *
 * Comptime schema validation — schemas are frozen at definition time.
 * Queries that violate type constraints fail before hitting the CPU.
 */

#include "schema.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ── Init ────────────────────────────────────────────────────────── */

void neo_schema_registry_init(NeoSchemaRegistry *reg) {
    memset(reg, 0, sizeof(NeoSchemaRegistry));
}

/* ── Register ────────────────────────────────────────────────────── */

NeoResult neo_schema_register(NeoSchemaRegistry *reg, const NeoASTNode *node) {
    if (!node || node->kind != NEO_AST_SCHEMA_DEF) {
        return neo_error(NEO_ERR_SCHEMA, "expected SCHEMA_DEF node");
    }

    if (reg->count >= NEO_MAX_SCHEMAS) {
        return neo_error(NEO_ERR_OVERFLOW, "maximum schema count reached (%d)",
                         NEO_MAX_SCHEMAS);
    }

    /* Check for duplicate */
    for (uint32_t i = 0; i < reg->count; i++) {
        if (strcmp(reg->schemas[i].name, node->schema_def.name) == 0) {
            return neo_error(NEO_ERR_DUPLICATE, "schema '%s' already exists",
                             node->schema_def.name);
        }
    }

    NeoSchema *schema = &reg->schemas[reg->count];
    memset(schema, 0, sizeof(NeoSchema));

    /* Copy name */
    strncpy(schema->name, node->schema_def.name, NEO_MAX_IDENTIFIER - 1);

    /* Process fields and compute offsets */
    size_t offset = 0;
    for (uint32_t i = 0; i < node->schema_def.field_count; i++) {
        const NeoFieldDef *src = &node->schema_def.fields[i];
        NeoSchemaField *dst = &schema->fields[i];

        strncpy(dst->name, src->name, NEO_MAX_IDENTIFIER - 1);
        dst->type = src->type;
        dst->array_size = src->array_size;

        size_t elem_size = neo_type_size(src->type);
        if (src->type == NEO_TYPE_STR) {
            /* Strings use fixed 256-byte slots in storage */
            elem_size = 256;
        }

        dst->size = elem_size * (src->array_size > 0 ? src->array_size : 1);

        /* Align offset */
        size_t align = elem_size > 8 ? 8 : elem_size;
        if (align == 0) align = 1;
        offset = (offset + align - 1) & ~(align - 1);
        dst->offset = offset;

        offset += dst->size;
    }

    schema->field_count = node->schema_def.field_count;
    schema->row_size = offset;
    schema->is_frozen = true;

    reg->count++;
    return neo_ok();
}

/* ── Lookup ──────────────────────────────────────────────────────── */

NeoSchema *neo_schema_lookup(NeoSchemaRegistry *reg, const char *name) {
    for (uint32_t i = 0; i < reg->count; i++) {
        if (strcmp(reg->schemas[i].name, name) == 0) {
            return &reg->schemas[i];
        }
    }
    return NULL;
}

/* ── Drop ────────────────────────────────────────────────────────── */

NeoResult neo_schema_drop(NeoSchemaRegistry *reg, const char *name) {
    for (uint32_t i = 0; i < reg->count; i++) {
        if (strcmp(reg->schemas[i].name, name) == 0) {
            /* Shift remaining schemas down */
            for (uint32_t j = i; j < reg->count - 1; j++) {
                reg->schemas[j] = reg->schemas[j + 1];
            }
            reg->count--;
            return neo_ok();
        }
    }
    return neo_error(NEO_ERR_NOT_FOUND, "schema '%s' not found", name);
}

/* ── Validate Value ──────────────────────────────────────────────── */

NeoResult neo_schema_validate_value(const NeoSchemaField *field, const NeoValue *value) {
    if (!field || !value) {
        return neo_error(NEO_ERR_INVALID, "null field or value");
    }

    /* Allow integer types to be used interchangeably (auto-coerce) */
    bool numeric_src = (value->type >= NEO_TYPE_U8 && value->type <= NEO_TYPE_I64) ||
                       value->type == NEO_TYPE_F32 || value->type == NEO_TYPE_F64;
    bool numeric_dst = (field->type >= NEO_TYPE_U8 && field->type <= NEO_TYPE_I64) ||
                       field->type == NEO_TYPE_F32 || field->type == NEO_TYPE_F64;

    if (numeric_src && numeric_dst) {
        return neo_ok(); /* numeric coercion allowed */
    }

    if (value->type != field->type) {
        return neo_error(NEO_ERR_TYPE,
            "type mismatch for field '%s': expected %s, got %s",
            field->name, neo_type_name(field->type), neo_type_name(value->type));
    }

    return neo_ok();
}

/* ── Validate Row ────────────────────────────────────────────────── */

NeoResult neo_schema_validate_row(const NeoSchema *schema, const NeoValue *values,
                                   uint32_t count) {
    if (count != schema->field_count) {
        return neo_error(NEO_ERR_SCHEMA_MISMATCH,
            "expected %u values, got %u for node '%s'",
            schema->field_count, count, schema->name);
    }

    for (uint32_t i = 0; i < count; i++) {
        NeoResult r = neo_schema_validate_value(&schema->fields[i], &values[i]);
        if (r.status != NEO_OK) return r;
    }

    return neo_ok();
}

/* ── Validate Fields ─────────────────────────────────────────────── */

NeoResult neo_schema_validate_fields(const NeoSchema *schema, char **names,
                                      uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (neo_schema_field_index(schema, names[i]) < 0) {
            return neo_error(NEO_ERR_NOT_FOUND,
                "field '%s' not found in node '%s'", names[i], schema->name);
        }
    }
    return neo_ok();
}

/* ── Field Index ─────────────────────────────────────────────────── */

int neo_schema_field_index(const NeoSchema *schema, const char *name) {
    for (uint32_t i = 0; i < schema->field_count; i++) {
        if (strcmp(schema->fields[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* ── Print ───────────────────────────────────────────────────────── */

void neo_schema_print(const NeoSchema *schema, FILE *out) {
    fprintf(out, "Node %s {\n", schema->name);
    for (uint32_t i = 0; i < schema->field_count; i++) {
        const NeoSchemaField *f = &schema->fields[i];
        fprintf(out, "  %s: %s", f->name, neo_type_name(f->type));
        if (f->array_size > 0) fprintf(out, "[%u]", f->array_size);
        fprintf(out, "  (offset=%zu, size=%zu)\n", f->offset, f->size);
    }
    fprintf(out, "} (row_size=%zu)\n", schema->row_size);
}

void neo_schema_list(const NeoSchemaRegistry *reg, FILE *out) {
    if (reg->count == 0) {
        fprintf(out, "No nodes defined.\n");
        return;
    }
    fprintf(out, "Nodes (%u):\n", reg->count);
    for (uint32_t i = 0; i < reg->count; i++) {
        fprintf(out, "  %-20s  %u fields  row_size=%zu\n",
                reg->schemas[i].name,
                reg->schemas[i].field_count,
                reg->schemas[i].row_size);
    }
}
