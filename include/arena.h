/*
 * NEO Database Engine
 * Arena Allocator — Zig-style memory management
 *
 * Provides deterministic memory allocation with O(1) reset.
 * Prevents memory leaks during massive joins and pipeline operations.
 *
 * Usage: USING ARENA(1024) GET Name FROM Users;
 */

#ifndef NEO_ARENA_H
#define NEO_ARENA_H

#include "neo.h"

/* ── Arena Block (linked list of memory chunks) ──────────────────── */

typedef struct NeoArenaBlock {
    struct NeoArenaBlock *next;
    size_t                capacity;
    size_t                used;
    uint8_t               data[];   /* flexible array member */
} NeoArenaBlock;

/* ── Arena Allocator ─────────────────────────────────────────────── */

typedef struct {
    NeoArenaBlock *head;         /* first block                    */
    NeoArenaBlock *current;      /* current block for allocation   */
    size_t         block_size;   /* default block size             */
    size_t         total_alloc;  /* total bytes allocated          */
    size_t         total_used;   /* total bytes used               */
    size_t         block_count;  /* number of blocks               */
} NeoArena;

/* ── API ─────────────────────────────────────────────────────────── */

/* Create an arena with a given default block size (bytes) */
NeoArena *neo_arena_create(size_t block_size);

/* Allocate `size` bytes from the arena (aligned to 8 bytes) */
void *neo_arena_alloc(NeoArena *arena, size_t size);

/* Allocate and zero-initialize */
void *neo_arena_calloc(NeoArena *arena, size_t count, size_t size);

/* Duplicate a string into the arena */
char *neo_arena_strdup(NeoArena *arena, const char *s);

/* Reset the arena — all allocations are invalidated, memory reused */
void neo_arena_reset(NeoArena *arena);

/* Destroy the arena — frees all memory */
void neo_arena_destroy(NeoArena *arena);

/* Get usage statistics */
size_t neo_arena_total_allocated(const NeoArena *arena);
size_t neo_arena_total_used(const NeoArena *arena);

#endif /* NEO_ARENA_H */
