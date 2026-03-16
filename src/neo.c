/*
 * NEO Database Engine
 * Core Implementation
 */

#include "neo.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <math.h>

/* ── Type Names ──────────────────────────────────────────────────── */

static const char *type_names[] = {
    [NEO_TYPE_U8]   = "u8",
    [NEO_TYPE_U16]  = "u16",
    [NEO_TYPE_U32]  = "u32",
    [NEO_TYPE_U64]  = "u64",
    [NEO_TYPE_I8]   = "i8",
    [NEO_TYPE_I16]  = "i16",
    [NEO_TYPE_I32]  = "i32",
    [NEO_TYPE_I64]  = "i64",
    [NEO_TYPE_F32]  = "f32",
    [NEO_TYPE_F64]  = "f64",
    [NEO_TYPE_STR]  = "str",
    [NEO_TYPE_BOOL] = "bool",
    [NEO_TYPE_BLOB] = "blob",
};

static const size_t type_sizes[] = {
    [NEO_TYPE_U8]   = sizeof(uint8_t),
    [NEO_TYPE_U16]  = sizeof(uint16_t),
    [NEO_TYPE_U32]  = sizeof(uint32_t),
    [NEO_TYPE_U64]  = sizeof(uint64_t),
    [NEO_TYPE_I8]   = sizeof(int8_t),
    [NEO_TYPE_I16]  = sizeof(int16_t),
    [NEO_TYPE_I32]  = sizeof(int32_t),
    [NEO_TYPE_I64]  = sizeof(int64_t),
    [NEO_TYPE_F32]  = sizeof(float),
    [NEO_TYPE_F64]  = sizeof(double),
    [NEO_TYPE_STR]  = sizeof(char *),
    [NEO_TYPE_BOOL] = sizeof(bool),
    [NEO_TYPE_BLOB] = sizeof(void *),
};

const char *neo_type_name(NeoType type) {
    if (type >= NEO_TYPE_COUNT) return "unknown";
    return type_names[type];
}

size_t neo_type_size(NeoType type) {
    if (type >= NEO_TYPE_COUNT) return 0;
    return type_sizes[type];
}

NeoType neo_type_from_string(const char *name) {
    for (int i = 0; i < NEO_TYPE_COUNT; i++) {
        if (strcmp(name, type_names[i]) == 0) return (NeoType)i;
    }
    return NEO_TYPE_COUNT;
}

/* ── Result ──────────────────────────────────────────────────────── */

NeoResult neo_ok(void) {
    NeoResult r;
    r.status = NEO_OK;
    r.error[0] = '\0';
    return r;
}

NeoResult neo_error(NeoStatus status, const char *fmt, ...) {
    NeoResult r;
    r.status = status;
    va_list args;
    va_start(args, fmt);
    vsnprintf(r.error, NEO_MAX_ERROR, fmt, args);
    va_end(args);
    return r;
}

/* ── Value Constructors ──────────────────────────────────────────── */

NeoValue neo_value_u8(uint8_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_U8;
    val.as_u8 = v;
    return val;
}

NeoValue neo_value_u16(uint16_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_U16;
    val.as_u16 = v;
    return val;
}

NeoValue neo_value_u32(uint32_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_U32;
    val.as_u32 = v;
    return val;
}

NeoValue neo_value_u64(uint64_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_U64;
    val.as_u64 = v;
    return val;
}

NeoValue neo_value_i8(int8_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_I8;
    val.as_i8 = v;
    return val;
}

NeoValue neo_value_i16(int16_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_I16;
    val.as_i16 = v;
    return val;
}

NeoValue neo_value_i32(int32_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_I32;
    val.as_i32 = v;
    return val;
}

NeoValue neo_value_i64(int64_t v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_I64;
    val.as_i64 = v;
    return val;
}

NeoValue neo_value_f32(float v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_F32;
    val.as_f32 = v;
    return val;
}

NeoValue neo_value_f64(double v) {
    NeoValue val = {0};
    val.type = NEO_TYPE_F64;
    val.as_f64 = v;
    return val;
}

NeoValue neo_value_str(const char *s) {
    NeoValue val = {0};
    val.type = NEO_TYPE_STR;
    val.as_str = s ? neo_strdup(s) : NULL;
    return val;
}

NeoValue neo_value_bool(bool b) {
    NeoValue val = {0};
    val.type = NEO_TYPE_BOOL;
    val.as_bool = b;
    return val;
}

/* ── Value Operations ────────────────────────────────────────────── */

void neo_value_free(NeoValue *v) {
    if (!v) return;
    if (v->type == NEO_TYPE_STR && v->as_str) {
        free(v->as_str);
        v->as_str = NULL;
    }
    if (v->is_array && v->as_array) {
        free(v->as_array);
        v->as_array = NULL;
    }
}

void neo_row_free(NeoRow *row) {
    if (!row) return;
    for (uint32_t i = 0; i < row->field_count; i++) {
        neo_value_free(&row->values[i]);
        free(row->field_names[i]);
    }
    free(row->values);
    free(row->field_names);
    row->values = NULL;
    row->field_names = NULL;
    row->field_count = 0;
}

void neo_resultset_free(NeoResultSet *rs) {
    if (!rs) return;
    for (uint32_t i = 0; i < rs->row_count; i++) {
        neo_row_free(&rs->rows[i]);
    }
    free(rs->rows);
    if (rs->field_names) {
        for (uint32_t i = 0; i < rs->field_count; i++) {
            free(rs->field_names[i]);
        }
        free(rs->field_names);
    }
    rs->rows = NULL;
    rs->field_names = NULL;
    rs->row_count = 0;
    rs->field_count = 0;
}

char *neo_value_to_string(const NeoValue *v) {
    char buf[256];
    if (!v) return neo_strdup("NULL");
    switch (v->type) {
        case NEO_TYPE_U8:   snprintf(buf, sizeof(buf), "%u", v->as_u8); break;
        case NEO_TYPE_U16:  snprintf(buf, sizeof(buf), "%u", v->as_u16); break;
        case NEO_TYPE_U32:  snprintf(buf, sizeof(buf), "%u", v->as_u32); break;
        case NEO_TYPE_U64:  snprintf(buf, sizeof(buf), "%lu", (unsigned long)v->as_u64); break;
        case NEO_TYPE_I8:   snprintf(buf, sizeof(buf), "%d", v->as_i8); break;
        case NEO_TYPE_I16:  snprintf(buf, sizeof(buf), "%d", v->as_i16); break;
        case NEO_TYPE_I32:  snprintf(buf, sizeof(buf), "%d", v->as_i32); break;
        case NEO_TYPE_I64:  snprintf(buf, sizeof(buf), "%ld", (long)v->as_i64); break;
        case NEO_TYPE_F32:  snprintf(buf, sizeof(buf), "%.6g", v->as_f32); break;
        case NEO_TYPE_F64:  snprintf(buf, sizeof(buf), "%.6g", v->as_f64); break;
        case NEO_TYPE_STR:  return neo_strdup(v->as_str ? v->as_str : "NULL");
        case NEO_TYPE_BOOL: return neo_strdup(v->as_bool ? "true" : "false");
        default:            return neo_strdup("?");
    }
    return neo_strdup(buf);
}

double neo_value_to_double(const NeoValue *v) {
    if (!v) return 0.0;
    switch (v->type) {
        case NEO_TYPE_U8:   return (double)v->as_u8;
        case NEO_TYPE_U16:  return (double)v->as_u16;
        case NEO_TYPE_U32:  return (double)v->as_u32;
        case NEO_TYPE_U64:  return (double)v->as_u64;
        case NEO_TYPE_I8:   return (double)v->as_i8;
        case NEO_TYPE_I16:  return (double)v->as_i16;
        case NEO_TYPE_I32:  return (double)v->as_i32;
        case NEO_TYPE_I64:  return (double)v->as_i64;
        case NEO_TYPE_F32:  return (double)v->as_f32;
        case NEO_TYPE_F64:  return v->as_f64;
        case NEO_TYPE_BOOL: return v->as_bool ? 1.0 : 0.0;
        default:            return 0.0;
    }
}

int neo_value_compare(const NeoValue *a, const NeoValue *b) {
    if (!a || !b) return 0;
    if (a->type == NEO_TYPE_STR && b->type == NEO_TYPE_STR) {
        if (!a->as_str && !b->as_str) return 0;
        if (!a->as_str) return -1;
        if (!b->as_str) return 1;
        return strcmp(a->as_str, b->as_str);
    }
    double da = neo_value_to_double(a);
    double db = neo_value_to_double(b);
    if (da < db) return -1;
    if (da > db) return 1;
    return 0;
}

/* ── Utility ─────────────────────────────────────────────────────── */

char *neo_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *dup = (char *)malloc(len + 1);
    if (!dup) return NULL;
    memcpy(dup, s, len + 1);
    return dup;
}

void *neo_malloc(size_t size) {
    void *p = malloc(size);
    if (!p && size > 0) {
        fprintf(stderr, "NEO: out of memory (requested %zu bytes)\n", size);
        abort();
    }
    return p;
}

void *neo_calloc(size_t count, size_t size) {
    void *p = calloc(count, size);
    if (!p && count > 0 && size > 0) {
        fprintf(stderr, "NEO: out of memory (requested %zu * %zu bytes)\n", count, size);
        abort();
    }
    return p;
}

void *neo_realloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size);
    if (!p && size > 0) {
        fprintf(stderr, "NEO: out of memory (realloc %zu bytes)\n", size);
        abort();
    }
    return p;
}
