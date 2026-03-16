/*
 * NEO Database Engine
 * Query Executor Implementation
 *
 * Executes AST nodes against the storage engine.
 * Pipeline operations: SIFT → TENSOR → NORMALIZE → GET
 * Uses arena allocators for per-query memory management.
 */

#include "executor.h"
#include "security.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <float.h>

/* ── Init / Destroy ──────────────────────────────────────────────── */

void neo_executor_init(NeoExecutor *exec, NeoSchemaRegistry *schemas,
                       NeoStorage *storage, FILE *output) {
    memset(exec, 0, sizeof(NeoExecutor));
    exec->schemas = schemas;
    exec->storage = storage;
    exec->output = output ? output : stdout;
    exec->arena = NULL;
    exec->verbose = false;
}

void neo_executor_destroy(NeoExecutor *exec) {
    if (exec->arena) {
        neo_arena_destroy(exec->arena);
        exec->arena = NULL;
    }
}

/* ── Result Set Helpers ──────────────────────────────────────────── */

static NeoResultSet *resultset_new(uint32_t field_count, char **field_names) {
    NeoResultSet *rs = (NeoResultSet *)neo_calloc(1, sizeof(NeoResultSet));
    rs->field_count = field_count;
    rs->row_count = 0;
    rs->rows = NULL;
    rs->field_names = (char **)neo_calloc(field_count, sizeof(char *));
    for (uint32_t i = 0; i < field_count; i++) {
        rs->field_names[i] = neo_strdup(field_names[i]);
    }
    return rs;
}

static void resultset_add_row(NeoResultSet *rs, NeoValue *values) {
    rs->rows = (NeoRow *)neo_realloc(rs->rows,
                                      (rs->row_count + 1) * sizeof(NeoRow));
    NeoRow *row = &rs->rows[rs->row_count];
    row->field_count = rs->field_count;
    row->field_names = (char **)neo_calloc(rs->field_count, sizeof(char *));
    row->values = (NeoValue *)neo_calloc(rs->field_count, sizeof(NeoValue));

    for (uint32_t i = 0; i < rs->field_count; i++) {
        row->field_names[i] = neo_strdup(rs->field_names[i]);
        row->values[i] = values[i];
        /* For strings, duplicate so each row owns its copy */
        if (values[i].type == NEO_TYPE_STR && values[i].as_str) {
            row->values[i].as_str = neo_strdup(values[i].as_str);
        }
    }
    rs->row_count++;
}

/* ── Evaluate Expression ─────────────────────────────────────────── */

static NeoValue eval_expr(const NeoASTNode *expr, const NeoRow *row) {
    if (!expr) return neo_value_bool(false);

    switch (expr->kind) {
        case NEO_AST_LITERAL:
            return expr->literal;

        case NEO_AST_IDENTIFIER: {
            /* Look up field in the row */
            for (uint32_t i = 0; i < row->field_count; i++) {
                if (strcmp(row->field_names[i], expr->identifier) == 0) {
                    return row->values[i];
                }
            }
            return neo_value_bool(false);
        }

        case NEO_AST_BINARY_EXPR: {
            NeoValue left = eval_expr(expr->binary_expr.left, row);
            NeoValue right = eval_expr(expr->binary_expr.right, row);

            /* Logical operators */
            if (expr->binary_expr.op == NEO_OP_AND) {
                bool lb = left.type == NEO_TYPE_BOOL ? left.as_bool :
                          neo_value_to_double(&left) != 0;
                bool rb = right.type == NEO_TYPE_BOOL ? right.as_bool :
                          neo_value_to_double(&right) != 0;
                return neo_value_bool(lb && rb);
            }
            if (expr->binary_expr.op == NEO_OP_OR) {
                bool lb = left.type == NEO_TYPE_BOOL ? left.as_bool :
                          neo_value_to_double(&left) != 0;
                bool rb = right.type == NEO_TYPE_BOOL ? right.as_bool :
                          neo_value_to_double(&right) != 0;
                return neo_value_bool(lb || rb);
            }

            /* String comparison */
            if (left.type == NEO_TYPE_STR && right.type == NEO_TYPE_STR) {
                int cmp = strcmp(left.as_str ? left.as_str : "",
                                right.as_str ? right.as_str : "");
                switch (expr->binary_expr.op) {
                    case NEO_OP_EQ: return neo_value_bool(cmp == 0);
                    case NEO_OP_NE: return neo_value_bool(cmp != 0);
                    case NEO_OP_GT: return neo_value_bool(cmp > 0);
                    case NEO_OP_LT: return neo_value_bool(cmp < 0);
                    case NEO_OP_GE: return neo_value_bool(cmp >= 0);
                    case NEO_OP_LE: return neo_value_bool(cmp <= 0);
                    default: return neo_value_bool(false);
                }
            }

            /* Numeric comparison/arithmetic */
            double dl = neo_value_to_double(&left);
            double dr = neo_value_to_double(&right);

            switch (expr->binary_expr.op) {
                case NEO_OP_GT:  return neo_value_bool(dl > dr);
                case NEO_OP_LT:  return neo_value_bool(dl < dr);
                case NEO_OP_GE:  return neo_value_bool(dl >= dr);
                case NEO_OP_LE:  return neo_value_bool(dl <= dr);
                case NEO_OP_EQ:  return neo_value_bool(dl == dr);
                case NEO_OP_NE:  return neo_value_bool(dl != dr);
                case NEO_OP_ADD: return neo_value_f64(dl + dr);
                case NEO_OP_SUB: return neo_value_f64(dl - dr);
                case NEO_OP_MUL: return neo_value_f64(dl * dr);
                case NEO_OP_DIV:
                    if (dr == 0) return neo_value_f64(0);
                    return neo_value_f64(dl / dr);
                case NEO_OP_MOD:
                    if (dr == 0) return neo_value_f64(0);
                    return neo_value_f64(fmod(dl, dr));
                default: return neo_value_bool(false);
            }
        }

        case NEO_AST_UNARY_EXPR: {
            NeoValue operand = eval_expr(expr->unary_expr.operand, row);
            if (operand.type == NEO_TYPE_BOOL) {
                return neo_value_bool(!operand.as_bool);
            }
            return neo_value_bool(neo_value_to_double(&operand) == 0);
        }

        default:
            return neo_value_bool(false);
    }
}

static bool eval_condition(const NeoASTNode *cond, const NeoRow *row) {
    NeoValue result = eval_expr(cond, row);
    if (result.type == NEO_TYPE_BOOL) return result.as_bool;
    return neo_value_to_double(&result) != 0;
}

/* ── Load table into result set ──────────────────────────────────── */

static NeoResult load_table(NeoExecutor *exec, const char *table_name,
                            NeoResultSet **out) {
    NeoTable *table = neo_storage_find_table(exec->storage, table_name);
    if (!table) {
        return neo_error(NEO_ERR_NOT_FOUND, "table '%s' not found", table_name);
    }

    NeoSchema *schema = table->schema;
    char *names[NEO_MAX_FIELDS];
    for (uint32_t i = 0; i < schema->field_count; i++) {
        names[i] = schema->fields[i].name;
    }

    NeoResultSet *rs = resultset_new(schema->field_count, names);

    NeoValue *row_vals = (NeoValue *)neo_calloc(schema->field_count, sizeof(NeoValue));

    for (uint64_t r = 0; r < table->row_count; r++) {
        NeoResult res = neo_storage_read_row(table, r, row_vals);
        if (res.status != NEO_OK) {
            free(row_vals);
            neo_resultset_free(rs);
            free(rs);
            return res;
        }
        resultset_add_row(rs, row_vals);
        /* Free string copies from read_row */
        for (uint32_t i = 0; i < schema->field_count; i++) {
            if (row_vals[i].type == NEO_TYPE_STR) {
                free(row_vals[i].as_str);
                row_vals[i].as_str = NULL;
            }
        }
    }

    free(row_vals);
    *out = rs;
    return neo_ok();
}

/* ── SIFT (filter) ───────────────────────────────────────────────── */

NeoResult neo_executor_sift(NeoExecutor *exec, NeoASTNode *condition,
                            NeoResultSet *input, NeoResultSet *output) {
    (void)exec;
    output->field_count = input->field_count;
    output->field_names = (char **)neo_calloc(input->field_count, sizeof(char *));
    for (uint32_t i = 0; i < input->field_count; i++) {
        output->field_names[i] = neo_strdup(input->field_names[i]);
    }
    output->row_count = 0;
    output->rows = NULL;

    for (uint32_t r = 0; r < input->row_count; r++) {
        if (eval_condition(condition, &input->rows[r])) {
            resultset_add_row(output, input->rows[r].values);
        }
    }

    return neo_ok();
}

/* ── TENSOR (statistics) ─────────────────────────────────────────── */

NeoResult neo_executor_tensor(NeoExecutor *exec, NeoASTNode *node,
                              NeoResultSet *input, NeoResultSet *output) {
    (void)exec;

    /* TENSOR computes statistics for numeric columns */
    const char *target_field = NULL;
    if (node && node->kind == NEO_AST_TENSOR && node->tensor.field) {
        target_field = node->tensor.field;
    }

    /* Build output schema: field_name, count, sum, avg, min, max */
    char *stat_names[] = { "field", "count", "sum", "avg", "min", "max" };
    output->field_count = 6;
    output->field_names = (char **)neo_calloc(6, sizeof(char *));
    for (int i = 0; i < 6; i++) {
        output->field_names[i] = neo_strdup(stat_names[i]);
    }
    output->row_count = 0;
    output->rows = NULL;

    for (uint32_t f = 0; f < input->field_count; f++) {
        if (target_field && strcmp(input->field_names[f], target_field) != 0) {
            continue;
        }

        /* Check if the column is numeric */
        bool is_numeric = false;
        if (input->row_count > 0) {
            NeoType t = input->rows[0].values[f].type;
            is_numeric = (t >= NEO_TYPE_U8 && t <= NEO_TYPE_F64);
        }
        if (!is_numeric) continue;

        double sum = 0, mn = DBL_MAX, mx = -DBL_MAX;
        uint64_t cnt = input->row_count;

        for (uint32_t r = 0; r < input->row_count; r++) {
            double v = neo_value_to_double(&input->rows[r].values[f]);
            sum += v;
            if (v < mn) mn = v;
            if (v > mx) mx = v;
        }

        double avg = cnt > 0 ? sum / (double)cnt : 0;

        NeoValue row[6];
        row[0] = neo_value_str(input->field_names[f]);
        row[1] = neo_value_f64((double)cnt);
        row[2] = neo_value_f64(sum);
        row[3] = neo_value_f64(avg);
        row[4] = neo_value_f64(cnt > 0 ? mn : 0);
        row[5] = neo_value_f64(cnt > 0 ? mx : 0);

        resultset_add_row(output, row);
        neo_value_free(&row[0]); /* free the strdup'd field name */
    }

    return neo_ok();
}

/* ── NORMALIZE ───────────────────────────────────────────────────── */

NeoResult neo_executor_normalize(NeoExecutor *exec,
                                  NeoResultSet *input, NeoResultSet *output) {
    (void)exec;

    /* Min-max normalization for numeric columns */
    output->field_count = input->field_count;
    output->field_names = (char **)neo_calloc(input->field_count, sizeof(char *));
    for (uint32_t i = 0; i < input->field_count; i++) {
        output->field_names[i] = neo_strdup(input->field_names[i]);
    }
    output->row_count = 0;
    output->rows = NULL;

    if (input->row_count == 0) return neo_ok();

    /* Compute min/max per column */
    double *mins = (double *)neo_malloc(input->field_count * sizeof(double));
    double *maxs = (double *)neo_malloc(input->field_count * sizeof(double));
    bool *is_numeric = (bool *)neo_calloc(input->field_count, sizeof(bool));

    for (uint32_t f = 0; f < input->field_count; f++) {
        NeoType t = input->rows[0].values[f].type;
        is_numeric[f] = (t >= NEO_TYPE_U8 && t <= NEO_TYPE_F64);
        mins[f] = DBL_MAX;
        maxs[f] = -DBL_MAX;
    }

    for (uint32_t r = 0; r < input->row_count; r++) {
        for (uint32_t f = 0; f < input->field_count; f++) {
            if (!is_numeric[f]) continue;
            double v = neo_value_to_double(&input->rows[r].values[f]);
            if (v < mins[f]) mins[f] = v;
            if (v > maxs[f]) maxs[f] = v;
        }
    }

    /* Normalize each row */
    NeoValue *norm_row = (NeoValue *)neo_calloc(input->field_count, sizeof(NeoValue));

    for (uint32_t r = 0; r < input->row_count; r++) {
        for (uint32_t f = 0; f < input->field_count; f++) {
            if (is_numeric[f]) {
                double v = neo_value_to_double(&input->rows[r].values[f]);
                double range = maxs[f] - mins[f];
                double normalized = (range > 0) ? (v - mins[f]) / range : 0.0;
                norm_row[f] = neo_value_f64(normalized);
            } else {
                norm_row[f] = input->rows[r].values[f];
                if (norm_row[f].type == NEO_TYPE_STR && norm_row[f].as_str) {
                    norm_row[f].as_str = neo_strdup(norm_row[f].as_str);
                }
            }
        }
        resultset_add_row(output, norm_row);
        /* Free temporary string copies */
        for (uint32_t f = 0; f < input->field_count; f++) {
            if (!is_numeric[f] && norm_row[f].type == NEO_TYPE_STR) {
                free(norm_row[f].as_str);
                norm_row[f].as_str = NULL;
            }
        }
    }

    free(norm_row);
    free(mins);
    free(maxs);
    free(is_numeric);

    return neo_ok();
}

/* ── GET (projection) ────────────────────────────────────────────── */

NeoResult neo_executor_get(NeoExecutor *exec, NeoASTNode *node,
                           NeoResultSet *rs) {
    if (!node || node->kind != NEO_AST_GET) {
        return neo_error(NEO_ERR_INVALID, "expected GET node");
    }

    const char *table_name = node->get.from_table;
    if (!table_name) {
        return neo_error(NEO_ERR_INVALID, "GET requires FROM table");
    }

    /* Load all data from storage */
    NeoResultSet *full = NULL;
    NeoResult r = load_table(exec, table_name, &full);
    if (r.status != NEO_OK) return r;

    if (node->get.is_star) {
        /* Copy everything */
        *rs = *full;
        free(full);
        return neo_ok();
    }

    /* Project specific fields */
    uint32_t proj_count = node->get.field_count;
    int *indices = (int *)neo_malloc(proj_count * sizeof(int));

    for (uint32_t i = 0; i < proj_count; i++) {
        indices[i] = -1;
        for (uint32_t j = 0; j < full->field_count; j++) {
            if (strcmp(node->get.fields[i], full->field_names[j]) == 0) {
                indices[i] = (int)j;
                break;
            }
        }
        if (indices[i] < 0) {
            free(indices);
            neo_resultset_free(full);
            free(full);
            return neo_error(NEO_ERR_NOT_FOUND, "field '%s' not found",
                             node->get.fields[i]);
        }
    }

    rs->field_count = proj_count;
    rs->field_names = (char **)neo_calloc(proj_count, sizeof(char *));
    for (uint32_t i = 0; i < proj_count; i++) {
        rs->field_names[i] = neo_strdup(node->get.fields[i]);
    }
    rs->row_count = 0;
    rs->rows = NULL;

    NeoValue *proj_vals = (NeoValue *)neo_calloc(proj_count, sizeof(NeoValue));
    for (uint32_t r_idx = 0; r_idx < full->row_count; r_idx++) {
        for (uint32_t i = 0; i < proj_count; i++) {
            proj_vals[i] = full->rows[r_idx].values[indices[i]];
        }
        resultset_add_row(rs, proj_vals);
    }

    free(proj_vals);
    free(indices);
    neo_resultset_free(full);
    free(full);

    return neo_ok();
}

/* ── Pipeline Execution ──────────────────────────────────────────── */

NeoResult neo_executor_run_pipeline(NeoExecutor *exec, NeoASTNode *node) {
    if (!node || node->kind != NEO_AST_PIPELINE) {
        return neo_error(NEO_ERR_INVALID, "expected PIPELINE node");
    }

    /* Load source table */
    NeoResultSet *current = NULL;
    NeoResult r = load_table(exec, node->pipeline.source, &current);
    if (r.status != NEO_OK) return r;

    /* Apply each pipeline stage */
    for (uint32_t i = 0; i < node->pipeline.stage_count; i++) {
        NeoASTNode *stage = node->pipeline.stages[i];
        NeoResultSet *next = (NeoResultSet *)neo_calloc(1, sizeof(NeoResultSet));

        switch (stage->kind) {
            case NEO_AST_SIFT:
                r = neo_executor_sift(exec, stage->sift.condition, current, next);
                break;

            case NEO_AST_GET: {
                /* Pipeline GET: project fields from current result set */
                if (stage->get.is_star) {
                    *next = *current;
                    /* Prevent double free: null out current's pointers */
                    current->rows = NULL;
                    current->field_names = NULL;
                    current->row_count = 0;
                    current->field_count = 0;
                    r = neo_ok();
                } else {
                    /* Project specific fields */
                    uint32_t proj_count = stage->get.field_count;
                    int *indices = (int *)neo_malloc(proj_count * sizeof(int));

                    for (uint32_t j = 0; j < proj_count; j++) {
                        indices[j] = -1;
                        for (uint32_t k = 0; k < current->field_count; k++) {
                            if (strcmp(stage->get.fields[j], current->field_names[k]) == 0) {
                                indices[j] = (int)k;
                                break;
                            }
                        }
                        if (indices[j] < 0) {
                            free(indices);
                            free(next);
                            neo_resultset_free(current);
                            free(current);
                            return neo_error(NEO_ERR_NOT_FOUND,
                                "field '%s' not found in pipeline", stage->get.fields[j]);
                        }
                    }

                    next->field_count = proj_count;
                    next->field_names = (char **)neo_calloc(proj_count, sizeof(char *));
                    for (uint32_t j = 0; j < proj_count; j++) {
                        next->field_names[j] = neo_strdup(stage->get.fields[j]);
                    }
                    next->row_count = 0;
                    next->rows = NULL;

                    NeoValue *proj = (NeoValue *)neo_calloc(proj_count, sizeof(NeoValue));
                    for (uint32_t ri = 0; ri < current->row_count; ri++) {
                        for (uint32_t j = 0; j < proj_count; j++) {
                            proj[j] = current->rows[ri].values[indices[j]];
                        }
                        resultset_add_row(next, proj);
                    }
                    free(proj);
                    free(indices);
                    r = neo_ok();
                }
                break;
            }

            case NEO_AST_TENSOR:
                r = neo_executor_tensor(exec, stage, current, next);
                break;

            case NEO_AST_NORMALIZE:
                r = neo_executor_normalize(exec, current, next);
                break;

            case NEO_AST_AGG_COUNT:
            case NEO_AST_AGG_SUM:
            case NEO_AST_AGG_AVG:
            case NEO_AST_AGG_MIN:
            case NEO_AST_AGG_MAX: {
                /* Aggregation stage */
                char *agg_name;
                switch (stage->kind) {
                    case NEO_AST_AGG_COUNT: agg_name = "COUNT"; break;
                    case NEO_AST_AGG_SUM:   agg_name = "SUM"; break;
                    case NEO_AST_AGG_AVG:   agg_name = "AVG"; break;
                    case NEO_AST_AGG_MIN:   agg_name = "MIN"; break;
                    case NEO_AST_AGG_MAX:   agg_name = "MAX"; break;
                    default:                agg_name = "AGG"; break;
                }

                next->field_count = 1;
                next->field_names = (char **)neo_calloc(1, sizeof(char *));
                next->field_names[0] = neo_strdup(agg_name);
                next->row_count = 0;
                next->rows = NULL;

                NeoValue result;
                if (stage->kind == NEO_AST_AGG_COUNT) {
                    result = neo_value_f64((double)current->row_count);
                } else {
                    /* Find the target field */
                    int fidx = -1;
                    if (stage->func_call.func_name) {
                        for (uint32_t k = 0; k < current->field_count; k++) {
                            if (strcmp(stage->func_call.func_name, current->field_names[k]) == 0) {
                                fidx = (int)k;
                                break;
                            }
                        }
                    }
                    if (fidx < 0 && current->field_count > 0) fidx = 0;

                    double sum = 0, mn = DBL_MAX, mx = -DBL_MAX;
                    for (uint32_t ri = 0; ri < current->row_count; ri++) {
                        double v = neo_value_to_double(&current->rows[ri].values[fidx]);
                        sum += v;
                        if (v < mn) mn = v;
                        if (v > mx) mx = v;
                    }

                    switch (stage->kind) {
                        case NEO_AST_AGG_SUM: result = neo_value_f64(sum); break;
                        case NEO_AST_AGG_AVG:
                            result = neo_value_f64(current->row_count > 0 ?
                                sum / (double)current->row_count : 0);
                            break;
                        case NEO_AST_AGG_MIN:
                            result = neo_value_f64(current->row_count > 0 ? mn : 0);
                            break;
                        case NEO_AST_AGG_MAX:
                            result = neo_value_f64(current->row_count > 0 ? mx : 0);
                            break;
                        default:
                            result = neo_value_f64(0);
                            break;
                    }
                }

                resultset_add_row(next, &result);
                r = neo_ok();
                break;
            }

            default:
                free(next);
                neo_resultset_free(current);
                free(current);
                return neo_error(NEO_ERR_PIPELINE,
                    "unsupported pipeline stage: %s", neo_ast_kind_str(stage->kind));
        }

        if (r.status != NEO_OK) {
            free(next);
            neo_resultset_free(current);
            free(current);
            return r;
        }

        neo_resultset_free(current);
        free(current);
        current = next;
    }

    /* Print final result */
    neo_resultset_print(current, exec->output);
    neo_resultset_free(current);
    free(current);

    return neo_ok();
}

/* ── Execute Statement ───────────────────────────────────────────── */

NeoResult neo_executor_run(NeoExecutor *exec, NeoASTNode *node) {
    if (!node) return neo_ok();

    switch (node->kind) {
        /* ── STATIC Node definition ──────────────────────────────── */
        case NEO_AST_SCHEMA_DEF: {
            NeoResult r = neo_schema_register(exec->schemas, node);
            if (r.status != NEO_OK) return r;

            NeoSchema *schema = neo_schema_lookup(exec->schemas, node->schema_def.name);
            if (!schema) {
                return neo_error(NEO_ERR_SCHEMA, "failed to look up just-registered schema");
            }

            r = neo_storage_create_table(exec->storage, schema);
            if (r.status != NEO_OK) return r;

            fprintf(exec->output, "Node '%s' created (%u fields, row_size=%zu)\n",
                    schema->name, schema->field_count, schema->row_size);
            return neo_ok();
        }

        /* ── GET ─────────────────────────────────────────────────── */
        case NEO_AST_GET: {
            NeoResultSet rs = {0};
            NeoResult r = neo_executor_get(exec, node, &rs);
            if (r.status != NEO_OK) return r;

            neo_resultset_print(&rs, exec->output);
            neo_resultset_free(&rs);
            return neo_ok();
        }

        /* ── Pipeline ────────────────────────────────────────────── */
        case NEO_AST_PIPELINE:
            return neo_executor_run_pipeline(exec, node);

        /* ── INSERT ──────────────────────────────────────────────── */
        case NEO_AST_INSERT: {
            NeoTable *table = neo_storage_find_table(exec->storage,
                                                      node->insert_def.table);
            if (!table) {
                return neo_error(NEO_ERR_NOT_FOUND, "table '%s' not found",
                                 node->insert_def.table);
            }

            /* Comptime validation */
            NeoResult r = neo_schema_validate_row(table->schema,
                                                    node->insert_def.values,
                                                    node->insert_def.value_count);
            if (r.status != NEO_OK) return r;

            /* Coerce values to match schema types */
            NeoValue *coerced = (NeoValue *)neo_calloc(node->insert_def.value_count,
                                                        sizeof(NeoValue));
            for (uint32_t i = 0; i < node->insert_def.value_count; i++) {
                NeoSchemaField *field = &table->schema->fields[i];
                NeoValue *src = &node->insert_def.values[i];

                coerced[i].type = field->type;
                double dv = neo_value_to_double(src);

                switch (field->type) {
                    case NEO_TYPE_U8:   coerced[i].as_u8   = (uint8_t)dv; break;
                    case NEO_TYPE_U16:  coerced[i].as_u16  = (uint16_t)dv; break;
                    case NEO_TYPE_U32:  coerced[i].as_u32  = (uint32_t)dv; break;
                    case NEO_TYPE_U64:  coerced[i].as_u64  = (uint64_t)dv; break;
                    case NEO_TYPE_I8:   coerced[i].as_i8   = (int8_t)dv; break;
                    case NEO_TYPE_I16:  coerced[i].as_i16  = (int16_t)dv; break;
                    case NEO_TYPE_I32:  coerced[i].as_i32  = (int32_t)dv; break;
                    case NEO_TYPE_I64:  coerced[i].as_i64  = (int64_t)dv; break;
                    case NEO_TYPE_F32:  coerced[i].as_f32  = (float)dv; break;
                    case NEO_TYPE_F64:  coerced[i].as_f64  = dv; break;
                    case NEO_TYPE_BOOL: coerced[i].as_bool = src->as_bool; break;
                    case NEO_TYPE_STR:
                        coerced[i].as_str = src->as_str;
                        break;
                    default: break;
                }
            }

            r = neo_storage_insert(table, coerced, node->insert_def.value_count);
            free(coerced);
            if (r.status != NEO_OK) return r;

            fprintf(exec->output, "1 row inserted into '%s' (total: %lu)\n",
                    table->name, (unsigned long)table->row_count);
            return neo_ok();
        }

        /* ── DELETE ──────────────────────────────────────────────── */
        case NEO_AST_DELETE: {
            NeoTable *table = neo_storage_find_table(exec->storage,
                                                      node->delete_def.table);
            if (!table) {
                return neo_error(NEO_ERR_NOT_FOUND, "table '%s' not found",
                                 node->delete_def.table);
            }

            if (!node->delete_def.condition) {
                /* Delete all rows */
                uint64_t cnt = table->row_count;
                uint64_t *all = (uint64_t *)neo_malloc(cnt * sizeof(uint64_t));
                for (uint64_t i = 0; i < cnt; i++) all[i] = i;
                NeoResult r = neo_storage_delete(table, all, (uint32_t)cnt);
                free(all);
                if (r.status != NEO_OK) return r;
                fprintf(exec->output, "%lu rows deleted from '%s'\n",
                        (unsigned long)cnt, table->name);
                return neo_ok();
            }

            /* Evaluate condition for each row */
            NeoResultSet *full = NULL;
            NeoResult r = load_table(exec, node->delete_def.table, &full);
            if (r.status != NEO_OK) return r;

            uint64_t *del_indices = (uint64_t *)neo_malloc(full->row_count * sizeof(uint64_t));
            uint32_t del_count = 0;

            for (uint32_t i = 0; i < full->row_count; i++) {
                if (eval_condition(node->delete_def.condition, &full->rows[i])) {
                    del_indices[del_count++] = i;
                }
            }

            neo_resultset_free(full);
            free(full);

            if (del_count > 0) {
                r = neo_storage_delete(table, del_indices, del_count);
            } else {
                r = neo_ok();
            }
            free(del_indices);
            if (r.status != NEO_OK) return r;

            fprintf(exec->output, "%u rows deleted from '%s'\n",
                    del_count, table->name);
            return neo_ok();
        }

        /* ── UPDATE ──────────────────────────────────────────────── */
        case NEO_AST_UPDATE: {
            NeoTable *table = neo_storage_find_table(exec->storage,
                                                      node->update_def.table);
            if (!table) {
                return neo_error(NEO_ERR_NOT_FOUND, "table '%s' not found",
                                 node->update_def.table);
            }

            /* Load all rows, update matching ones, rewrite */
            NeoResultSet *full = NULL;
            NeoResult r = load_table(exec, node->update_def.table, &full);
            if (r.status != NEO_OK) return r;

            uint32_t updated = 0;

            /* Find field indices for SET */
            int *set_indices = (int *)neo_malloc(node->update_def.set_count * sizeof(int));
            for (uint32_t i = 0; i < node->update_def.set_count; i++) {
                set_indices[i] = neo_schema_field_index(table->schema,
                                                         node->update_def.set_fields[i]);
                if (set_indices[i] < 0) {
                    free(set_indices);
                    neo_resultset_free(full);
                    free(full);
                    return neo_error(NEO_ERR_NOT_FOUND, "field '%s' not found",
                                     node->update_def.set_fields[i]);
                }
            }

            for (uint32_t ri = 0; ri < full->row_count; ri++) {
                bool match = true;
                if (node->update_def.condition) {
                    match = eval_condition(node->update_def.condition, &full->rows[ri]);
                }
                if (!match) continue;

                /* Update in storage: read, modify, write back */
                NeoValue *row_vals = (NeoValue *)neo_calloc(table->schema->field_count,
                                                             sizeof(NeoValue));
                neo_storage_read_row(table, ri, row_vals);

                for (uint32_t s = 0; s < node->update_def.set_count; s++) {
                    int fi = set_indices[s];
                    neo_value_free(&row_vals[fi]);

                    NeoSchemaField *field = &table->schema->fields[fi];
                    NeoValue *src = &node->update_def.set_values[s];
                    row_vals[fi].type = field->type;
                    double dv = neo_value_to_double(src);

                    switch (field->type) {
                        case NEO_TYPE_U8:   row_vals[fi].as_u8   = (uint8_t)dv; break;
                        case NEO_TYPE_U16:  row_vals[fi].as_u16  = (uint16_t)dv; break;
                        case NEO_TYPE_U32:  row_vals[fi].as_u32  = (uint32_t)dv; break;
                        case NEO_TYPE_U64:  row_vals[fi].as_u64  = (uint64_t)dv; break;
                        case NEO_TYPE_I8:   row_vals[fi].as_i8   = (int8_t)dv; break;
                        case NEO_TYPE_I16:  row_vals[fi].as_i16  = (int16_t)dv; break;
                        case NEO_TYPE_I32:  row_vals[fi].as_i32  = (int32_t)dv; break;
                        case NEO_TYPE_I64:  row_vals[fi].as_i64  = (int64_t)dv; break;
                        case NEO_TYPE_F32:  row_vals[fi].as_f32  = (float)dv; break;
                        case NEO_TYPE_F64:  row_vals[fi].as_f64  = dv; break;
                        case NEO_TYPE_BOOL: row_vals[fi].as_bool = src->as_bool; break;
                        case NEO_TYPE_STR:
                            row_vals[fi].as_str = neo_strdup(src->as_str);
                            break;
                        default: break;
                    }
                }

                /* Write updated row back: delete old and re-insert */
                uint64_t idx = ri;
                neo_storage_delete(table, &idx, 1);

                /* Re-insert — but indices shifted, adjust */
                neo_storage_insert(table, row_vals, table->schema->field_count);

                for (uint32_t i = 0; i < table->schema->field_count; i++) {
                    neo_value_free(&row_vals[i]);
                }
                free(row_vals);
                updated++;
            }

            free(set_indices);
            neo_resultset_free(full);
            free(full);

            fprintf(exec->output, "%u rows updated in '%s'\n", updated, table->name);
            return neo_ok();
        }

        /* ── DROP ────────────────────────────────────────────────── */
        case NEO_AST_DROP: {
            NeoResult r = neo_storage_drop_table(exec->storage, node->drop_target);
            if (r.status != NEO_OK) return r;
            r = neo_schema_drop(exec->schemas, node->drop_target);
            if (r.status != NEO_OK) {
                /* Schema may already be gone; that's fine */
            }
            fprintf(exec->output, "Node '%s' dropped\n", node->drop_target);
            return neo_ok();
        }

        /* ── SHOW NODES ──────────────────────────────────────────── */
        case NEO_AST_SHOW_NODES:
            neo_schema_list(exec->schemas, exec->output);
            return neo_ok();

        /* ── DESCRIBE ────────────────────────────────────────────── */
        case NEO_AST_DESCRIBE: {
            NeoSchema *schema = neo_schema_lookup(exec->schemas,
                                                   node->describe_target);
            if (!schema) {
                return neo_error(NEO_ERR_NOT_FOUND, "node '%s' not found",
                                 node->describe_target);
            }
            neo_schema_print(schema, exec->output);

            NeoTable *table = neo_storage_find_table(exec->storage,
                                                      node->describe_target);
            if (table) {
                fprintf(exec->output, "Rows: %lu\n", (unsigned long)table->row_count);
            }
            return neo_ok();
        }

        /* ── USING ARENA ─────────────────────────────────────────── */
        case NEO_AST_USING_ARENA: {
            NeoArena *prev_arena = exec->arena;
            exec->arena = neo_arena_create((size_t)node->using_arena.arena_size);

            NeoResult r = neo_executor_run(exec, node->using_arena.body);

            size_t used = neo_arena_total_used(exec->arena);
            size_t alloc = neo_arena_total_allocated(exec->arena);
            neo_arena_destroy(exec->arena);
            exec->arena = prev_arena;

            fprintf(exec->output, "[ARENA] used=%zu allocated=%zu\n", used, alloc);
            return r;
        }

        /* ── AUDIT ───────────────────────────────────────────────── */
        case NEO_AST_AUDIT: {
            NeoAuditHeatMap *heatmap = neo_audit_create();
            NeoResult r = neo_audit_execute(exec, node->audit.query, heatmap);
            if (r.status == NEO_OK) {
                neo_audit_print(heatmap, exec->output);
            }
            neo_audit_destroy(heatmap);
            return r;
        }

        /* ── FUZZ ────────────────────────────────────────────────── */
        case NEO_AST_FUZZ: {
            NeoFuzzResult *result = neo_fuzz_create();
            NeoResult r = neo_fuzz_execute(exec, node->fuzz.query,
                                            node->fuzz.target,
                                            node->fuzz.strength,
                                            result);
            if (r.status == NEO_OK) {
                neo_fuzz_print(result, exec->output);
            }
            neo_fuzz_destroy(result);
            return r;
        }

        default:
            return neo_error(NEO_ERR_INVALID, "unsupported statement: %s",
                             neo_ast_kind_str(node->kind));
    }
}

/* ── Print Result Set ────────────────────────────────────────────── */

void neo_resultset_print(const NeoResultSet *rs, FILE *out) {
    if (!rs || rs->row_count == 0) {
        fprintf(out, "(empty result set)\n");
        return;
    }

    /* Calculate column widths */
    uint32_t *widths = (uint32_t *)neo_calloc(rs->field_count, sizeof(uint32_t));
    for (uint32_t i = 0; i < rs->field_count; i++) {
        widths[i] = (uint32_t)strlen(rs->field_names[i]);
    }

    char ***strs = (char ***)neo_calloc(rs->row_count, sizeof(char **));
    for (uint32_t r = 0; r < rs->row_count; r++) {
        strs[r] = (char **)neo_calloc(rs->field_count, sizeof(char *));
        for (uint32_t c = 0; c < rs->field_count; c++) {
            strs[r][c] = neo_value_to_string(&rs->rows[r].values[c]);
            uint32_t len = (uint32_t)strlen(strs[r][c]);
            if (len > widths[c]) widths[c] = len;
        }
    }

    /* Print header */
    fprintf(out, "┌");
    for (uint32_t i = 0; i < rs->field_count; i++) {
        if (i > 0) fprintf(out, "┬");
        for (uint32_t w = 0; w < widths[i] + 2; w++) fprintf(out, "─");
    }
    fprintf(out, "┐\n");

    fprintf(out, "│");
    for (uint32_t i = 0; i < rs->field_count; i++) {
        fprintf(out, " %-*s │", widths[i], rs->field_names[i]);
    }
    fprintf(out, "\n");

    fprintf(out, "├");
    for (uint32_t i = 0; i < rs->field_count; i++) {
        if (i > 0) fprintf(out, "┼");
        for (uint32_t w = 0; w < widths[i] + 2; w++) fprintf(out, "─");
    }
    fprintf(out, "┤\n");

    /* Print rows */
    for (uint32_t r = 0; r < rs->row_count; r++) {
        fprintf(out, "│");
        for (uint32_t c = 0; c < rs->field_count; c++) {
            fprintf(out, " %-*s │", widths[c], strs[r][c]);
        }
        fprintf(out, "\n");
    }

    fprintf(out, "└");
    for (uint32_t i = 0; i < rs->field_count; i++) {
        if (i > 0) fprintf(out, "┴");
        for (uint32_t w = 0; w < widths[i] + 2; w++) fprintf(out, "─");
    }
    fprintf(out, "┘\n");

    fprintf(out, "(%u rows)\n", rs->row_count);

    /* Cleanup */
    for (uint32_t r = 0; r < rs->row_count; r++) {
        for (uint32_t c = 0; c < rs->field_count; c++) {
            free(strs[r][c]);
        }
        free(strs[r]);
    }
    free(strs);
    free(widths);
}
