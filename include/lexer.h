/*
 * NEO Database Engine
 * Lexer / Tokenizer
 *
 * Tokenizes NEO source code (.neo files) into a stream of tokens.
 * Supports all NEO keywords, types, operators, and literals.
 */

#ifndef NEO_LEXER_H
#define NEO_LEXER_H

#include "neo.h"

/* ── Token Kinds ─────────────────────────────────────────────────── */

typedef enum {
    /* Literals */
    NEO_TOK_INT,           /* 42, 0xFF          */
    NEO_TOK_FLOAT,         /* 3.14              */
    NEO_TOK_STRING,        /* "hello"           */
    NEO_TOK_IDENT,         /* identifier        */

    /* Keywords */
    NEO_TOK_STATIC,        /* STATIC            */
    NEO_TOK_NODE,          /* Node              */
    NEO_TOK_SIFT,          /* SIFT              */
    NEO_TOK_GET,           /* GET               */
    NEO_TOK_TENSOR,        /* TENSOR            */
    NEO_TOK_NORMALIZE,     /* NORMALIZE         */
    NEO_TOK_USING,         /* USING             */
    NEO_TOK_ARENA,         /* ARENA             */
    NEO_TOK_FROM,          /* FROM              */
    NEO_TOK_AUDIT,         /* AUDIT             */
    NEO_TOK_FUZZ,          /* FUZZ              */
    NEO_TOK_TARGET,        /* TARGET            */
    NEO_TOK_STRENGTH,      /* STRENGTH          */
    NEO_TOK_LITERAL,       /* LITERAL           */
    NEO_TOK_INSERT,        /* INSERT            */
    NEO_TOK_DELETE,        /* DELETE            */
    NEO_TOK_UPDATE,        /* UPDATE            */
    NEO_TOK_SET,           /* SET               */
    NEO_TOK_WHERE,         /* WHERE             */
    NEO_TOK_INTO,          /* INTO              */
    NEO_TOK_VALUES,        /* VALUES            */
    NEO_TOK_AND,           /* AND               */
    NEO_TOK_OR,            /* OR                */
    NEO_TOK_NOT,           /* NOT               */
    NEO_TOK_TRUE,          /* true              */
    NEO_TOK_FALSE,         /* false             */
    NEO_TOK_DROP,          /* DROP              */
    NEO_TOK_SHOW,          /* SHOW              */
    NEO_TOK_NODES,         /* NODES             */
    NEO_TOK_DESCRIBE,      /* DESCRIBE          */
    NEO_TOK_COUNT,         /* COUNT             */
    NEO_TOK_SUM,           /* SUM               */
    NEO_TOK_AVG,           /* AVG               */
    NEO_TOK_MIN,           /* MIN               */
    NEO_TOK_MAX,           /* MAX               */

    /* Types */
    NEO_TOK_TYPE_U8,       /* u8                */
    NEO_TOK_TYPE_U16,      /* u16               */
    NEO_TOK_TYPE_U32,      /* u32               */
    NEO_TOK_TYPE_U64,      /* u64               */
    NEO_TOK_TYPE_I8,       /* i8                */
    NEO_TOK_TYPE_I16,      /* i16               */
    NEO_TOK_TYPE_I32,      /* i32               */
    NEO_TOK_TYPE_I64,      /* i64               */
    NEO_TOK_TYPE_F32,      /* f32               */
    NEO_TOK_TYPE_F64,      /* f64               */
    NEO_TOK_TYPE_STR,      /* str               */
    NEO_TOK_TYPE_BOOL,     /* bool              */

    /* Operators & Punctuation */
    NEO_TOK_ARROW,         /* ->                */
    NEO_TOK_LBRACE,        /* {                 */
    NEO_TOK_RBRACE,        /* }                 */
    NEO_TOK_LPAREN,        /* (                 */
    NEO_TOK_RPAREN,        /* )                 */
    NEO_TOK_LBRACKET,      /* [                 */
    NEO_TOK_RBRACKET,      /* ]                 */
    NEO_TOK_SEMICOLON,     /* ;                 */
    NEO_TOK_COLON,         /* :                 */
    NEO_TOK_COMMA,         /* ,                 */
    NEO_TOK_DOT,           /* .                 */
    NEO_TOK_ASSIGN,        /* =                 */
    NEO_TOK_GT,            /* >                 */
    NEO_TOK_LT,            /* <                 */
    NEO_TOK_GE,            /* >=                */
    NEO_TOK_LE,            /* <=                */
    NEO_TOK_EQ,            /* ==                */
    NEO_TOK_NE,            /* !=                */
    NEO_TOK_PLUS,          /* +                 */
    NEO_TOK_MINUS,         /* -                 */
    NEO_TOK_STAR,          /* *                 */
    NEO_TOK_SLASH,         /* /                 */
    NEO_TOK_PERCENT,       /* %                 */

    /* Special */
    NEO_TOK_EOF,           /* end of input      */
    NEO_TOK_ERROR,         /* lexer error       */
} NeoTokenKind;

/* ── Token ───────────────────────────────────────────────────────── */

typedef struct {
    NeoTokenKind kind;
    const char  *start;      /* pointer into source   */
    uint32_t     length;     /* length of token text  */
    uint32_t     line;       /* 1-based line number   */
    uint32_t     column;     /* 1-based column        */

    /* Parsed literal values */
    union {
        int64_t  int_val;
        double   float_val;
        char    *str_val;    /* heap-allocated for strings */
    };
} NeoToken;

/* ── Lexer State ─────────────────────────────────────────────────── */

typedef struct {
    const char *source;       /* full source text        */
    const char *current;      /* current position        */
    const char *token_start;  /* start of current token  */
    uint32_t    line;         /* current line (1-based)  */
    uint32_t    column;       /* current column          */
    const char *filename;     /* source filename         */
    NeoResult   last_error;   /* last error              */
} NeoLexer;

/* ── API ─────────────────────────────────────────────────────────── */

/* Initialize a lexer with source text */
void neo_lexer_init(NeoLexer *lexer, const char *source, const char *filename);

/* Get the next token */
NeoToken neo_lexer_next(NeoLexer *lexer);

/* Peek at the next token without consuming it */
NeoToken neo_lexer_peek(NeoLexer *lexer);

/* Get token kind as a string (for debugging) */
const char *neo_token_kind_str(NeoTokenKind kind);

/* Free resources owned by a token (e.g., string values) */
void neo_token_free(NeoToken *tok);

#endif /* NEO_LEXER_H */
