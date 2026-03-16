/*
 * NEO Database Engine
 * Zero-Copy Storage Engine
 *
 * Maps query logic directly onto disk's memory blocks using mmap.
 * Column-oriented storage for maximum cache efficiency.
 * No buffer copies — data flows from disk to CPU registers.
 */

#ifndef NEO_STORAGE_H
#define NEO_STORAGE_H

#include "neo.h"
#include "schema.h"

/* ── Column File ─────────────────────────────────────────────────── */

typedef struct {
    int      fd;           /* file descriptor                      */
    void    *map;          /* mmap'd region                        */
    size_t   map_size;     /* current mapped size                  */
    size_t   capacity;     /* allocated capacity                   */
    size_t   elem_size;    /* size of one element                  */
    uint64_t row_count;    /* number of rows in this column        */
    char     path[512];    /* file path                            */
} NeoColumnFile;

/* ── Table ───────────────────────────────────────────────────────── */

typedef struct {
    char           name[NEO_MAX_IDENTIFIER];
    NeoSchema     *schema;           /* pointer into schema registry */
    NeoColumnFile *columns;          /* one file per field           */
    uint32_t       column_count;
    uint64_t       row_count;
    char           dir_path[512];    /* directory for this table     */
} NeoTable;

/* ── Storage Engine ──────────────────────────────────────────────── */

typedef struct {
    char      base_path[512];        /* root data directory         */
    NeoTable  tables[NEO_MAX_TABLES];
    uint32_t  table_count;
} NeoStorage;

/* ── API ─────────────────────────────────────────────────────────── */

/* Initialize the storage engine at a given data directory */
NeoResult neo_storage_init(NeoStorage *storage, const char *base_path);

/* Create a table with a given schema */
NeoResult neo_storage_create_table(NeoStorage *storage, NeoSchema *schema);

/* Open an existing table (loads column files and mmap's them) */
NeoResult neo_storage_open_table(NeoStorage *storage, const char *name,
                                  NeoSchema *schema);

/* Drop a table (unmaps, closes, removes files) */
NeoResult neo_storage_drop_table(NeoStorage *storage, const char *name);

/* Find a table by name */
NeoTable *neo_storage_find_table(NeoStorage *storage, const char *name);

/* Insert a row of values into a table */
NeoResult neo_storage_insert(NeoTable *table, const NeoValue *values,
                              uint32_t count);

/* Read a single row by index (zero-copy: returns pointers into mmap) */
NeoResult neo_storage_read_row(const NeoTable *table, uint64_t row_idx,
                                NeoValue *out_values);

/* Read a specific field value for a row */
NeoResult neo_storage_read_field(const NeoTable *table, uint64_t row_idx,
                                  uint32_t field_idx, NeoValue *out);

/* Delete rows matching a condition (marks as deleted) */
NeoResult neo_storage_delete(NeoTable *table, const uint64_t *row_indices,
                              uint32_t count);

/* Get table row count */
uint64_t neo_storage_row_count(const NeoTable *table);

/* Sync all dirty pages to disk */
NeoResult neo_storage_sync(NeoStorage *storage);

/* Shutdown the storage engine (unmap all, close fds) */
void neo_storage_shutdown(NeoStorage *storage);

/* Load all tables from the data directory */
NeoResult neo_storage_load_all(NeoStorage *storage, NeoSchemaRegistry *reg);

#endif /* NEO_STORAGE_H */
