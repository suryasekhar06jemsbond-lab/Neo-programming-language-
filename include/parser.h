/*
 * NEO Database Engine
 * Parser
 *
 * Parses a stream of tokens into an AST.
 * Supports all NEO constructs: STATIC schemas, pipelines,
 * DML operations, AUDIT, FUZZ, and USING ARENA.
 */

#ifndef NEO_PARSER_H
#define NEO_PARSER_H

#include "neo.h"
#include "lexer.h"
#include "ast.h"
#include "arena.h"

/* ── Parser State ────────────────────────────────────────────────── */

typedef struct {
    NeoLexer   lexer;
    NeoToken   current;
    NeoToken   previous;
    NeoArena  *arena;       /* memory for AST nodes */
    bool       had_error;
    bool       panic_mode;
    NeoResult  last_error;
} NeoParser;

/* ── API ─────────────────────────────────────────────────────────── */

/* Initialize the parser */
void neo_parser_init(NeoParser *parser, const char *source, const char *filename);

/* Parse a single statement (returns NULL on EOF or error) */
NeoASTNode *neo_parser_parse_statement(NeoParser *parser);

/* Parse an entire source file into a list of statements */
NeoASTNode **neo_parser_parse_all(NeoParser *parser, uint32_t *count);

/* Destroy the parser and free its resources */
void neo_parser_destroy(NeoParser *parser);

/* Check if parser has encountered errors */
bool neo_parser_had_error(const NeoParser *parser);

/* Get last error */
NeoResult neo_parser_last_error(const NeoParser *parser);

#endif /* NEO_PARSER_H */
