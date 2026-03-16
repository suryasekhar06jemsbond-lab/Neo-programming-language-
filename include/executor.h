/*
 * NEO Database Engine
 * Query Executor
 *
 * Executes AST nodes against the storage engine.
 * Supports pipeline operations: SIFT, GET, TENSOR, NORMALIZE.
 * Uses arena allocators for pipeline memory management.
 */

#ifndef NEO_EXECUTOR_H
#define NEO_EXECUTOR_H

#include "neo.h"
#include "ast.h"
#include "schema.h"
#include "storage.h"
#include "arena.h"

/* ── Executor Context ────────────────────────────────────────────── */

typedef struct {
    NeoSchemaRegistry *schemas;
    NeoStorage        *storage;
    NeoArena          *arena;       /* per-query arena */
    FILE              *output;      /* output stream   */
    bool               verbose;
} NeoExecutor;

/* ── API ─────────────────────────────────────────────────────────── */

/* Initialize the executor */
void neo_executor_init(NeoExecutor *exec,
                       NeoSchemaRegistry *schemas,
                       NeoStorage *storage,
                       FILE *output);

/* Execute a single AST statement */
NeoResult neo_executor_run(NeoExecutor *exec, NeoASTNode *node);

/* Execute a pipeline (chain of stages) */
NeoResult neo_executor_run_pipeline(NeoExecutor *exec, NeoASTNode *node);

/* Execute GET query */
NeoResult neo_executor_get(NeoExecutor *exec, NeoASTNode *node,
                           NeoResultSet *rs);

/* Execute SIFT (filter) on a result set */
NeoResult neo_executor_sift(NeoExecutor *exec, NeoASTNode *condition,
                            NeoResultSet *input, NeoResultSet *output);

/* Execute TENSOR (compute statistics) */
NeoResult neo_executor_tensor(NeoExecutor *exec, NeoASTNode *node,
                              NeoResultSet *input, NeoResultSet *output);

/* Execute NORMALIZE */
NeoResult neo_executor_normalize(NeoExecutor *exec,
                                  NeoResultSet *input, NeoResultSet *output);

/* Print a result set */
void neo_resultset_print(const NeoResultSet *rs, FILE *out);

/* Destroy the executor */
void neo_executor_destroy(NeoExecutor *exec);

#endif /* NEO_EXECUTOR_H */
