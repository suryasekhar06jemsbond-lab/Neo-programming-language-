/*
 * NEO Database Engine
 * Security Module — Isolated Binary Streams
 *
 * Implements the "Vault" rule: user input is stored in LITERAL
 * segments flagged as Non-Executable. Code and data are physically
 * separated in memory.
 *
 * AUDIT — returns a heat-map of memory access patterns.
 * FUZZ  — generates edge-case inputs to find crashes.
 */

#ifndef NEO_SECURITY_H
#define NEO_SECURITY_H

#include "neo.h"
#include "executor.h"

/* ── Literal Segment (Non-Executable) ────────────────────────────── */

typedef struct {
    void  *data;
    size_t size;
    size_t capacity;
    bool   is_executable;   /* always false for LITERAL segments */
} NeoLiteralSegment;

/* ── Memory Access Record (for AUDIT) ────────────────────────────── */

typedef struct {
    uint64_t address;
    size_t   size;
    bool     is_read;
    bool     is_write;
    uint32_t access_count;
} NeoMemoryAccess;

/* ── Audit Heat Map ──────────────────────────────────────────────── */

typedef struct {
    NeoMemoryAccess *accesses;
    uint32_t         count;
    uint32_t         capacity;
    uint64_t         total_reads;
    uint64_t         total_writes;
    double           elapsed_us;
} NeoAuditHeatMap;

/* ── Fuzz Result ─────────────────────────────────────────────────── */

typedef struct {
    uint32_t total_tests;
    uint32_t passed;
    uint32_t failed;
    uint32_t crashes;
    char   **failure_messages;
    uint32_t failure_count;
} NeoFuzzResult;

/* ── Literal Segment API ─────────────────────────────────────────── */

NeoLiteralSegment *neo_literal_create(size_t capacity);
NeoResult          neo_literal_store(NeoLiteralSegment *seg, const void *data,
                                      size_t size);
const void        *neo_literal_read(const NeoLiteralSegment *seg, size_t offset,
                                     size_t size);
void               neo_literal_destroy(NeoLiteralSegment *seg);
bool               neo_literal_is_safe(const NeoLiteralSegment *seg);

/* ── AUDIT API ───────────────────────────────────────────────────── */

NeoAuditHeatMap *neo_audit_create(void);
NeoResult        neo_audit_execute(NeoExecutor *exec, NeoASTNode *query,
                                    NeoAuditHeatMap *heatmap);
void             neo_audit_print(const NeoAuditHeatMap *heatmap, FILE *out);
void             neo_audit_destroy(NeoAuditHeatMap *heatmap);

/* ── FUZZ API ────────────────────────────────────────────────────── */

NeoFuzzResult *neo_fuzz_create(void);
NeoResult      neo_fuzz_execute(NeoExecutor *exec, NeoASTNode *query,
                                 const char *target, uint32_t strength,
                                 NeoFuzzResult *result);
void           neo_fuzz_print(const NeoFuzzResult *result, FILE *out);
void           neo_fuzz_destroy(NeoFuzzResult *result);

/* ── Input Sanitization ──────────────────────────────────────────── */

bool      neo_security_check_input(const char *input);
NeoResult neo_security_sanitize(const char *input, NeoLiteralSegment *seg);

#endif /* NEO_SECURITY_H */
