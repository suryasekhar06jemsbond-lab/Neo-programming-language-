/*
 * NEO Database Engine
 * Comptime Schema System
 *
 * STATIC schemas are validated at parse time ("comptime").
 * If a query doesn't match the schema's type constraints,
 * it fails before execution — zero runtime overhead.
 *
 * Usage: STATIC Node Users { ID: u64, Name: str, Vector: f32[512] };
 */

#ifndef NEO_SCHEMA_H
#define NEO_SCHEMA_H

#include "neo.h"
#include "ast.h"

/* ── Schema Field ────────────────────────────────────────────────── */

typedef struct {
    char     name[NEO_MAX_IDENTIFIER];
    NeoType  type;
    uint32_t array_size;    /* 0 for scalar, > 0 for fixed-size arrays */
    size_t   offset;        /* byte offset within a row */
    size_t   size;          /* total size in bytes (type_size * max(1, array_size)) */
} NeoSchemaField;

/* ── Schema ──────────────────────────────────────────────────────── */

typedef struct {
    char           name[NEO_MAX_IDENTIFIER];
    NeoSchemaField fields[NEO_MAX_FIELDS];
    uint32_t       field_count;
    size_t         row_size;    /* total size of one row in bytes */
    bool           is_frozen;   /* once stored, schema cannot be modified */
} NeoSchema;

/* ── Schema Registry ─────────────────────────────────────────────── */

typedef struct {
    NeoSchema  schemas[NEO_MAX_SCHEMAS];
    uint32_t   count;
} NeoSchemaRegistry;

/* ── API ─────────────────────────────────────────────────────────── */

/* Initialize the schema registry */
void neo_schema_registry_init(NeoSchemaRegistry *reg);

/* Register a schema from an AST node (comptime validation) */
NeoResult neo_schema_register(NeoSchemaRegistry *reg, const NeoASTNode *node);

/* Look up a schema by name */
NeoSchema *neo_schema_lookup(NeoSchemaRegistry *reg, const char *name);

/* Remove a schema by name */
NeoResult neo_schema_drop(NeoSchemaRegistry *reg, const char *name);

/* Validate that a value matches a field's type (comptime check) */
NeoResult neo_schema_validate_value(const NeoSchemaField *field, const NeoValue *value);

/* Validate that a row matches a schema */
NeoResult neo_schema_validate_row(const NeoSchema *schema, const NeoValue *values, uint32_t count);

/* Validate that field names exist in a schema */
NeoResult neo_schema_validate_fields(const NeoSchema *schema, char **names, uint32_t count);

/* Find a field by name, returns index or -1 */
int neo_schema_field_index(const NeoSchema *schema, const char *name);

/* Print schema info */
void neo_schema_print(const NeoSchema *schema, FILE *out);

/* List all schemas */
void neo_schema_list(const NeoSchemaRegistry *reg, FILE *out);

#endif /* NEO_SCHEMA_H */
