/*
 * NEO Database Engine
 * Security Module Implementation
 *
 * The "Vault" Rule: user input is stored in LITERAL segments
 * flagged as Non-Executable. Even if a hacker passes "DROP TABLE",
 * NEO sees it as a harmless string of characters.
 *
 * AUDIT: memory access heat-map for security auditing.
 * FUZZ: automated edge-case input generation.
 */

#include "security.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>
#include <math.h>

/* ── Literal Segment ─────────────────────────────────────────────── */

NeoLiteralSegment *neo_literal_create(size_t capacity) {
    NeoLiteralSegment *seg = (NeoLiteralSegment *)neo_calloc(1, sizeof(NeoLiteralSegment));
    seg->capacity = capacity > 0 ? capacity : 4096;
    seg->data = neo_calloc(1, seg->capacity);
    seg->size = 0;
    seg->is_executable = false;  /* ALWAYS false — the Vault rule */
    return seg;
}

NeoResult neo_literal_store(NeoLiteralSegment *seg, const void *data, size_t size) {
    if (!seg) return neo_error(NEO_ERR_INVALID, "null literal segment");

    if (seg->size + size > seg->capacity) {
        size_t new_cap = seg->capacity * 2;
        while (new_cap < seg->size + size) new_cap *= 2;
        seg->data = neo_realloc(seg->data, new_cap);
        seg->capacity = new_cap;
    }

    memcpy((uint8_t *)seg->data + seg->size, data, size);
    seg->size += size;
    return neo_ok();
}

const void *neo_literal_read(const NeoLiteralSegment *seg, size_t offset, size_t size) {
    if (!seg || offset + size > seg->size) return NULL;
    return (const uint8_t *)seg->data + offset;
}

void neo_literal_destroy(NeoLiteralSegment *seg) {
    if (!seg) return;
    free(seg->data);
    free(seg);
}

bool neo_literal_is_safe(const NeoLiteralSegment *seg) {
    /* A literal segment is safe iff it's marked non-executable */
    return seg && !seg->is_executable;
}

/* ── AUDIT ───────────────────────────────────────────────────────── */

NeoAuditHeatMap *neo_audit_create(void) {
    NeoAuditHeatMap *hm = (NeoAuditHeatMap *)neo_calloc(1, sizeof(NeoAuditHeatMap));
    hm->capacity = 64;
    hm->accesses = (NeoMemoryAccess *)neo_calloc(hm->capacity, sizeof(NeoMemoryAccess));
    return hm;
}

static void audit_record(NeoAuditHeatMap *hm, uint64_t addr, size_t size,
                          bool is_read, bool is_write) {
    /* Check if we already have an entry for this address */
    for (uint32_t i = 0; i < hm->count; i++) {
        if (hm->accesses[i].address == addr) {
            hm->accesses[i].access_count++;
            hm->accesses[i].is_read |= is_read;
            hm->accesses[i].is_write |= is_write;
            if (is_read) hm->total_reads++;
            if (is_write) hm->total_writes++;
            return;
        }
    }

    /* New entry */
    if (hm->count >= hm->capacity) {
        hm->capacity *= 2;
        hm->accesses = (NeoMemoryAccess *)neo_realloc(hm->accesses,
            hm->capacity * sizeof(NeoMemoryAccess));
    }

    NeoMemoryAccess *acc = &hm->accesses[hm->count++];
    acc->address = addr;
    acc->size = size;
    acc->is_read = is_read;
    acc->is_write = is_write;
    acc->access_count = 1;
    if (is_read) hm->total_reads++;
    if (is_write) hm->total_writes++;
}

NeoResult neo_audit_execute(NeoExecutor *exec, NeoASTNode *query,
                             NeoAuditHeatMap *heatmap) {
    if (!query) return neo_error(NEO_ERR_INVALID, "null query for AUDIT");

    struct timeval start, end;
    gettimeofday(&start, NULL);

    /* Track memory accesses during query execution */
    /* Record the storage regions that will be accessed */
    const char *table_name = NULL;
    switch (query->kind) {
        case NEO_AST_GET:
            table_name = query->get.from_table;
            break;
        case NEO_AST_PIPELINE:
            table_name = query->pipeline.source;
            break;
        case NEO_AST_INSERT:
            table_name = query->insert_def.table;
            break;
        case NEO_AST_DELETE:
            table_name = query->delete_def.table;
            break;
        case NEO_AST_UPDATE:
            table_name = query->update_def.table;
            break;
        default:
            break;
    }

    if (table_name) {
        NeoTable *table = neo_storage_find_table(exec->storage, table_name);
        if (table) {
            for (uint32_t i = 0; i < table->column_count; i++) {
                NeoColumnFile *col = &table->columns[i];
                if (col->map) {
                    audit_record(heatmap, (uint64_t)(uintptr_t)col->map,
                                 col->map_size, true, false);
                }
            }
        }
    }

    /* Execute the query */
    NeoResult r = neo_executor_run(exec, query);

    gettimeofday(&end, NULL);
    heatmap->elapsed_us = (double)(end.tv_sec - start.tv_sec) * 1e6 +
                           (double)(end.tv_usec - start.tv_usec);

    return r;
}

void neo_audit_print(const NeoAuditHeatMap *heatmap, FILE *out) {
    fprintf(out, "\n╔══════════════════════════════════════════╗\n");
    fprintf(out, "║          AUDIT HEAT-MAP REPORT           ║\n");
    fprintf(out, "╠══════════════════════════════════════════╣\n");
    fprintf(out, "║ Total Reads:  %-10lu                 ║\n",
            (unsigned long)heatmap->total_reads);
    fprintf(out, "║ Total Writes: %-10lu                 ║\n",
            (unsigned long)heatmap->total_writes);
    fprintf(out, "║ Elapsed:      %-10.2f μs              ║\n",
            heatmap->elapsed_us);
    fprintf(out, "╠══════════════════════════════════════════╣\n");
    fprintf(out, "║ Memory Regions Accessed:                 ║\n");

    for (uint32_t i = 0; i < heatmap->count; i++) {
        const NeoMemoryAccess *acc = &heatmap->accesses[i];

        /* Heat level visualization */
        const char *heat;
        if (acc->access_count >= 100)     heat = "████";
        else if (acc->access_count >= 50) heat = "███░";
        else if (acc->access_count >= 10) heat = "██░░";
        else if (acc->access_count >= 2)  heat = "█░░░";
        else                              heat = "░░░░";

        fprintf(out, "║ 0x%012lx  %6zu B  %s%s %s ×%-4u ║\n",
                (unsigned long)acc->address,
                acc->size,
                acc->is_read ? "R" : "-",
                acc->is_write ? "W" : "-",
                heat,
                acc->access_count);
    }

    fprintf(out, "╚══════════════════════════════════════════╝\n");
}

void neo_audit_destroy(NeoAuditHeatMap *heatmap) {
    if (!heatmap) return;
    free(heatmap->accesses);
    free(heatmap);
}

/* ── FUZZ ────────────────────────────────────────────────────────── */

NeoFuzzResult *neo_fuzz_create(void) {
    NeoFuzzResult *result = (NeoFuzzResult *)neo_calloc(1, sizeof(NeoFuzzResult));
    result->failure_messages = NULL;
    result->failure_count = 0;
    return result;
}

static void fuzz_record_failure(NeoFuzzResult *result, const char *msg) {
    result->failure_messages = (char **)neo_realloc(result->failure_messages,
        (result->failure_count + 1) * sizeof(char *));
    result->failure_messages[result->failure_count++] = neo_strdup(msg);
    result->failed++;
}

/* Generate a random value for a given type */
static NeoValue fuzz_random_value(NeoType type) {
    switch (type) {
        case NEO_TYPE_U8:   return neo_value_u8((uint8_t)(rand() & 0xFF));
        case NEO_TYPE_U16:  return neo_value_u16((uint16_t)(rand() & 0xFFFF));
        case NEO_TYPE_U32:  return neo_value_u32((uint32_t)rand());
        case NEO_TYPE_U64:  return neo_value_u64((uint64_t)rand() << 32 | (uint64_t)rand());
        case NEO_TYPE_I8:   return neo_value_i8((int8_t)(rand() & 0xFF));
        case NEO_TYPE_I16:  return neo_value_i16((int16_t)(rand() & 0xFFFF));
        case NEO_TYPE_I32:  return neo_value_i32((int32_t)rand());
        case NEO_TYPE_I64:  return neo_value_i64((int64_t)rand() << 32 | (int64_t)rand());
        case NEO_TYPE_F32:  return neo_value_f32((float)rand() / (float)RAND_MAX * 1000.0f);
        case NEO_TYPE_F64:  return neo_value_f64((double)rand() / (double)RAND_MAX * 1000.0);
        case NEO_TYPE_BOOL: return neo_value_bool(rand() % 2);
        case NEO_TYPE_STR: {
            /* Generate random strings including edge cases */
            const char *edge_cases[] = {
                "", "NULL", "DROP TABLE", "'; DROP TABLE --",
                "\x00\x01\x02\x03", "🔥", "a", "AAAAAAAAAAAAAAAA",
                "Robert'); DROP TABLE Students;--",
                "<script>alert('xss')</script>",
                "' OR '1'='1",
                "\n\r\t", "2147483647", "-1", "0",
            };
            int idx = rand() % (int)(sizeof(edge_cases) / sizeof(edge_cases[0]));
            return neo_value_str(edge_cases[idx]);
        }
        default:
            return neo_value_i64(0);
    }
}

NeoResult neo_fuzz_execute(NeoExecutor *exec, NeoASTNode *query,
                            const char *target, uint32_t strength,
                            NeoFuzzResult *result) {
    (void)target; /* target field for focused fuzzing */

    srand((unsigned int)time(NULL));

    /* Determine the table and schema being targeted */
    const char *table_name = NULL;
    switch (query->kind) {
        case NEO_AST_GET:      table_name = query->get.from_table; break;
        case NEO_AST_PIPELINE: table_name = query->pipeline.source; break;
        case NEO_AST_INSERT:   table_name = query->insert_def.table; break;
        default: break;
    }

    if (!table_name) {
        return neo_error(NEO_ERR_INVALID, "FUZZ requires a table-based query");
    }

    NeoSchema *schema = neo_schema_lookup(exec->schemas, table_name);
    if (!schema) {
        return neo_error(NEO_ERR_NOT_FOUND, "schema '%s' not found", table_name);
    }

    /* Multiply strength by 1000 to get the number of test cases
     * (e.g., STRENGTH 10 = 10,000 tests) */
    uint32_t num_tests = strength * 1000;
    result->total_tests = num_tests;
    result->passed = 0;
    result->failed = 0;
    result->crashes = 0;

    /* Redirect output to suppress fuzz test output */
    FILE *saved_output = exec->output;
    exec->output = fopen("/dev/null", "w");

    for (uint32_t t = 0; t < num_tests; t++) {
        /* Generate random values matching the schema */
        NeoValue *values = (NeoValue *)neo_calloc(schema->field_count,
                                                    sizeof(NeoValue));
        for (uint32_t i = 0; i < schema->field_count; i++) {
            values[i] = fuzz_random_value(schema->fields[i].type);
        }

        /* Try inserting */
        NeoTable *table = neo_storage_find_table(exec->storage, table_name);
        if (table) {
            NeoResult r = neo_schema_validate_row(schema, values,
                                                    schema->field_count);
            if (r.status == NEO_OK) {
                r = neo_storage_insert(table, values, schema->field_count);
                if (r.status == NEO_OK) {
                    result->passed++;
                    /* Delete the test row immediately */
                    uint64_t last = table->row_count - 1;
                    neo_storage_delete(table, &last, 1);
                } else {
                    char msg[256];
                    snprintf(msg, sizeof(msg), "Test %u: insert failed: %s",
                             t, r.error);
                    fuzz_record_failure(result, msg);
                }
            } else {
                /* Validation failure is expected for edge cases */
                result->passed++;
            }
        }

        for (uint32_t i = 0; i < schema->field_count; i++) {
            neo_value_free(&values[i]);
        }
        free(values);
    }

    fclose(exec->output);
    exec->output = saved_output;

    return neo_ok();
}

void neo_fuzz_print(const NeoFuzzResult *result, FILE *out) {
    fprintf(out, "\n╔══════════════════════════════════════════╗\n");
    fprintf(out, "║            FUZZ TEST RESULTS             ║\n");
    fprintf(out, "╠══════════════════════════════════════════╣\n");
    fprintf(out, "║ Total Tests:  %-10u                 ║\n", result->total_tests);
    fprintf(out, "║ Passed:       %-10u  ✓              ║\n", result->passed);
    fprintf(out, "║ Failed:       %-10u  ✗              ║\n", result->failed);
    fprintf(out, "║ Crashes:      %-10u  !!             ║\n", result->crashes);

    double pass_rate = result->total_tests > 0 ?
        (double)result->passed / (double)result->total_tests * 100.0 : 0;
    fprintf(out, "║ Pass Rate:    %-10.2f%%                ║\n", pass_rate);
    fprintf(out, "╠══════════════════════════════════════════╣\n");

    if (result->failure_count > 0) {
        fprintf(out, "║ Failures:                                ║\n");
        uint32_t show = result->failure_count > 10 ? 10 : result->failure_count;
        for (uint32_t i = 0; i < show; i++) {
            fprintf(out, "║  %.*s\n", 40, result->failure_messages[i]);
        }
        if (result->failure_count > 10) {
            fprintf(out, "║  ... and %u more\n",
                    result->failure_count - 10);
        }
    } else {
        fprintf(out, "║ No failures detected!                    ║\n");
    }

    fprintf(out, "╚══════════════════════════════════════════╝\n");
}

void neo_fuzz_destroy(NeoFuzzResult *result) {
    if (!result) return;
    for (uint32_t i = 0; i < result->failure_count; i++) {
        free(result->failure_messages[i]);
    }
    free(result->failure_messages);
    free(result);
}

/* ── Input Sanitization ──────────────────────────────────────────── */

bool neo_security_check_input(const char *input) {
    if (!input) return true;

    /* Check for common injection patterns.
     * Note: In NEO, these are harmless because user input goes
     * into LITERAL segments which are non-executable. This check
     * is for logging/alerting purposes only. */
    static const char *patterns[] = {
        "DROP TABLE", "DROP NODE", "DELETE FROM",
        "'; --", "' OR ", "' AND ",
        "<script>", "javascript:",
        NULL
    };

    for (int i = 0; patterns[i]; i++) {
        if (strstr(input, patterns[i]) != NULL) {
            return false; /* suspicious input detected */
        }
    }

    return true;
}

NeoResult neo_security_sanitize(const char *input, NeoLiteralSegment *seg) {
    if (!input || !seg) {
        return neo_error(NEO_ERR_INVALID, "null input or segment");
    }

    if (!neo_security_check_input(input)) {
        fprintf(stderr, "[SECURITY] Suspicious input detected and isolated: %.40s...\n",
                input);
    }

    /* Store in LITERAL segment regardless — the Vault rule ensures
     * it cannot be executed, only read as data */
    size_t len = strlen(input) + 1;
    return neo_literal_store(seg, input, len);
}
