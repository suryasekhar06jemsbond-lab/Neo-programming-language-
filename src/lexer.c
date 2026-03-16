/*
 * NEO Database Engine
 * Lexer Implementation
 *
 * Tokenizes NEO source into a stream of tokens.
 */

#include "lexer.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ── Keyword Table ───────────────────────────────────────────────── */

typedef struct {
    const char   *word;
    NeoTokenKind  kind;
} NeoKeyword;

static const NeoKeyword keywords[] = {
    { "STATIC",    NEO_TOK_STATIC    },
    { "Node",      NEO_TOK_NODE      },
    { "SIFT",      NEO_TOK_SIFT      },
    { "GET",       NEO_TOK_GET       },
    { "TENSOR",    NEO_TOK_TENSOR    },
    { "NORMALIZE", NEO_TOK_NORMALIZE },
    { "USING",     NEO_TOK_USING     },
    { "ARENA",     NEO_TOK_ARENA     },
    { "FROM",      NEO_TOK_FROM      },
    { "AUDIT",     NEO_TOK_AUDIT     },
    { "FUZZ",      NEO_TOK_FUZZ      },
    { "TARGET",    NEO_TOK_TARGET    },
    { "STRENGTH",  NEO_TOK_STRENGTH  },
    { "LITERAL",   NEO_TOK_LITERAL   },
    { "INSERT",    NEO_TOK_INSERT    },
    { "DELETE",    NEO_TOK_DELETE    },
    { "UPDATE",    NEO_TOK_UPDATE    },
    { "SET",       NEO_TOK_SET       },
    { "WHERE",     NEO_TOK_WHERE     },
    { "INTO",      NEO_TOK_INTO      },
    { "VALUES",    NEO_TOK_VALUES    },
    { "AND",       NEO_TOK_AND       },
    { "OR",        NEO_TOK_OR        },
    { "NOT",       NEO_TOK_NOT       },
    { "true",      NEO_TOK_TRUE      },
    { "false",     NEO_TOK_FALSE     },
    { "DROP",      NEO_TOK_DROP      },
    { "SHOW",      NEO_TOK_SHOW      },
    { "NODES",     NEO_TOK_NODES     },
    { "DESCRIBE",  NEO_TOK_DESCRIBE  },
    { "COUNT",     NEO_TOK_COUNT     },
    { "SUM",       NEO_TOK_SUM       },
    { "AVG",       NEO_TOK_AVG       },
    { "MIN",       NEO_TOK_MIN       },
    { "MAX",       NEO_TOK_MAX       },
    /* Types */
    { "u8",        NEO_TOK_TYPE_U8   },
    { "u16",       NEO_TOK_TYPE_U16  },
    { "u32",       NEO_TOK_TYPE_U32  },
    { "u64",       NEO_TOK_TYPE_U64  },
    { "i8",        NEO_TOK_TYPE_I8   },
    { "i16",       NEO_TOK_TYPE_I16  },
    { "i32",       NEO_TOK_TYPE_I32  },
    { "i64",       NEO_TOK_TYPE_I64  },
    { "f32",       NEO_TOK_TYPE_F32  },
    { "f64",       NEO_TOK_TYPE_F64  },
    { "str",       NEO_TOK_TYPE_STR  },
    { "bool",      NEO_TOK_TYPE_BOOL },
    { NULL,        NEO_TOK_EOF       },
};

/* ── Token Kind Strings ──────────────────────────────────────────── */

const char *neo_token_kind_str(NeoTokenKind kind) {
    switch (kind) {
        case NEO_TOK_INT:        return "INT";
        case NEO_TOK_FLOAT:      return "FLOAT";
        case NEO_TOK_STRING:     return "STRING";
        case NEO_TOK_IDENT:      return "IDENT";
        case NEO_TOK_STATIC:     return "STATIC";
        case NEO_TOK_NODE:       return "Node";
        case NEO_TOK_SIFT:       return "SIFT";
        case NEO_TOK_GET:        return "GET";
        case NEO_TOK_TENSOR:     return "TENSOR";
        case NEO_TOK_NORMALIZE:  return "NORMALIZE";
        case NEO_TOK_USING:      return "USING";
        case NEO_TOK_ARENA:      return "ARENA";
        case NEO_TOK_FROM:       return "FROM";
        case NEO_TOK_AUDIT:      return "AUDIT";
        case NEO_TOK_FUZZ:       return "FUZZ";
        case NEO_TOK_TARGET:     return "TARGET";
        case NEO_TOK_STRENGTH:   return "STRENGTH";
        case NEO_TOK_LITERAL:    return "LITERAL";
        case NEO_TOK_INSERT:     return "INSERT";
        case NEO_TOK_DELETE:     return "DELETE";
        case NEO_TOK_UPDATE:     return "UPDATE";
        case NEO_TOK_SET:        return "SET";
        case NEO_TOK_WHERE:      return "WHERE";
        case NEO_TOK_INTO:       return "INTO";
        case NEO_TOK_VALUES:     return "VALUES";
        case NEO_TOK_AND:        return "AND";
        case NEO_TOK_OR:         return "OR";
        case NEO_TOK_NOT:        return "NOT";
        case NEO_TOK_TRUE:       return "true";
        case NEO_TOK_FALSE:      return "false";
        case NEO_TOK_DROP:       return "DROP";
        case NEO_TOK_SHOW:       return "SHOW";
        case NEO_TOK_NODES:      return "NODES";
        case NEO_TOK_DESCRIBE:   return "DESCRIBE";
        case NEO_TOK_COUNT:      return "COUNT";
        case NEO_TOK_SUM:        return "SUM";
        case NEO_TOK_AVG:        return "AVG";
        case NEO_TOK_MIN:        return "MIN";
        case NEO_TOK_MAX:        return "MAX";
        case NEO_TOK_TYPE_U8:    return "u8";
        case NEO_TOK_TYPE_U16:   return "u16";
        case NEO_TOK_TYPE_U32:   return "u32";
        case NEO_TOK_TYPE_U64:   return "u64";
        case NEO_TOK_TYPE_I8:    return "i8";
        case NEO_TOK_TYPE_I16:   return "i16";
        case NEO_TOK_TYPE_I32:   return "i32";
        case NEO_TOK_TYPE_I64:   return "i64";
        case NEO_TOK_TYPE_F32:   return "f32";
        case NEO_TOK_TYPE_F64:   return "f64";
        case NEO_TOK_TYPE_STR:   return "str";
        case NEO_TOK_TYPE_BOOL:  return "bool";
        case NEO_TOK_ARROW:      return "->";
        case NEO_TOK_LBRACE:     return "{";
        case NEO_TOK_RBRACE:     return "}";
        case NEO_TOK_LPAREN:     return "(";
        case NEO_TOK_RPAREN:     return ")";
        case NEO_TOK_LBRACKET:   return "[";
        case NEO_TOK_RBRACKET:   return "]";
        case NEO_TOK_SEMICOLON:  return ";";
        case NEO_TOK_COLON:      return ":";
        case NEO_TOK_COMMA:      return ",";
        case NEO_TOK_DOT:        return ".";
        case NEO_TOK_ASSIGN:     return "=";
        case NEO_TOK_GT:         return ">";
        case NEO_TOK_LT:         return "<";
        case NEO_TOK_GE:         return ">=";
        case NEO_TOK_LE:         return "<=";
        case NEO_TOK_EQ:         return "==";
        case NEO_TOK_NE:         return "!=";
        case NEO_TOK_PLUS:       return "+";
        case NEO_TOK_MINUS:      return "-";
        case NEO_TOK_STAR:       return "*";
        case NEO_TOK_SLASH:      return "/";
        case NEO_TOK_PERCENT:    return "%";
        case NEO_TOK_EOF:        return "EOF";
        case NEO_TOK_ERROR:      return "ERROR";
    }
    return "?";
}

/* ── Helpers ─────────────────────────────────────────────────────── */

static inline char peek(const NeoLexer *l) { return *l->current; }
static inline char peek_next(const NeoLexer *l) {
    if (*l->current == '\0') return '\0';
    return l->current[1];
}
static inline bool is_at_end(const NeoLexer *l) { return *l->current == '\0'; }

static char advance(NeoLexer *l) {
    char c = *l->current++;
    l->column++;
    return c;
}

static bool match(NeoLexer *l, char expected) {
    if (is_at_end(l)) return false;
    if (*l->current != expected) return false;
    l->current++;
    l->column++;
    return true;
}

static NeoToken make_token(NeoLexer *l, NeoTokenKind kind) {
    NeoToken tok = {0};
    tok.kind = kind;
    tok.start = l->token_start;
    tok.length = (uint32_t)(l->current - l->token_start);
    tok.line = l->line;
    tok.column = (uint32_t)(l->token_start - l->source + 1);
    return tok;
}

static NeoToken error_token(NeoLexer *l, const char *msg) {
    NeoToken tok = {0};
    tok.kind = NEO_TOK_ERROR;
    tok.start = msg;
    tok.length = (uint32_t)strlen(msg);
    tok.line = l->line;
    tok.column = l->column;
    return tok;
}

/* ── Skip whitespace and comments ────────────────────────────────── */

static void skip_whitespace(NeoLexer *l) {
    for (;;) {
        char c = peek(l);
        switch (c) {
            case ' ':
            case '\t':
            case '\r':
                advance(l);
                break;
            case '\n':
                l->line++;
                l->column = 0;
                advance(l);
                break;
            case '/':
                if (peek_next(l) == '/') {
                    /* Line comment */
                    while (!is_at_end(l) && peek(l) != '\n') advance(l);
                } else if (peek_next(l) == '*') {
                    /* Block comment */
                    advance(l); advance(l);
                    while (!is_at_end(l)) {
                        if (peek(l) == '\n') { l->line++; l->column = 0; }
                        if (peek(l) == '*' && peek_next(l) == '/') {
                            advance(l); advance(l);
                            break;
                        }
                        advance(l);
                    }
                } else {
                    return;
                }
                break;
            default:
                return;
        }
    }
}

/* ── Lex number ──────────────────────────────────────────────────── */

static NeoToken lex_number(NeoLexer *l) {
    bool is_float = false;

    /* Hex: 0x... */
    if (peek(l) == '0' && (peek_next(l) == 'x' || peek_next(l) == 'X')) {
        advance(l); advance(l);
        while (isxdigit(peek(l))) advance(l);
        NeoToken tok = make_token(l, NEO_TOK_INT);
        tok.int_val = strtoll(l->token_start, NULL, 16);
        return tok;
    }

    while (isdigit(peek(l))) advance(l);

    /* Decimal point */
    if (peek(l) == '.' && isdigit(peek_next(l))) {
        is_float = true;
        advance(l);
        while (isdigit(peek(l))) advance(l);
    }

    /* Exponent */
    if (peek(l) == 'e' || peek(l) == 'E') {
        is_float = true;
        advance(l);
        if (peek(l) == '+' || peek(l) == '-') advance(l);
        while (isdigit(peek(l))) advance(l);
    }

    if (is_float) {
        NeoToken tok = make_token(l, NEO_TOK_FLOAT);
        tok.float_val = strtod(l->token_start, NULL);
        return tok;
    }

    NeoToken tok = make_token(l, NEO_TOK_INT);
    tok.int_val = strtoll(l->token_start, NULL, 10);
    return tok;
}

/* ── Lex string ──────────────────────────────────────────────────── */

static NeoToken lex_string(NeoLexer *l) {
    /* Opening quote already consumed */
    size_t cap = 64;
    size_t len = 0;
    char *buf = (char *)malloc(cap);

    while (!is_at_end(l) && peek(l) != '"') {
        if (peek(l) == '\n') {
            free(buf);
            return error_token(l, "unterminated string (newline)");
        }

        char c = advance(l);
        if (c == '\\') {
            if (is_at_end(l)) {
                free(buf);
                return error_token(l, "unterminated escape sequence");
            }
            char esc = advance(l);
            switch (esc) {
                case 'n':  c = '\n'; break;
                case 't':  c = '\t'; break;
                case 'r':  c = '\r'; break;
                case '\\': c = '\\'; break;
                case '"':  c = '"';  break;
                case '0':  c = '\0'; break;
                default:   c = esc;  break;
            }
        }

        if (len + 1 >= cap) {
            cap *= 2;
            buf = (char *)realloc(buf, cap);
        }
        buf[len++] = c;
    }

    if (is_at_end(l)) {
        free(buf);
        return error_token(l, "unterminated string");
    }

    advance(l); /* closing quote */
    buf[len] = '\0';

    NeoToken tok = make_token(l, NEO_TOK_STRING);
    tok.str_val = buf;
    return tok;
}

/* ── Lex identifier/keyword ──────────────────────────────────────── */

static NeoToken lex_identifier(NeoLexer *l) {
    while (isalnum(peek(l)) || peek(l) == '_') advance(l);

    uint32_t length = (uint32_t)(l->current - l->token_start);

    /* Check keywords */
    for (int i = 0; keywords[i].word != NULL; i++) {
        if (strlen(keywords[i].word) == length &&
            memcmp(l->token_start, keywords[i].word, length) == 0) {
            return make_token(l, keywords[i].kind);
        }
    }

    return make_token(l, NEO_TOK_IDENT);
}

/* ── Initialize ──────────────────────────────────────────────────── */

void neo_lexer_init(NeoLexer *lexer, const char *source, const char *filename) {
    lexer->source = source;
    lexer->current = source;
    lexer->token_start = source;
    lexer->line = 1;
    lexer->column = 1;
    lexer->filename = filename ? filename : "<input>";
    lexer->last_error = neo_ok();
}

/* ── Next Token ──────────────────────────────────────────────────── */

NeoToken neo_lexer_next(NeoLexer *lexer) {
    skip_whitespace(lexer);
    lexer->token_start = lexer->current;

    if (is_at_end(lexer)) return make_token(lexer, NEO_TOK_EOF);

    char c = advance(lexer);

    /* Identifiers and keywords */
    if (isalpha(c) || c == '_') return lex_identifier(lexer);

    /* Numbers */
    if (isdigit(c)) return lex_number(lexer);

    /* Strings */
    if (c == '"') return lex_string(lexer);

    /* Operators and punctuation */
    switch (c) {
        case '{': return make_token(lexer, NEO_TOK_LBRACE);
        case '}': return make_token(lexer, NEO_TOK_RBRACE);
        case '(': return make_token(lexer, NEO_TOK_LPAREN);
        case ')': return make_token(lexer, NEO_TOK_RPAREN);
        case '[': return make_token(lexer, NEO_TOK_LBRACKET);
        case ']': return make_token(lexer, NEO_TOK_RBRACKET);
        case ';': return make_token(lexer, NEO_TOK_SEMICOLON);
        case ':': return make_token(lexer, NEO_TOK_COLON);
        case ',': return make_token(lexer, NEO_TOK_COMMA);
        case '.': return make_token(lexer, NEO_TOK_DOT);
        case '+': return make_token(lexer, NEO_TOK_PLUS);
        case '*': return make_token(lexer, NEO_TOK_STAR);
        case '/': return make_token(lexer, NEO_TOK_SLASH);
        case '%': return make_token(lexer, NEO_TOK_PERCENT);
        case '-':
            if (match(lexer, '>')) return make_token(lexer, NEO_TOK_ARROW);
            return make_token(lexer, NEO_TOK_MINUS);
        case '>':
            if (match(lexer, '=')) return make_token(lexer, NEO_TOK_GE);
            return make_token(lexer, NEO_TOK_GT);
        case '<':
            if (match(lexer, '=')) return make_token(lexer, NEO_TOK_LE);
            return make_token(lexer, NEO_TOK_LT);
        case '=':
            if (match(lexer, '=')) return make_token(lexer, NEO_TOK_EQ);
            return make_token(lexer, NEO_TOK_ASSIGN);
        case '!':
            if (match(lexer, '=')) return make_token(lexer, NEO_TOK_NE);
            return error_token(lexer, "unexpected character '!'");
    }

    return error_token(lexer, "unexpected character");
}

/* ── Peek ────────────────────────────────────────────────────────── */

NeoToken neo_lexer_peek(NeoLexer *lexer) {
    /* Save state */
    const char *saved_current = lexer->current;
    const char *saved_start = lexer->token_start;
    uint32_t saved_line = lexer->line;
    uint32_t saved_col = lexer->column;

    NeoToken tok = neo_lexer_next(lexer);

    /* Restore state */
    lexer->current = saved_current;
    lexer->token_start = saved_start;
    lexer->line = saved_line;
    lexer->column = saved_col;

    return tok;
}

/* ── Free ────────────────────────────────────────────────────────── */

void neo_token_free(NeoToken *tok) {
    if (tok && tok->kind == NEO_TOK_STRING && tok->str_val) {
        free(tok->str_val);
        tok->str_val = NULL;
    }
}
