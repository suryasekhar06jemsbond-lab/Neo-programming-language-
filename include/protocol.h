/*
 * NEO Database Engine
 * Binary Protocol — Isolated Binary Streams
 *
 * Commands are sent as OpCodes (like a CPU) and data as raw blobs.
 * There is no string parser to trick — code and data are physically
 * separated in memory.
 *
 * LITERAL segments are flagged as Non-Executable.
 */

#ifndef NEO_PROTOCOL_H
#define NEO_PROTOCOL_H

#include "neo.h"

/* ── OpCodes ─────────────────────────────────────────────────────── */

typedef enum {
    NEO_OP_NOP          = 0x00,
    NEO_OP_SCHEMA_DEF   = 0x01,
    NEO_OP_INSERT       = 0x02,
    NEO_OP_GET          = 0x03,
    NEO_OP_SIFT         = 0x04,
    NEO_OP_DELETE       = 0x05,
    NEO_OP_UPDATE       = 0x06,
    NEO_OP_TENSOR       = 0x07,
    NEO_OP_NORMALIZE    = 0x08,
    NEO_OP_PIPELINE     = 0x09,
    NEO_OP_AUDIT        = 0x0A,
    NEO_OP_FUZZ         = 0x0B,
    NEO_OP_DROP         = 0x0C,
    NEO_OP_SHOW         = 0x0D,
    NEO_OP_DESCRIBE     = 0x0E,
    NEO_OP_RESULT       = 0x10,
    NEO_OP_ERROR        = 0x11,
    NEO_OP_OK           = 0x12,
    NEO_OP_LITERAL      = 0xF0,  /* non-executable data segment */
    NEO_OP_EOF          = 0xFF,
} NeoOpCode;

/* ── Segment Flags ───────────────────────────────────────────────── */

typedef enum {
    NEO_SEG_CODE     = 0x01,   /* executable command segment */
    NEO_SEG_DATA     = 0x02,   /* raw data segment           */
    NEO_SEG_LITERAL  = 0x04,   /* non-executable literal     */
} NeoSegmentFlag;

/* ── Binary Command ──────────────────────────────────────────────── */

typedef struct {
    NeoOpCode       opcode;
    NeoSegmentFlag  segment;
    uint32_t        payload_len;
    uint8_t        *payload;
} NeoCommand;

/* ── Binary Encoder/Decoder ──────────────────────────────────────── */

typedef struct {
    uint8_t *buffer;
    size_t   capacity;
    size_t   offset;
    size_t   length;
} NeoProtocolBuffer;

/* ── API ─────────────────────────────────────────────────────────── */

/* Buffer management */
NeoProtocolBuffer *neo_protocol_buffer_create(size_t capacity);
void               neo_protocol_buffer_destroy(NeoProtocolBuffer *buf);
void               neo_protocol_buffer_reset(NeoProtocolBuffer *buf);
NeoResult          neo_protocol_buffer_ensure(NeoProtocolBuffer *buf, size_t needed);

/* Encoding (write into buffer) */
NeoResult neo_protocol_encode_command(NeoProtocolBuffer *buf, const NeoCommand *cmd);
NeoResult neo_protocol_encode_value(NeoProtocolBuffer *buf, const NeoValue *value);
NeoResult neo_protocol_encode_string(NeoProtocolBuffer *buf, const char *str);
NeoResult neo_protocol_encode_u32(NeoProtocolBuffer *buf, uint32_t val);
NeoResult neo_protocol_encode_u64(NeoProtocolBuffer *buf, uint64_t val);
NeoResult neo_protocol_encode_f64(NeoProtocolBuffer *buf, double val);

/* Decoding (read from buffer) */
NeoResult neo_protocol_decode_command(NeoProtocolBuffer *buf, NeoCommand *cmd);
NeoResult neo_protocol_decode_value(NeoProtocolBuffer *buf, NeoValue *value);
NeoResult neo_protocol_decode_string(NeoProtocolBuffer *buf, char **str);
NeoResult neo_protocol_decode_u32(NeoProtocolBuffer *buf, uint32_t *val);
NeoResult neo_protocol_decode_u64(NeoProtocolBuffer *buf, uint64_t *val);
NeoResult neo_protocol_decode_f64(NeoProtocolBuffer *buf, double *val);

/* Check if a command is in a LITERAL (non-executable) segment */
bool neo_protocol_is_literal(const NeoCommand *cmd);

/* Validate command integrity */
NeoResult neo_protocol_validate(const NeoCommand *cmd);

#endif /* NEO_PROTOCOL_H */
