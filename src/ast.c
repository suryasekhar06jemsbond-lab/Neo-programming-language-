/*
 * NEO Database Engine
 * AST Implementation
 */

#include "ast.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ── Kind Strings ────────────────────────────────────────────────── */

const char *neo_ast_kind_str(NeoASTKind kind) {
    switch (kind) {
        case NEO_AST_SCHEMA_DEF:    return "SCHEMA_DEF";
        case NEO_AST_FIELD_DEF:     return "FIELD_DEF";
        case NEO_AST_PIPELINE:      return "PIPELINE";
        case NEO_AST_SIFT:          return "SIFT";
        case NEO_AST_GET:           return "GET";
        case NEO_AST_TENSOR:        return "TENSOR";
        case NEO_AST_NORMALIZE:     return "NORMALIZE";
        case NEO_AST_INSERT:        return "INSERT";
        case NEO_AST_DELETE:        return "DELETE";
        case NEO_AST_UPDATE:        return "UPDATE";
        case NEO_AST_DROP:          return "DROP";
        case NEO_AST_SHOW_NODES:    return "SHOW_NODES";
        case NEO_AST_DESCRIBE:      return "DESCRIBE";
        case NEO_AST_USING_ARENA:   return "USING_ARENA";
        case NEO_AST_AUDIT:         return "AUDIT";
        case NEO_AST_FUZZ:          return "FUZZ";
        case NEO_AST_BINARY_EXPR:   return "BINARY_EXPR";
        case NEO_AST_UNARY_EXPR:    return "UNARY_EXPR";
        case NEO_AST_LITERAL:       return "LITERAL";
        case NEO_AST_IDENTIFIER:    return "IDENTIFIER";
        case NEO_AST_FUNC_CALL:     return "FUNC_CALL";
        case NEO_AST_AGG_COUNT:     return "COUNT";
        case NEO_AST_AGG_SUM:       return "SUM";
        case NEO_AST_AGG_AVG:       return "AVG";
        case NEO_AST_AGG_MIN:       return "MIN";
        case NEO_AST_AGG_MAX:       return "MAX";
        case NEO_AST_LOGICAL_AND:   return "AND";
        case NEO_AST_LOGICAL_OR:    return "OR";
    }
    return "UNKNOWN";
}

/* ── Create ──────────────────────────────────────────────────────── */

NeoASTNode *neo_ast_new(NeoASTKind kind, uint32_t line, uint32_t col) {
    NeoASTNode *node = (NeoASTNode *)neo_calloc(1, sizeof(NeoASTNode));
    node->kind = kind;
    node->line = line;
    node->column = col;
    return node;
}

/* ── Free ────────────────────────────────────────────────────────── */

void neo_ast_free(NeoASTNode *node) {
    if (!node) return;

    switch (node->kind) {
        case NEO_AST_SCHEMA_DEF:
            free(node->schema_def.name);
            for (uint32_t i = 0; i < node->schema_def.field_count; i++) {
                free(node->schema_def.fields[i].name);
            }
            free(node->schema_def.fields);
            break;

        case NEO_AST_FIELD_DEF:
            free(node->field_def.name);
            break;

        case NEO_AST_PIPELINE:
            for (uint32_t i = 0; i < node->pipeline.stage_count; i++) {
                neo_ast_free(node->pipeline.stages[i]);
            }
            free(node->pipeline.stages);
            free(node->pipeline.source);
            break;

        case NEO_AST_SIFT:
            neo_ast_free(node->sift.condition);
            break;

        case NEO_AST_GET:
            for (uint32_t i = 0; i < node->get.field_count; i++) {
                free(node->get.fields[i]);
            }
            free(node->get.fields);
            free(node->get.from_table);
            break;

        case NEO_AST_INSERT:
            free(node->insert_def.table);
            for (uint32_t i = 0; i < node->insert_def.value_count; i++) {
                neo_value_free(&node->insert_def.values[i]);
            }
            free(node->insert_def.values);
            break;

        case NEO_AST_DELETE:
            free(node->delete_def.table);
            neo_ast_free(node->delete_def.condition);
            break;

        case NEO_AST_UPDATE:
            free(node->update_def.table);
            for (uint32_t i = 0; i < node->update_def.set_count; i++) {
                free(node->update_def.set_fields[i]);
                neo_value_free(&node->update_def.set_values[i]);
            }
            free(node->update_def.set_fields);
            free(node->update_def.set_values);
            neo_ast_free(node->update_def.condition);
            break;

        case NEO_AST_BINARY_EXPR:
            neo_ast_free(node->binary_expr.left);
            neo_ast_free(node->binary_expr.right);
            break;

        case NEO_AST_UNARY_EXPR:
            neo_ast_free(node->unary_expr.operand);
            break;

        case NEO_AST_USING_ARENA:
            neo_ast_free(node->using_arena.body);
            break;

        case NEO_AST_AUDIT:
            neo_ast_free(node->audit.query);
            break;

        case NEO_AST_FUZZ:
            neo_ast_free(node->fuzz.query);
            free(node->fuzz.target);
            break;

        case NEO_AST_TENSOR:
            free(node->tensor.field);
            break;

        case NEO_AST_FUNC_CALL:
            free(node->func_call.func_name);
            neo_ast_free(node->func_call.argument);
            break;

        case NEO_AST_LITERAL:
            neo_value_free(&node->literal);
            break;

        case NEO_AST_IDENTIFIER:
            free(node->identifier);
            break;

        case NEO_AST_DROP:
            free(node->drop_target);
            break;

        case NEO_AST_DESCRIBE:
            free(node->describe_target);
            break;

        case NEO_AST_NORMALIZE:
        case NEO_AST_SHOW_NODES:
        case NEO_AST_AGG_COUNT:
        case NEO_AST_AGG_SUM:
        case NEO_AST_AGG_AVG:
        case NEO_AST_AGG_MIN:
        case NEO_AST_AGG_MAX:
        case NEO_AST_LOGICAL_AND:
        case NEO_AST_LOGICAL_OR:
            break;
    }

    free(node);
}

/* ── Print ───────────────────────────────────────────────────────── */

static void print_indent(int indent) {
    for (int i = 0; i < indent; i++) printf("  ");
}

static const char *op_str(NeoBinaryOp op) {
    switch (op) {
        case NEO_OP_GT:  return ">";
        case NEO_OP_LT:  return "<";
        case NEO_OP_GE:  return ">=";
        case NEO_OP_LE:  return "<=";
        case NEO_OP_EQ:  return "==";
        case NEO_OP_NE:  return "!=";
        case NEO_OP_ADD: return "+";
        case NEO_OP_SUB: return "-";
        case NEO_OP_MUL: return "*";
        case NEO_OP_DIV: return "/";
        case NEO_OP_MOD: return "%%";
        case NEO_OP_AND: return "AND";
        case NEO_OP_OR:  return "OR";
    }
    return "?";
}

void neo_ast_print(const NeoASTNode *node, int indent) {
    if (!node) { print_indent(indent); printf("(null)\n"); return; }

    print_indent(indent);
    printf("[%s]", neo_ast_kind_str(node->kind));

    switch (node->kind) {
        case NEO_AST_SCHEMA_DEF:
            printf(" name=%s fields=%u\n", node->schema_def.name,
                   node->schema_def.field_count);
            for (uint32_t i = 0; i < node->schema_def.field_count; i++) {
                print_indent(indent + 1);
                printf("field: %s : %s", node->schema_def.fields[i].name,
                       neo_type_name(node->schema_def.fields[i].type));
                if (node->schema_def.fields[i].array_size > 0) {
                    printf("[%u]", node->schema_def.fields[i].array_size);
                }
                printf("\n");
            }
            break;

        case NEO_AST_PIPELINE:
            printf(" source=%s stages=%u\n",
                   node->pipeline.source ? node->pipeline.source : "?",
                   node->pipeline.stage_count);
            for (uint32_t i = 0; i < node->pipeline.stage_count; i++) {
                neo_ast_print(node->pipeline.stages[i], indent + 1);
            }
            break;

        case NEO_AST_SIFT:
            printf("\n");
            neo_ast_print(node->sift.condition, indent + 1);
            break;

        case NEO_AST_GET:
            if (node->get.is_star) {
                printf(" fields=* from=%s\n",
                       node->get.from_table ? node->get.from_table : "(pipeline)");
            } else {
                printf(" fields=");
                for (uint32_t i = 0; i < node->get.field_count; i++) {
                    if (i > 0) printf(",");
                    printf("%s", node->get.fields[i]);
                }
                printf(" from=%s\n",
                       node->get.from_table ? node->get.from_table : "(pipeline)");
            }
            break;

        case NEO_AST_TENSOR:
            printf(" field=%s\n", node->tensor.field ? node->tensor.field : "*");
            break;

        case NEO_AST_NORMALIZE:
            printf("\n");
            break;

        case NEO_AST_INSERT:
            printf(" table=%s values=%u\n", node->insert_def.table,
                   node->insert_def.value_count);
            break;

        case NEO_AST_DELETE:
            printf(" table=%s\n", node->delete_def.table);
            if (node->delete_def.condition) {
                neo_ast_print(node->delete_def.condition, indent + 1);
            }
            break;

        case NEO_AST_UPDATE:
            printf(" table=%s sets=%u\n", node->update_def.table,
                   node->update_def.set_count);
            if (node->update_def.condition) {
                neo_ast_print(node->update_def.condition, indent + 1);
            }
            break;

        case NEO_AST_BINARY_EXPR:
            printf(" op=%s\n", op_str(node->binary_expr.op));
            neo_ast_print(node->binary_expr.left, indent + 1);
            neo_ast_print(node->binary_expr.right, indent + 1);
            break;

        case NEO_AST_LITERAL: {
            char *s = neo_value_to_string(&node->literal);
            printf(" value=%s type=%s\n", s, neo_type_name(node->literal.type));
            free(s);
            break;
        }

        case NEO_AST_IDENTIFIER:
            printf(" name=%s\n", node->identifier);
            break;

        case NEO_AST_DROP:
            printf(" target=%s\n", node->drop_target);
            break;

        case NEO_AST_DESCRIBE:
            printf(" target=%s\n", node->describe_target);
            break;

        case NEO_AST_USING_ARENA:
            printf(" size=%lu\n", (unsigned long)node->using_arena.arena_size);
            neo_ast_print(node->using_arena.body, indent + 1);
            break;

        case NEO_AST_AUDIT:
            printf("\n");
            neo_ast_print(node->audit.query, indent + 1);
            break;

        case NEO_AST_FUZZ:
            printf(" target=%s strength=%u\n", node->fuzz.target,
                   node->fuzz.strength);
            neo_ast_print(node->fuzz.query, indent + 1);
            break;

        default:
            printf("\n");
            break;
    }
}
