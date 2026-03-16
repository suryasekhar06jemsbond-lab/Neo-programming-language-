/*
 * NEO Database Engine
 * Parser Implementation
 *
 * Recursive descent parser for the NEO language.
 * Parses tokens into an AST for execution.
 */

#include "parser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ── Helpers ─────────────────────────────────────────────────────── */

static void parser_advance(NeoParser *p) {
    p->previous = p->current;
    for (;;) {
        p->current = neo_lexer_next(&p->lexer);
        if (p->current.kind != NEO_TOK_ERROR) break;
        p->had_error = true;
        p->last_error = neo_error(NEO_ERR_SYNTAX, "%s:%u:%u: %.*s",
            p->lexer.filename, p->current.line, p->current.column,
            p->current.length, p->current.start);
        fprintf(stderr, "%s\n", p->last_error.error);
    }
}

static bool parser_check(NeoParser *p, NeoTokenKind kind) {
    return p->current.kind == kind;
}

static bool parser_match(NeoParser *p, NeoTokenKind kind) {
    if (!parser_check(p, kind)) return false;
    parser_advance(p);
    return true;
}

static bool parser_consume(NeoParser *p, NeoTokenKind kind, const char *msg) {
    if (parser_check(p, kind)) {
        parser_advance(p);
        return true;
    }
    p->had_error = true;
    p->last_error = neo_error(NEO_ERR_SYNTAX, "%s:%u:%u: %s (got '%s')",
        p->lexer.filename, p->current.line, p->current.column,
        msg, neo_token_kind_str(p->current.kind));
    fprintf(stderr, "%s\n", p->last_error.error);
    return false;
}

static char *parser_extract_string(const NeoToken *tok) {
    char *s = (char *)malloc(tok->length + 1);
    memcpy(s, tok->start, tok->length);
    s[tok->length] = '\0';
    return s;
}

static NeoType token_to_type(NeoTokenKind kind) {
    switch (kind) {
        case NEO_TOK_TYPE_U8:   return NEO_TYPE_U8;
        case NEO_TOK_TYPE_U16:  return NEO_TYPE_U16;
        case NEO_TOK_TYPE_U32:  return NEO_TYPE_U32;
        case NEO_TOK_TYPE_U64:  return NEO_TYPE_U64;
        case NEO_TOK_TYPE_I8:   return NEO_TYPE_I8;
        case NEO_TOK_TYPE_I16:  return NEO_TYPE_I16;
        case NEO_TOK_TYPE_I32:  return NEO_TYPE_I32;
        case NEO_TOK_TYPE_I64:  return NEO_TYPE_I64;
        case NEO_TOK_TYPE_F32:  return NEO_TYPE_F32;
        case NEO_TOK_TYPE_F64:  return NEO_TYPE_F64;
        case NEO_TOK_TYPE_STR:  return NEO_TYPE_STR;
        case NEO_TOK_TYPE_BOOL: return NEO_TYPE_BOOL;
        default:                return NEO_TYPE_COUNT;
    }
}

static bool is_type_token(NeoTokenKind kind) {
    return token_to_type(kind) != NEO_TYPE_COUNT;
}

/* ── Forward Declarations ────────────────────────────────────────── */

static NeoASTNode *parse_expression(NeoParser *p);
static NeoASTNode *parse_or_expr(NeoParser *p);
static NeoASTNode *parse_and_expr(NeoParser *p);
static NeoASTNode *parse_comparison(NeoParser *p);
static NeoASTNode *parse_primary(NeoParser *p);
static NeoASTNode *parse_statement(NeoParser *p);

/* ── Expression Parsing ──────────────────────────────────────────── */

static NeoASTNode *parse_primary(NeoParser *p) {
    uint32_t line = p->current.line;
    uint32_t col = p->current.column;

    /* Integer literal */
    if (parser_match(p, NEO_TOK_INT)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_LITERAL, line, col);
        node->literal = neo_value_i64(p->previous.int_val);
        return node;
    }

    /* Float literal */
    if (parser_match(p, NEO_TOK_FLOAT)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_LITERAL, line, col);
        node->literal = neo_value_f64(p->previous.float_val);
        return node;
    }

    /* String literal */
    if (parser_match(p, NEO_TOK_STRING)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_LITERAL, line, col);
        node->literal = neo_value_str(p->previous.str_val);
        free(p->previous.str_val);
        p->previous.str_val = NULL;
        return node;
    }

    /* Boolean literals */
    if (parser_match(p, NEO_TOK_TRUE)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_LITERAL, line, col);
        node->literal = neo_value_bool(true);
        return node;
    }
    if (parser_match(p, NEO_TOK_FALSE)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_LITERAL, line, col);
        node->literal = neo_value_bool(false);
        return node;
    }

    /* NOT expr */
    if (parser_match(p, NEO_TOK_NOT)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_UNARY_EXPR, line, col);
        node->unary_expr.operand = parse_primary(p);
        return node;
    }

    /* Parenthesized expression */
    if (parser_match(p, NEO_TOK_LPAREN)) {
        NeoASTNode *expr = parse_expression(p);
        parser_consume(p, NEO_TOK_RPAREN, "expected ')'");
        return expr;
    }

    /* Identifier */
    if (parser_match(p, NEO_TOK_IDENT)) {
        NeoASTNode *node = neo_ast_new(NEO_AST_IDENTIFIER, line, col);
        node->identifier = parser_extract_string(&p->previous);
        return node;
    }

    p->had_error = true;
    p->last_error = neo_error(NEO_ERR_SYNTAX,
        "%s:%u:%u: expected expression (got '%s')",
        p->lexer.filename, line, col,
        neo_token_kind_str(p->current.kind));
    fprintf(stderr, "%s\n", p->last_error.error);
    return NULL;
}

static NeoASTNode *parse_comparison(NeoParser *p) {
    NeoASTNode *left = parse_primary(p);
    if (!left) return NULL;

    while (parser_check(p, NEO_TOK_GT) || parser_check(p, NEO_TOK_LT) ||
           parser_check(p, NEO_TOK_GE) || parser_check(p, NEO_TOK_LE) ||
           parser_check(p, NEO_TOK_EQ) || parser_check(p, NEO_TOK_NE) ||
           parser_check(p, NEO_TOK_PLUS) || parser_check(p, NEO_TOK_MINUS) ||
           parser_check(p, NEO_TOK_STAR) || parser_check(p, NEO_TOK_SLASH) ||
           parser_check(p, NEO_TOK_PERCENT)) {
        uint32_t line = p->current.line;
        uint32_t col = p->current.column;
        NeoBinaryOp op;

        switch (p->current.kind) {
            case NEO_TOK_GT:      op = NEO_OP_GT;  break;
            case NEO_TOK_LT:      op = NEO_OP_LT;  break;
            case NEO_TOK_GE:      op = NEO_OP_GE;  break;
            case NEO_TOK_LE:      op = NEO_OP_LE;  break;
            case NEO_TOK_EQ:      op = NEO_OP_EQ;  break;
            case NEO_TOK_NE:      op = NEO_OP_NE;  break;
            case NEO_TOK_PLUS:    op = NEO_OP_ADD; break;
            case NEO_TOK_MINUS:   op = NEO_OP_SUB; break;
            case NEO_TOK_STAR:    op = NEO_OP_MUL; break;
            case NEO_TOK_SLASH:   op = NEO_OP_DIV; break;
            case NEO_TOK_PERCENT: op = NEO_OP_MOD; break;
            default:              op = NEO_OP_EQ;  break;
        }
        parser_advance(p);

        NeoASTNode *right = parse_primary(p);
        if (!right) { neo_ast_free(left); return NULL; }

        NeoASTNode *expr = neo_ast_new(NEO_AST_BINARY_EXPR, line, col);
        expr->binary_expr.left = left;
        expr->binary_expr.right = right;
        expr->binary_expr.op = op;
        left = expr;
    }

    return left;
}

static NeoASTNode *parse_and_expr(NeoParser *p) {
    NeoASTNode *left = parse_comparison(p);
    if (!left) return NULL;

    while (parser_match(p, NEO_TOK_AND)) {
        uint32_t line = p->previous.line;
        uint32_t col = p->previous.column;
        NeoASTNode *right = parse_comparison(p);
        if (!right) { neo_ast_free(left); return NULL; }

        NeoASTNode *expr = neo_ast_new(NEO_AST_BINARY_EXPR, line, col);
        expr->binary_expr.left = left;
        expr->binary_expr.right = right;
        expr->binary_expr.op = NEO_OP_AND;
        left = expr;
    }

    return left;
}

static NeoASTNode *parse_or_expr(NeoParser *p) {
    NeoASTNode *left = parse_and_expr(p);
    if (!left) return NULL;

    while (parser_match(p, NEO_TOK_OR)) {
        uint32_t line = p->previous.line;
        uint32_t col = p->previous.column;
        NeoASTNode *right = parse_and_expr(p);
        if (!right) { neo_ast_free(left); return NULL; }

        NeoASTNode *expr = neo_ast_new(NEO_AST_BINARY_EXPR, line, col);
        expr->binary_expr.left = left;
        expr->binary_expr.right = right;
        expr->binary_expr.op = NEO_OP_OR;
        left = expr;
    }

    return left;
}

static NeoASTNode *parse_expression(NeoParser *p) {
    return parse_or_expr(p);
}

/* ── Parse value literal for INSERT ──────────────────────────────── */

static bool parse_value_literal(NeoParser *p, NeoValue *out) {
    if (parser_match(p, NEO_TOK_INT)) {
        *out = neo_value_i64(p->previous.int_val);
        return true;
    }
    if (parser_match(p, NEO_TOK_FLOAT)) {
        *out = neo_value_f64(p->previous.float_val);
        return true;
    }
    if (parser_match(p, NEO_TOK_STRING)) {
        *out = neo_value_str(p->previous.str_val);
        free(p->previous.str_val);
        p->previous.str_val = NULL;
        return true;
    }
    if (parser_match(p, NEO_TOK_TRUE)) {
        *out = neo_value_bool(true);
        return true;
    }
    if (parser_match(p, NEO_TOK_FALSE)) {
        *out = neo_value_bool(false);
        return true;
    }
    /* Negative number */
    if (parser_match(p, NEO_TOK_MINUS)) {
        if (parser_match(p, NEO_TOK_INT)) {
            *out = neo_value_i64(-p->previous.int_val);
            return true;
        }
        if (parser_match(p, NEO_TOK_FLOAT)) {
            *out = neo_value_f64(-p->previous.float_val);
            return true;
        }
    }
    return false;
}

/* ── STATIC Node Definition ─────────────────────────────────────── */

static NeoASTNode *parse_schema_def(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_NODE, "expected 'Node' after 'STATIC'")) return NULL;
    if (!parser_consume(p, NEO_TOK_IDENT, "expected node name")) return NULL;

    char *name = parser_extract_string(&p->previous);

    if (!parser_consume(p, NEO_TOK_LBRACE, "expected '{'")) { free(name); return NULL; }

    /* Parse fields */
    uint32_t cap = 16;
    uint32_t count = 0;
    NeoFieldDef *fields = (NeoFieldDef *)neo_calloc(cap, sizeof(NeoFieldDef));

    while (!parser_check(p, NEO_TOK_RBRACE) && !parser_check(p, NEO_TOK_EOF)) {
        if (!parser_consume(p, NEO_TOK_IDENT, "expected field name")) break;
        char *field_name = parser_extract_string(&p->previous);

        if (!parser_consume(p, NEO_TOK_COLON, "expected ':' after field name")) {
            free(field_name);
            break;
        }

        if (!is_type_token(p->current.kind)) {
            p->had_error = true;
            p->last_error = neo_error(NEO_ERR_SYNTAX,
                "%s:%u: expected type (u8, u16, u32, u64, i8, i16, i32, i64, f32, f64, str, bool)",
                p->lexer.filename, p->current.line);
            fprintf(stderr, "%s\n", p->last_error.error);
            free(field_name);
            break;
        }

        NeoType type = token_to_type(p->current.kind);
        parser_advance(p);

        uint32_t array_size = 0;
        if (parser_match(p, NEO_TOK_LBRACKET)) {
            if (!parser_consume(p, NEO_TOK_INT, "expected array size")) {
                free(field_name);
                break;
            }
            array_size = (uint32_t)p->previous.int_val;
            if (!parser_consume(p, NEO_TOK_RBRACKET, "expected ']'")) {
                free(field_name);
                break;
            }
        }

        if (count >= cap) {
            cap *= 2;
            fields = (NeoFieldDef *)neo_realloc(fields, cap * sizeof(NeoFieldDef));
        }

        fields[count].name = field_name;
        fields[count].type = type;
        fields[count].array_size = array_size;
        count++;

        /* Optional comma between fields */
        parser_match(p, NEO_TOK_COMMA);
    }

    if (!parser_consume(p, NEO_TOK_RBRACE, "expected '}'")) {
        free(name);
        for (uint32_t i = 0; i < count; i++) free(fields[i].name);
        free(fields);
        return NULL;
    }

    NeoASTNode *node = neo_ast_new(NEO_AST_SCHEMA_DEF, line, col);
    node->schema_def.name = name;
    node->schema_def.fields = fields;
    node->schema_def.field_count = count;

    /* Optional semicolon */
    parser_match(p, NEO_TOK_SEMICOLON);

    return node;
}

/* ── GET query ───────────────────────────────────────────────────── */

static NeoASTNode *parse_get(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    NeoASTNode *node = neo_ast_new(NEO_AST_GET, line, col);
    node->get.fields = NULL;
    node->get.field_count = 0;
    node->get.from_table = NULL;
    node->get.is_star = false;

    /* GET * or GET field1, field2, ... */
    if (parser_match(p, NEO_TOK_STAR)) {
        node->get.is_star = true;
    } else {
        uint32_t cap = 8;
        node->get.fields = (char **)neo_calloc(cap, sizeof(char *));

        if (!parser_consume(p, NEO_TOK_IDENT, "expected field name or '*'")) {
            neo_ast_free(node);
            return NULL;
        }
        node->get.fields[0] = parser_extract_string(&p->previous);
        node->get.field_count = 1;

        while (parser_match(p, NEO_TOK_COMMA)) {
            if (!parser_consume(p, NEO_TOK_IDENT, "expected field name")) {
                neo_ast_free(node);
                return NULL;
            }
            if (node->get.field_count >= cap) {
                cap *= 2;
                node->get.fields = (char **)neo_realloc(node->get.fields, cap * sizeof(char *));
            }
            node->get.fields[node->get.field_count++] = parser_extract_string(&p->previous);
        }
    }

    /* FROM table */
    if (parser_match(p, NEO_TOK_FROM)) {
        if (!parser_consume(p, NEO_TOK_IDENT, "expected table name after FROM")) {
            neo_ast_free(node);
            return NULL;
        }
        node->get.from_table = parser_extract_string(&p->previous);
    }

    return node;
}

/* ── INSERT INTO table VALUES (...) ──────────────────────────────── */

static NeoASTNode *parse_insert(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_INTO, "expected 'INTO' after 'INSERT'")) return NULL;
    if (!parser_consume(p, NEO_TOK_IDENT, "expected table name")) return NULL;

    char *table = parser_extract_string(&p->previous);

    if (!parser_consume(p, NEO_TOK_VALUES, "expected 'VALUES'")) {
        free(table);
        return NULL;
    }
    if (!parser_consume(p, NEO_TOK_LPAREN, "expected '('")) {
        free(table);
        return NULL;
    }

    uint32_t cap = 16;
    uint32_t count = 0;
    NeoValue *values = (NeoValue *)neo_calloc(cap, sizeof(NeoValue));

    NeoValue val;
    if (!parse_value_literal(p, &val)) {
        p->had_error = true;
        p->last_error = neo_error(NEO_ERR_SYNTAX, "%s:%u: expected value",
            p->lexer.filename, p->current.line);
        fprintf(stderr, "%s\n", p->last_error.error);
        free(table);
        free(values);
        return NULL;
    }
    values[count++] = val;

    while (parser_match(p, NEO_TOK_COMMA)) {
        if (!parse_value_literal(p, &val)) break;
        if (count >= cap) {
            cap *= 2;
            values = (NeoValue *)neo_realloc(values, cap * sizeof(NeoValue));
        }
        values[count++] = val;
    }

    if (!parser_consume(p, NEO_TOK_RPAREN, "expected ')'")) {
        free(table);
        for (uint32_t i = 0; i < count; i++) neo_value_free(&values[i]);
        free(values);
        return NULL;
    }

    NeoASTNode *node = neo_ast_new(NEO_AST_INSERT, line, col);
    node->insert_def.table = table;
    node->insert_def.values = values;
    node->insert_def.value_count = count;

    parser_match(p, NEO_TOK_SEMICOLON);
    return node;
}

/* ── DELETE FROM table WHERE ... ─────────────────────────────────── */

static NeoASTNode *parse_delete(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_FROM, "expected 'FROM' after 'DELETE'")) return NULL;
    if (!parser_consume(p, NEO_TOK_IDENT, "expected table name")) return NULL;

    char *table = parser_extract_string(&p->previous);

    NeoASTNode *cond = NULL;
    if (parser_match(p, NEO_TOK_WHERE)) {
        cond = parse_expression(p);
    }

    NeoASTNode *node = neo_ast_new(NEO_AST_DELETE, line, col);
    node->delete_def.table = table;
    node->delete_def.condition = cond;

    parser_match(p, NEO_TOK_SEMICOLON);
    return node;
}

/* ── UPDATE table SET f=v WHERE ... ──────────────────────────────── */

static NeoASTNode *parse_update(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_IDENT, "expected table name")) return NULL;
    char *table = parser_extract_string(&p->previous);

    if (!parser_consume(p, NEO_TOK_SET, "expected 'SET'")) {
        free(table);
        return NULL;
    }

    uint32_t cap = 8;
    uint32_t count = 0;
    char **fields = (char **)neo_calloc(cap, sizeof(char *));
    NeoValue *values = (NeoValue *)neo_calloc(cap, sizeof(NeoValue));

    for (;;) {
        if (!parser_consume(p, NEO_TOK_IDENT, "expected field name")) break;
        char *fname = parser_extract_string(&p->previous);
        if (!parser_consume(p, NEO_TOK_ASSIGN, "expected '='")) {
            free(fname);
            break;
        }
        NeoValue val;
        if (!parse_value_literal(p, &val)) {
            free(fname);
            break;
        }

        if (count >= cap) {
            cap *= 2;
            fields = (char **)neo_realloc(fields, cap * sizeof(char *));
            values = (NeoValue *)neo_realloc(values, cap * sizeof(NeoValue));
        }
        fields[count] = fname;
        values[count] = val;
        count++;

        if (!parser_match(p, NEO_TOK_COMMA)) break;
    }

    NeoASTNode *cond = NULL;
    if (parser_match(p, NEO_TOK_WHERE)) {
        cond = parse_expression(p);
    }

    NeoASTNode *node = neo_ast_new(NEO_AST_UPDATE, line, col);
    node->update_def.table = table;
    node->update_def.set_fields = fields;
    node->update_def.set_values = values;
    node->update_def.set_count = count;
    node->update_def.condition = cond;

    parser_match(p, NEO_TOK_SEMICOLON);
    return node;
}

/* ── DROP Node <name> ────────────────────────────────────────────── */

static NeoASTNode *parse_drop(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_NODE, "expected 'Node' after 'DROP'")) return NULL;
    if (!parser_consume(p, NEO_TOK_IDENT, "expected node name")) return NULL;

    NeoASTNode *node = neo_ast_new(NEO_AST_DROP, line, col);
    node->drop_target = parser_extract_string(&p->previous);

    parser_match(p, NEO_TOK_SEMICOLON);
    return node;
}

/* ── DESCRIBE <name> ─────────────────────────────────────────────── */

static NeoASTNode *parse_describe(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_IDENT, "expected node name")) return NULL;

    NeoASTNode *node = neo_ast_new(NEO_AST_DESCRIBE, line, col);
    node->describe_target = parser_extract_string(&p->previous);

    parser_match(p, NEO_TOK_SEMICOLON);
    return node;
}

/* ── USING ARENA(size) <body> ────────────────────────────────────── */

static NeoASTNode *parse_using_arena(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    if (!parser_consume(p, NEO_TOK_ARENA, "expected 'ARENA' after 'USING'")) return NULL;
    if (!parser_consume(p, NEO_TOK_LPAREN, "expected '('")) return NULL;
    if (!parser_consume(p, NEO_TOK_INT, "expected arena size")) return NULL;

    uint64_t size = (uint64_t)p->previous.int_val;

    if (!parser_consume(p, NEO_TOK_RPAREN, "expected ')'")) return NULL;

    NeoASTNode *body = parse_statement(p);
    if (!body) return NULL;

    NeoASTNode *node = neo_ast_new(NEO_AST_USING_ARENA, line, col);
    node->using_arena.arena_size = size;
    node->using_arena.body = body;
    return node;
}

/* ── Pipeline: Source -> SIFT ... -> GET ... ──────────────────────── */

static NeoASTNode *parse_pipeline_from_source(NeoParser *p, char *source_name) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    uint32_t cap = 8;
    uint32_t count = 0;
    NeoASTNode **stages = (NeoASTNode **)neo_calloc(cap, sizeof(NeoASTNode *));

    /* Parse pipeline stages separated by -> */
    for (;;) {
        NeoASTNode *stage = NULL;

        if (parser_match(p, NEO_TOK_SIFT)) {
            stage = neo_ast_new(NEO_AST_SIFT, p->previous.line, p->previous.column);
            stage->sift.condition = parse_expression(p);
        } else if (parser_match(p, NEO_TOK_GET)) {
            stage = parse_get(p);
        } else if (parser_match(p, NEO_TOK_TENSOR)) {
            stage = neo_ast_new(NEO_AST_TENSOR, p->previous.line, p->previous.column);
            if (parser_check(p, NEO_TOK_IDENT)) {
                parser_advance(p);
                stage->tensor.field = parser_extract_string(&p->previous);
            } else {
                stage->tensor.field = NULL;
            }
        } else if (parser_match(p, NEO_TOK_NORMALIZE)) {
            stage = neo_ast_new(NEO_AST_NORMALIZE, p->previous.line, p->previous.column);
        } else if (parser_match(p, NEO_TOK_COUNT) || parser_match(p, NEO_TOK_SUM) ||
                   parser_match(p, NEO_TOK_AVG) || parser_match(p, NEO_TOK_MIN) ||
                   parser_match(p, NEO_TOK_MAX)) {
            NeoASTKind agg_kind;
            switch (p->previous.kind) {
                case NEO_TOK_COUNT: agg_kind = NEO_AST_AGG_COUNT; break;
                case NEO_TOK_SUM:   agg_kind = NEO_AST_AGG_SUM;   break;
                case NEO_TOK_AVG:   agg_kind = NEO_AST_AGG_AVG;   break;
                case NEO_TOK_MIN:   agg_kind = NEO_AST_AGG_MIN;   break;
                case NEO_TOK_MAX:   agg_kind = NEO_AST_AGG_MAX;   break;
                default:            agg_kind = NEO_AST_AGG_COUNT; break;
            }
            stage = neo_ast_new(agg_kind, p->previous.line, p->previous.column);
            if (parser_check(p, NEO_TOK_IDENT)) {
                parser_advance(p);
                stage->func_call.func_name = parser_extract_string(&p->previous);
            }
        } else {
            break;
        }

        if (!stage) break;

        if (count >= cap) {
            cap *= 2;
            stages = (NeoASTNode **)neo_realloc(stages, cap * sizeof(NeoASTNode *));
        }
        stages[count++] = stage;

        if (!parser_match(p, NEO_TOK_ARROW)) break;
    }

    if (count == 0) {
        /* Not a pipeline, just a table reference — make it a GET * */
        free(stages);
        NeoASTNode *node = neo_ast_new(NEO_AST_GET, line, col);
        node->get.is_star = true;
        node->get.from_table = source_name;
        node->get.fields = NULL;
        node->get.field_count = 0;
        parser_match(p, NEO_TOK_SEMICOLON);
        return node;
    }

    NeoASTNode *pipe = neo_ast_new(NEO_AST_PIPELINE, line, col);
    pipe->pipeline.source = source_name;
    pipe->pipeline.stages = stages;
    pipe->pipeline.stage_count = count;

    parser_match(p, NEO_TOK_SEMICOLON);
    return pipe;
}

/* ── AUDIT ───────────────────────────────────────────────────────── */

static NeoASTNode *parse_audit(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    NeoASTNode *query = parse_statement(p);

    NeoASTNode *node = neo_ast_new(NEO_AST_AUDIT, line, col);
    node->audit.query = query;
    return node;
}

/* ── FUZZ ────────────────────────────────────────────────────────── */

static NeoASTNode *parse_fuzz(NeoParser *p) {
    uint32_t line = p->previous.line;
    uint32_t col = p->previous.column;

    NeoASTNode *query = parse_statement(p);

    char *target = NULL;
    uint32_t strength = 100; /* default */

    if (parser_match(p, NEO_TOK_TARGET)) {
        if (parser_consume(p, NEO_TOK_IDENT, "expected target property")) {
            target = parser_extract_string(&p->previous);
        }
    }

    if (parser_match(p, NEO_TOK_STRENGTH)) {
        if (parser_consume(p, NEO_TOK_INT, "expected strength value")) {
            strength = (uint32_t)p->previous.int_val;
        }
    }

    NeoASTNode *node = neo_ast_new(NEO_AST_FUZZ, line, col);
    node->fuzz.query = query;
    node->fuzz.target = target;
    node->fuzz.strength = strength;

    parser_match(p, NEO_TOK_SEMICOLON);
    return node;
}

/* ── Statement ───────────────────────────────────────────────────── */

static NeoASTNode *parse_statement(NeoParser *p) {
    if (parser_check(p, NEO_TOK_EOF)) return NULL;

    /* STATIC Node ... */
    if (parser_match(p, NEO_TOK_STATIC)) return parse_schema_def(p);

    /* GET ... FROM ... */
    if (parser_match(p, NEO_TOK_GET)) {
        NeoASTNode *node = parse_get(p);
        parser_match(p, NEO_TOK_SEMICOLON);
        return node;
    }

    /* INSERT INTO ... */
    if (parser_match(p, NEO_TOK_INSERT)) return parse_insert(p);

    /* DELETE FROM ... */
    if (parser_match(p, NEO_TOK_DELETE)) return parse_delete(p);

    /* UPDATE ... SET ... */
    if (parser_match(p, NEO_TOK_UPDATE)) return parse_update(p);

    /* DROP Node ... */
    if (parser_match(p, NEO_TOK_DROP)) return parse_drop(p);

    /* SHOW NODES */
    if (parser_match(p, NEO_TOK_SHOW)) {
        parser_consume(p, NEO_TOK_NODES, "expected 'NODES' after 'SHOW'");
        parser_match(p, NEO_TOK_SEMICOLON);
        return neo_ast_new(NEO_AST_SHOW_NODES, p->previous.line, p->previous.column);
    }

    /* DESCRIBE <name> */
    if (parser_match(p, NEO_TOK_DESCRIBE)) return parse_describe(p);

    /* USING ARENA(...) ... */
    if (parser_match(p, NEO_TOK_USING)) return parse_using_arena(p);

    /* AUDIT ... */
    if (parser_match(p, NEO_TOK_AUDIT)) return parse_audit(p);

    /* FUZZ ... */
    if (parser_match(p, NEO_TOK_FUZZ)) return parse_fuzz(p);

    /* Identifier -> pipeline or bare table reference */
    if (parser_match(p, NEO_TOK_IDENT)) {
        char *name = parser_extract_string(&p->previous);
        if (parser_match(p, NEO_TOK_ARROW)) {
            return parse_pipeline_from_source(p, name);
        }
        /* Just a table name by itself — treat as GET * FROM table */
        NeoASTNode *node = neo_ast_new(NEO_AST_GET, p->previous.line, p->previous.column);
        node->get.is_star = true;
        node->get.from_table = name;
        node->get.fields = NULL;
        node->get.field_count = 0;
        parser_match(p, NEO_TOK_SEMICOLON);
        return node;
    }

    /* Skip unknown tokens */
    p->had_error = true;
    p->last_error = neo_error(NEO_ERR_SYNTAX,
        "%s:%u:%u: unexpected token '%s'",
        p->lexer.filename, p->current.line, p->current.column,
        neo_token_kind_str(p->current.kind));
    fprintf(stderr, "%s\n", p->last_error.error);
    parser_advance(p);
    return NULL;
}

/* ── Public API ──────────────────────────────────────────────────── */

void neo_parser_init(NeoParser *parser, const char *source, const char *filename) {
    memset(parser, 0, sizeof(NeoParser));
    neo_lexer_init(&parser->lexer, source, filename);
    parser->arena = neo_arena_create(64 * 1024);
    parser->had_error = false;
    parser->panic_mode = false;
    parser->last_error = neo_ok();
    parser_advance(parser); /* prime the first token */
}

NeoASTNode *neo_parser_parse_statement(NeoParser *parser) {
    if (parser_check(parser, NEO_TOK_EOF)) return NULL;
    return parse_statement(parser);
}

NeoASTNode **neo_parser_parse_all(NeoParser *parser, uint32_t *count) {
    uint32_t cap = 32;
    uint32_t n = 0;
    NeoASTNode **stmts = (NeoASTNode **)neo_calloc(cap, sizeof(NeoASTNode *));

    while (!parser_check(parser, NEO_TOK_EOF)) {
        NeoASTNode *stmt = parse_statement(parser);
        if (!stmt) {
            if (parser_check(parser, NEO_TOK_EOF)) break;
            continue;
        }
        if (n >= cap) {
            cap *= 2;
            stmts = (NeoASTNode **)neo_realloc(stmts, cap * sizeof(NeoASTNode *));
        }
        stmts[n++] = stmt;
    }

    *count = n;
    return stmts;
}

void neo_parser_destroy(NeoParser *parser) {
    if (parser->arena) {
        neo_arena_destroy(parser->arena);
        parser->arena = NULL;
    }
}

bool neo_parser_had_error(const NeoParser *parser) {
    return parser->had_error;
}

NeoResult neo_parser_last_error(const NeoParser *parser) {
    return parser->last_error;
}
