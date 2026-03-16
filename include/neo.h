/*
 * NEO Database Engine
 * Core Types and Definitions
 *
 * NEO is a hardware-native execution database engine that uses
 * zero-copy architecture, comptime schemas, and memory-safe pointers.
 *
 * Copyright (c) 2026 NEO Contributors
 * Licensed under MIT License
 */

#ifndef NEO_H
#define NEO_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>

/* ── Version ─────────────────────────────────────────────────────── */

#define NEO_VERSION_MAJOR 1
#define NEO_VERSION_MINOR 0
#define NEO_VERSION_PATCH 0
#define NEO_VERSION_STRING "1.0.0"

/* ── Limits ──────────────────────────────────────────────────────── */

#define NEO_MAX_IDENTIFIER   256
#define NEO_MAX_FIELDS       1024
#define NEO_MAX_PIPELINE     64
#define NEO_MAX_SCHEMAS      256
#define NEO_MAX_TABLES       256
#define NEO_MAX_ERROR        512
#define NEO_MAX_QUERY        65536
#define NEO_PAGE_SIZE        4096
#define NEO_MAX_ROWS         (1ULL << 32)
#define NEO_ARENA_DEFAULT    (1024 * 1024)  /* 1 MB */

/* ── Status Codes ────────────────────────────────────────────────── */

typedef enum {
    NEO_OK = 0,
    NEO_ERR_ALLOC,
    NEO_ERR_SYNTAX,
    NEO_ERR_TYPE,
    NEO_ERR_SCHEMA,
    NEO_ERR_SCHEMA_MISMATCH,
    NEO_ERR_STORAGE,
    NEO_ERR_IO,
    NEO_ERR_MMAP,
    NEO_ERR_PROTOCOL,
    NEO_ERR_SECURITY,
    NEO_ERR_NOT_FOUND,
    NEO_ERR_DUPLICATE,
    NEO_ERR_OVERFLOW,
    NEO_ERR_INVALID,
    NEO_ERR_FUZZ_FAIL,
    NEO_ERR_PIPELINE,
    NEO_ERR_EOF,
} NeoStatus;

/* ── Data Types (explicit bit-widths) ────────────────────────────── */

typedef enum {
    NEO_TYPE_U8 = 0,
    NEO_TYPE_U16,
    NEO_TYPE_U32,
    NEO_TYPE_U64,
    NEO_TYPE_I8,
    NEO_TYPE_I16,
    NEO_TYPE_I32,
    NEO_TYPE_I64,
    NEO_TYPE_F32,
    NEO_TYPE_F64,
    NEO_TYPE_STR,
    NEO_TYPE_BOOL,
    NEO_TYPE_BLOB,
    NEO_TYPE_COUNT,
} NeoType;

/* ── Tagged Value ────────────────────────────────────────────────── */

typedef struct {
    NeoType  type;
    bool     is_array;
    uint32_t array_len;
    union {
        uint8_t   as_u8;
        uint16_t  as_u16;
        uint32_t  as_u32;
        uint64_t  as_u64;
        int8_t    as_i8;
        int16_t   as_i16;
        int32_t   as_i32;
        int64_t   as_i64;
        float     as_f32;
        double    as_f64;
        char     *as_str;
        bool      as_bool;
        void     *as_blob;
        void     *as_array;   /* pointer to array of the base type */
    };
} NeoValue;

/* ── Result (error handling) ─────────────────────────────────────── */

typedef struct {
    NeoStatus status;
    char      error[NEO_MAX_ERROR];
} NeoResult;

/* ── Row / Record ────────────────────────────────────────────────── */

typedef struct {
    uint32_t   field_count;
    char     **field_names;
    NeoValue  *values;
} NeoRow;

typedef struct {
    uint32_t  row_count;
    uint32_t  field_count;
    char    **field_names;
    NeoRow   *rows;
} NeoResultSet;

/* ── Core API ────────────────────────────────────────────────────── */

const char *neo_type_name(NeoType type);
size_t      neo_type_size(NeoType type);
NeoType     neo_type_from_string(const char *name);

NeoResult neo_ok(void);
NeoResult neo_error(NeoStatus status, const char *fmt, ...);

NeoValue neo_value_u8(uint8_t v);
NeoValue neo_value_u16(uint16_t v);
NeoValue neo_value_u32(uint32_t v);
NeoValue neo_value_u64(uint64_t v);
NeoValue neo_value_i8(int8_t v);
NeoValue neo_value_i16(int16_t v);
NeoValue neo_value_i32(int32_t v);
NeoValue neo_value_i64(int64_t v);
NeoValue neo_value_f32(float v);
NeoValue neo_value_f64(double v);
NeoValue neo_value_str(const char *s);
NeoValue neo_value_bool(bool b);

void neo_value_free(NeoValue *v);
void neo_row_free(NeoRow *row);
void neo_resultset_free(NeoResultSet *rs);

char *neo_value_to_string(const NeoValue *v);

int neo_value_compare(const NeoValue *a, const NeoValue *b);
double neo_value_to_double(const NeoValue *v);

/* ── Utility ─────────────────────────────────────────────────────── */

char *neo_strdup(const char *s);
void *neo_malloc(size_t size);
void *neo_calloc(size_t count, size_t size);
void *neo_realloc(void *ptr, size_t size);

#endif /* NEO_H */
