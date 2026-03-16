/*
 * NEO Database Engine
 * Abstract Syntax Tree
 *
 * Defines all AST node types for the NEO language.
 */

#ifndef NEO_AST_H
#define NEO_AST_H

#include "neo.h"

/* ── AST Node Kinds ──────────────────────────────────────────────── */

typedef enum {
    /* Schema definitions */
    NEO_AST_SCHEMA_DEF,       /* STATIC Node Users { ... };        */
    NEO_AST_FIELD_DEF,        /* ID: u64                           */

    /* Pipeline */
    NEO_AST_PIPELINE,         /* Users -> SIFT ... -> GET ...;     */

    /* Operations */
    NEO_AST_SIFT,             /* SIFT Age > 20                     */
    NEO_AST_GET,              /* GET Name, Age FROM Users          */
    NEO_AST_TENSOR,           /* TENSOR Stats                      */
    NEO_AST_NORMALIZE,        /* NORMALIZE                         */

    /* DML */
    NEO_AST_INSERT,           /* INSERT INTO Users VALUES (...)    */
    NEO_AST_DELETE,           /* DELETE FROM Users WHERE ...       */
    NEO_AST_UPDATE,           /* UPDATE Users SET ... WHERE ...    */
    NEO_AST_DROP,             /* DROP Node Users                   */

    /* Utility */
    NEO_AST_SHOW_NODES,      /* SHOW NODES                        */
    NEO_AST_DESCRIBE,        /* DESCRIBE Users                    */
    NEO_AST_USING_ARENA,     /* USING ARENA(1024) ...             */
    NEO_AST_AUDIT,           /* AUDIT [Query]                     */
    NEO_AST_FUZZ,            /* FUZZ [Query] TARGET ... STRENGTH  */

    /* Expressions */
    NEO_AST_BINARY_EXPR,     /* a > 20, a == b                    */
    NEO_AST_UNARY_EXPR,      /* NOT x                             */
    NEO_AST_LITERAL,         /* 42, 3.14, "hello", true           */
    NEO_AST_IDENTIFIER,      /* field/table name                  */
    NEO_AST_FUNC_CALL,       /* COUNT, SUM, AVG, MIN, MAX        */

    /* Aggregation */
    NEO_AST_AGG_COUNT,
    NEO_AST_AGG_SUM,
    NEO_AST_AGG_AVG,
    NEO_AST_AGG_MIN,
    NEO_AST_AGG_MAX,

    /* Logical */
    NEO_AST_LOGICAL_AND,     /* AND                               */
    NEO_AST_LOGICAL_OR,      /* OR                                */
} NeoASTKind;

/* ── Binary Operator ─────────────────────────────────────────────── */

typedef enum {
    NEO_OP_GT,    /* >  */
    NEO_OP_LT,    /* <  */
    NEO_OP_GE,    /* >= */
    NEO_OP_LE,    /* <= */
    NEO_OP_EQ,    /* == */
    NEO_OP_NE,    /* != */
    NEO_OP_ADD,   /* +  */
    NEO_OP_SUB,   /* -  */
    NEO_OP_MUL,   /* *  */
    NEO_OP_DIV,   /* /  */
    NEO_OP_MOD,   /* %  */
    NEO_OP_AND,   /* AND */
    NEO_OP_OR,    /* OR  */
} NeoBinaryOp;

/* ── Forward declaration ─────────────────────────────────────────── */

typedef struct NeoASTNode NeoASTNode;

/* ── Field definition ────────────────────────────────────────────── */

typedef struct {
    char    *name;
    NeoType  type;
    uint32_t array_size;   /* 0 if scalar, >0 if array (e.g., f32[512]) */
} NeoFieldDef;

/* ── Schema definition ───────────────────────────────────────────── */

typedef struct {
    char        *name;
    NeoFieldDef *fields;
    uint32_t     field_count;
} NeoSchemaDef;

/* ── Pipeline stage ──────────────────────────────────────────────── */

typedef struct {
    NeoASTNode **stages;
    uint32_t     stage_count;
    char        *source;    /* source table name */
} NeoPipelineDef;

/* ── SIFT (filter) ───────────────────────────────────────────────── */

typedef struct {
    NeoASTNode *condition;
} NeoSiftDef;

/* ── GET (projection) ────────────────────────────────────────────── */

typedef struct {
    char     **fields;
    uint32_t   field_count;
    char      *from_table;
    bool       is_star;       /* GET * */
} NeoGetDef;

/* ── INSERT ──────────────────────────────────────────────────────── */

typedef struct {
    char      *table;
    NeoValue  *values;
    uint32_t   value_count;
} NeoInsertDef;

/* ── DELETE ──────────────────────────────────────────────────────── */

typedef struct {
    char       *table;
    NeoASTNode *condition;
} NeoDeleteDef;

/* ── UPDATE ──────────────────────────────────────────────────────── */

typedef struct {
    char       *table;
    char      **set_fields;
    NeoValue   *set_values;
    uint32_t    set_count;
    NeoASTNode *condition;
} NeoUpdateDef;

/* ── Binary expression ───────────────────────────────────────────── */

typedef struct {
    NeoASTNode *left;
    NeoASTNode *right;
    NeoBinaryOp op;
} NeoBinaryExpr;

/* ── Unary expression ────────────────────────────────────────────── */

typedef struct {
    NeoASTNode *operand;
} NeoUnaryExpr;

/* ── USING ARENA ─────────────────────────────────────────────────── */

typedef struct {
    uint64_t    arena_size;
    NeoASTNode *body;
} NeoUsingArenaDef;

/* ── AUDIT ───────────────────────────────────────────────────────── */

typedef struct {
    NeoASTNode *query;
} NeoAuditDef;

/* ── FUZZ ────────────────────────────────────────────────────────── */

typedef struct {
    NeoASTNode *query;
    char       *target;
    uint32_t    strength;
} NeoFuzzDef;

/* ── TENSOR ──────────────────────────────────────────────────────── */

typedef struct {
    char *field;
} NeoTensorDef;

/* ── Function call (aggregation) ─────────────────────────────────── */

typedef struct {
    char       *func_name;
    NeoASTNode *argument;
} NeoFuncCallDef;

/* ── AST Node ────────────────────────────────────────────────────── */

struct NeoASTNode {
    NeoASTKind kind;
    uint32_t   line;
    uint32_t   column;

    union {
        NeoSchemaDef    schema_def;
        NeoFieldDef     field_def;
        NeoPipelineDef  pipeline;
        NeoSiftDef      sift;
        NeoGetDef       get;
        NeoInsertDef    insert_def;
        NeoDeleteDef    delete_def;
        NeoUpdateDef    update_def;
        NeoBinaryExpr   binary_expr;
        NeoUnaryExpr    unary_expr;
        NeoUsingArenaDef using_arena;
        NeoAuditDef     audit;
        NeoFuzzDef      fuzz;
        NeoTensorDef    tensor;
        NeoFuncCallDef  func_call;
        NeoValue        literal;
        char           *identifier;
        char           *drop_target;
        char           *describe_target;
    };
};

/* ── API ─────────────────────────────────────────────────────────── */

NeoASTNode *neo_ast_new(NeoASTKind kind, uint32_t line, uint32_t col);
void        neo_ast_free(NeoASTNode *node);
void        neo_ast_print(const NeoASTNode *node, int indent);
const char *neo_ast_kind_str(NeoASTKind kind);

#endif /* NEO_AST_H */
