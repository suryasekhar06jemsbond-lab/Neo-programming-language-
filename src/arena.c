/*
 * NEO Database Engine
 * Arena Allocator Implementation
 *
 * Zig-style arena allocation for deterministic memory management.
 * All allocations from an arena are freed in O(1) via reset/destroy.
 */

#include "arena.h"
#include <stdlib.h>
#include <string.h>

#define ARENA_ALIGN 8
#define ALIGN_UP(x, a) (((x) + ((a) - 1)) & ~((a) - 1))

/* ── Internal: create a new block ────────────────────────────────── */

static NeoArenaBlock *arena_block_new(size_t capacity) {
    NeoArenaBlock *block = (NeoArenaBlock *)malloc(sizeof(NeoArenaBlock) + capacity);
    if (!block) return NULL;
    block->next = NULL;
    block->capacity = capacity;
    block->used = 0;
    return block;
}

/* ── Create ──────────────────────────────────────────────────────── */

NeoArena *neo_arena_create(size_t block_size) {
    if (block_size == 0) block_size = NEO_ARENA_DEFAULT;

    NeoArena *arena = (NeoArena *)calloc(1, sizeof(NeoArena));
    if (!arena) return NULL;

    arena->block_size = block_size;

    NeoArenaBlock *block = arena_block_new(block_size);
    if (!block) {
        free(arena);
        return NULL;
    }

    arena->head = block;
    arena->current = block;
    arena->total_alloc = block_size;
    arena->block_count = 1;

    return arena;
}

/* ── Alloc ───────────────────────────────────────────────────────── */

void *neo_arena_alloc(NeoArena *arena, size_t size) {
    if (!arena || size == 0) return NULL;

    size_t aligned = ALIGN_UP(size, ARENA_ALIGN);

    /* Try current block */
    if (arena->current->used + aligned <= arena->current->capacity) {
        void *ptr = arena->current->data + arena->current->used;
        arena->current->used += aligned;
        arena->total_used += aligned;
        return ptr;
    }

    /* Need a new block — make it at least big enough */
    size_t new_size = arena->block_size;
    if (aligned > new_size) new_size = aligned;

    NeoArenaBlock *block = arena_block_new(new_size);
    if (!block) return NULL;

    arena->current->next = block;
    arena->current = block;
    arena->total_alloc += new_size;
    arena->block_count++;

    void *ptr = block->data;
    block->used = aligned;
    arena->total_used += aligned;

    return ptr;
}

/* ── Calloc ──────────────────────────────────────────────────────── */

void *neo_arena_calloc(NeoArena *arena, size_t count, size_t size) {
    size_t total = count * size;
    void *ptr = neo_arena_alloc(arena, total);
    if (ptr) memset(ptr, 0, total);
    return ptr;
}

/* ── Strdup ──────────────────────────────────────────────────────── */

char *neo_arena_strdup(NeoArena *arena, const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *dup = (char *)neo_arena_alloc(arena, len);
    if (dup) memcpy(dup, s, len);
    return dup;
}

/* ── Reset ───────────────────────────────────────────────────────── */

void neo_arena_reset(NeoArena *arena) {
    if (!arena) return;

    /* Free all blocks except the first */
    NeoArenaBlock *block = arena->head->next;
    while (block) {
        NeoArenaBlock *next = block->next;
        free(block);
        block = next;
    }

    arena->head->next = NULL;
    arena->head->used = 0;
    arena->current = arena->head;
    arena->total_used = 0;
    arena->total_alloc = arena->head->capacity;
    arena->block_count = 1;
}

/* ── Destroy ─────────────────────────────────────────────────────── */

void neo_arena_destroy(NeoArena *arena) {
    if (!arena) return;

    NeoArenaBlock *block = arena->head;
    while (block) {
        NeoArenaBlock *next = block->next;
        free(block);
        block = next;
    }

    free(arena);
}

/* ── Stats ───────────────────────────────────────────────────────── */

size_t neo_arena_total_allocated(const NeoArena *arena) {
    return arena ? arena->total_alloc : 0;
}

size_t neo_arena_total_used(const NeoArena *arena) {
    return arena ? arena->total_used : 0;
}
