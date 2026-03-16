/*
 * NEO Database Engine
 * Main Entry Point — REPL and .neo file execution
 *
 * Usage:
 *   neo                  — Start interactive REPL
 *   neo file.neo         — Execute a .neo file
 *   neo --help           — Show help
 */

#define _DEFAULT_SOURCE
#include "neo.h"
#include "arena.h"
#include "lexer.h"
#include "ast.h"
#include "parser.h"
#include "schema.h"
#include "storage.h"
#include "protocol.h"
#include "executor.h"
#include "security.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <signal.h>

/* ── Global State ────────────────────────────────────────────────── */

static NeoSchemaRegistry g_schemas;
static NeoStorage        g_storage;
static NeoExecutor       g_executor;
static volatile int      g_running = 1;

/* ── Signal Handler ──────────────────────────────────────────────── */

static void signal_handler(int sig) {
    (void)sig;
    g_running = 0;
    printf("\n");
}

/* ── Execute Source Code ─────────────────────────────────────────── */

static int execute_source(const char *source, const char *filename) {
    NeoParser parser;
    neo_parser_init(&parser, source, filename);

    uint32_t count = 0;
    NeoASTNode **stmts = neo_parser_parse_all(&parser, &count);

    if (neo_parser_had_error(&parser)) {
        fprintf(stderr, "[NEO] Parse errors occurred in %s\n", filename);
    }

    int errors = 0;
    for (uint32_t i = 0; i < count; i++) {
        NeoResult r = neo_executor_run(&g_executor, stmts[i]);
        if (r.status != NEO_OK) {
            fprintf(stderr, "[NEO] Error: %s\n", r.error);
            errors++;
        }
        neo_ast_free(stmts[i]);
    }

    free(stmts);
    neo_parser_destroy(&parser);

    return errors;
}

/* ── Load and Execute .neo File ──────────────────────────────────── */

static int execute_file(const char *path) {
    /* Check for .neo extension */
    size_t len = strlen(path);
    if (len < 4 || strcmp(path + len - 4, ".neo") != 0) {
        fprintf(stderr, "[NEO] Warning: file '%s' does not have .neo extension\n", path);
    }

    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "[NEO] Error: cannot open '%s'\n", path);
        return 1;
    }

    /* Read entire file */
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);

    char *source = (char *)malloc(fsize + 1);
    if (!source) {
        fprintf(stderr, "[NEO] Error: out of memory\n");
        fclose(f);
        return 1;
    }

    size_t read_bytes = fread(source, 1, (size_t)fsize, f);
    source[read_bytes] = '\0';
    fclose(f);

    int result = execute_source(source, path);
    free(source);
    return result;
}

/* ── REPL ────────────────────────────────────────────────────────── */

static void print_banner(void) {
    printf("\n");
    printf("  ╔═══════════════════════════════════════════════╗\n");
    printf("  ║                                               ║\n");
    printf("  ║     ███╗   ██╗███████╗ ██████╗                ║\n");
    printf("  ║     ████╗  ██║██╔════╝██╔═══██╗               ║\n");
    printf("  ║     ██╔██╗ ██║█████╗  ██║   ██║               ║\n");
    printf("  ║     ██║╚██╗██║██╔══╝  ██║   ██║               ║\n");
    printf("  ║     ██║ ╚████║███████╗╚██████╔╝               ║\n");
    printf("  ║     ╚═╝  ╚═══╝╚══════╝ ╚═════╝                ║\n");
    printf("  ║                                               ║\n");
    printf("  ║     Hardware-Native Database Engine            ║\n");
    printf("  ║     Zero-Copy | Comptime | Secure             ║\n");
    printf("  ║                                               ║\n");
    printf("  ╚═══════════════════════════════════════════════╝\n");
    printf("\n");
    printf("  Type 'HELP' for commands, 'EXIT' to quit.\n\n");
}

static void print_help(void) {
    printf("\n  NEO Commands:\n");
    printf("  ─────────────────────────────────────────────\n");
    printf("  STATIC Node <Name> { <fields> };   Define a schema\n");
    printf("  INSERT INTO <Node> VALUES (...);    Insert a row\n");
    printf("  GET * FROM <Node>;                  Get all rows\n");
    printf("  GET <f1>,<f2> FROM <Node>;          Get specific fields\n");
    printf("  <Node> -> SIFT <cond> -> GET <f>;   Pipeline query\n");
    printf("  DELETE FROM <Node> WHERE <cond>;    Delete rows\n");
    printf("  UPDATE <Node> SET f=v WHERE ...;    Update rows\n");
    printf("  DROP Node <Name>;                   Drop a node\n");
    printf("  SHOW NODES;                         List all nodes\n");
    printf("  DESCRIBE <Name>;                    Show node details\n");
    printf("  USING ARENA(size) <query>;          Use arena allocator\n");
    printf("  AUDIT <query>;                      Memory heat-map\n");
    printf("  FUZZ <query> TARGET f STRENGTH n;   Fuzz testing\n");
    printf("  LOAD <file.neo>;                    Load .neo file\n");
    printf("  HELP                                Show this help\n");
    printf("  EXIT / QUIT                         Exit the REPL\n");
    printf("  ─────────────────────────────────────────────\n\n");
}

static void repl(void) {
    print_banner();

    char line[4096];
    char buffer[65536];
    size_t buf_len = 0;
    bool multiline = false;

    while (g_running) {
        if (multiline) {
            printf("  ... ");
        } else {
            printf("  neo> ");
        }
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) {
            break;
        }

        /* Trim trailing newline */
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }

        /* Skip empty lines */
        if (len == 0 && !multiline) continue;

        /* Handle special commands */
        if (!multiline) {
            /* Case-insensitive comparison */
            if (strcasecmp(line, "EXIT") == 0 || strcasecmp(line, "QUIT") == 0) {
                printf("  Goodbye!\n\n");
                break;
            }
            if (strcasecmp(line, "HELP") == 0) {
                print_help();
                continue;
            }
            if (strncasecmp(line, "LOAD ", 5) == 0) {
                const char *path = line + 5;
                while (*path == ' ') path++;
                /* Remove trailing semicolon if present */
                char path_buf[1024];
                strncpy(path_buf, path, sizeof(path_buf) - 1);
                path_buf[sizeof(path_buf) - 1] = '\0';
                size_t plen = strlen(path_buf);
                if (plen > 0 && path_buf[plen - 1] == ';') {
                    path_buf[plen - 1] = '\0';
                }
                execute_file(path_buf);
                continue;
            }
        }

        /* Accumulate into buffer */
        if (buf_len + len + 2 < sizeof(buffer)) {
            memcpy(buffer + buf_len, line, len);
            buf_len += len;
            buffer[buf_len++] = ' ';
            buffer[buf_len] = '\0';
        }

        /* Check if statement is complete (ends with ; or }) */
        char last_meaningful = '\0';
        for (size_t i = buf_len; i > 0; i--) {
            if (buffer[i - 1] != ' ' && buffer[i - 1] != '\t') {
                last_meaningful = buffer[i - 1];
                break;
            }
        }

        if (last_meaningful == ';' || last_meaningful == '}') {
            /* Execute the accumulated buffer */
            execute_source(buffer, "<repl>");
            buf_len = 0;
            buffer[0] = '\0';
            multiline = false;
        } else {
            /* Need more input */
            multiline = true;
        }
    }
}

/* ── Usage ───────────────────────────────────────────────────────── */

static void print_usage(const char *prog) {
    printf("Usage: %s [options] [file.neo ...]\n\n", prog);
    printf("Options:\n");
    printf("  --help, -h       Show this help message\n");
    printf("  --version, -v    Show version information\n");
    printf("  --data <dir>     Set data directory (default: ./neo_data)\n");
    printf("  --verbose        Enable verbose output\n");
    printf("\n");
    printf("If no files are specified, starts the interactive REPL.\n");
    printf("Files must have the .neo extension.\n");
    printf("\n");
    printf("Examples:\n");
    printf("  %s                         Start REPL\n", prog);
    printf("  %s query.neo               Execute query.neo\n", prog);
    printf("  %s schema.neo query.neo    Execute multiple files\n", prog);
    printf("  %s --data /tmp/db          Use custom data directory\n", prog);
}

/* ── Main ────────────────────────────────────────────────────────── */

int main(int argc, char *argv[]) {
    const char *data_dir = "./neo_data";
    bool verbose = false;
    int file_start = -1;

    /* Parse arguments */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            printf("NEO Database Engine v0.1.0\n");
            printf("Hardware-Native | Zero-Copy | Comptime\n");
            return 0;
        }
        if (strcmp(argv[i], "--data") == 0) {
            if (i + 1 < argc) {
                data_dir = argv[++i];
            } else {
                fprintf(stderr, "Error: --data requires a directory argument\n");
                return 1;
            }
            continue;
        }
        if (strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
            continue;
        }
        if (argv[i][0] == '-') {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 1;
        }
        if (file_start < 0) file_start = i;
    }

    /* Initialize signal handler */
    signal(SIGINT, signal_handler);

    /* Initialize subsystems */
    neo_schema_registry_init(&g_schemas);

    NeoResult r = neo_storage_init(&g_storage, data_dir);
    if (r.status != NEO_OK) {
        fprintf(stderr, "[NEO] Storage init failed: %s\n", r.error);
        return 1;
    }

    neo_executor_init(&g_executor, &g_schemas, &g_storage, stdout);
    g_executor.verbose = verbose;

    /* Load any existing tables from disk */
    neo_storage_load_all(&g_storage, &g_schemas);

    /* Execute files or start REPL */
    int exit_code = 0;
    if (file_start >= 0) {
        for (int i = file_start; i < argc; i++) {
            if (argv[i][0] == '-') continue;
            int errors = execute_file(argv[i]);
            if (errors > 0) exit_code = 1;
        }
    } else {
        repl();
    }

    /* Cleanup */
    neo_storage_sync(&g_storage);
    neo_storage_shutdown(&g_storage);
    neo_executor_destroy(&g_executor);

    return exit_code;
}
