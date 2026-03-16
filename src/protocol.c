/*
 * NEO Database Engine
 * Binary Protocol Implementation
 *
 * Isolated Binary Streams — code and data are physically separated.
 * Commands are OpCodes, data is raw blobs. No string parser to trick.
 * LITERAL segments are flagged as Non-Executable (the "Vault" rule).
 */

#include "protocol.h"
#include <stdlib.h>
#include <string.h>

/* ── Buffer Management ───────────────────────────────────────────── */

NeoProtocolBuffer *neo_protocol_buffer_create(size_t capacity) {
    NeoProtocolBuffer *buf = (NeoProtocolBuffer *)neo_calloc(1, sizeof(NeoProtocolBuffer));
    buf->capacity = capacity > 0 ? capacity : 4096;
    buf->buffer = (uint8_t *)neo_malloc(buf->capacity);
    buf->offset = 0;
    buf->length = 0;
    return buf;
}

void neo_protocol_buffer_destroy(NeoProtocolBuffer *buf) {
    if (!buf) return;
    free(buf->buffer);
    free(buf);
}

void neo_protocol_buffer_reset(NeoProtocolBuffer *buf) {
    if (!buf) return;
    buf->offset = 0;
    buf->length = 0;
}

NeoResult neo_protocol_buffer_ensure(NeoProtocolBuffer *buf, size_t needed) {
    size_t required = buf->length + needed;
    if (required <= buf->capacity) return neo_ok();

    size_t new_cap = buf->capacity * 2;
    while (new_cap < required) new_cap *= 2;

    uint8_t *new_buf = (uint8_t *)neo_realloc(buf->buffer, new_cap);
    buf->buffer = new_buf;
    buf->capacity = new_cap;
    return neo_ok();
}

/* ── Write helpers ───────────────────────────────────────────────── */

static void buf_write(NeoProtocolBuffer *buf, const void *data, size_t len) {
    memcpy(buf->buffer + buf->length, data, len);
    buf->length += len;
}

static NeoResult buf_read(NeoProtocolBuffer *buf, void *out, size_t len) {
    if (buf->offset + len > buf->length) {
        return neo_error(NEO_ERR_PROTOCOL, "buffer underflow: need %zu, have %zu",
                         len, buf->length - buf->offset);
    }
    memcpy(out, buf->buffer + buf->offset, len);
    buf->offset += len;
    return neo_ok();
}

/* ── Encode ──────────────────────────────────────────────────────── */

NeoResult neo_protocol_encode_command(NeoProtocolBuffer *buf, const NeoCommand *cmd) {
    /* Command wire format:
     * [opcode:1][segment:1][payload_len:4][payload:N]
     */
    NeoResult r = neo_protocol_buffer_ensure(buf, 6 + cmd->payload_len);
    if (r.status != NEO_OK) return r;

    uint8_t op = (uint8_t)cmd->opcode;
    uint8_t seg = (uint8_t)cmd->segment;
    buf_write(buf, &op, 1);
    buf_write(buf, &seg, 1);
    buf_write(buf, &cmd->payload_len, 4);
    if (cmd->payload_len > 0 && cmd->payload) {
        buf_write(buf, cmd->payload, cmd->payload_len);
    }

    return neo_ok();
}

NeoResult neo_protocol_encode_value(NeoProtocolBuffer *buf, const NeoValue *value) {
    /* Value wire format:
     * [type:1][data:varies]
     */
    uint8_t type = (uint8_t)value->type;
    NeoResult r = neo_protocol_buffer_ensure(buf, 1 + 8);
    if (r.status != NEO_OK) return r;

    buf_write(buf, &type, 1);

    switch (value->type) {
        case NEO_TYPE_U8:   buf_write(buf, &value->as_u8, 1); break;
        case NEO_TYPE_U16:  buf_write(buf, &value->as_u16, 2); break;
        case NEO_TYPE_U32:  buf_write(buf, &value->as_u32, 4); break;
        case NEO_TYPE_U64:  buf_write(buf, &value->as_u64, 8); break;
        case NEO_TYPE_I8:   buf_write(buf, &value->as_i8, 1); break;
        case NEO_TYPE_I16:  buf_write(buf, &value->as_i16, 2); break;
        case NEO_TYPE_I32:  buf_write(buf, &value->as_i32, 4); break;
        case NEO_TYPE_I64:  buf_write(buf, &value->as_i64, 8); break;
        case NEO_TYPE_F32:  buf_write(buf, &value->as_f32, 4); break;
        case NEO_TYPE_F64:  buf_write(buf, &value->as_f64, 8); break;
        case NEO_TYPE_BOOL: {
            uint8_t b = value->as_bool ? 1 : 0;
            buf_write(buf, &b, 1);
            break;
        }
        case NEO_TYPE_STR:
            return neo_protocol_encode_string(buf, value->as_str);
        default:
            return neo_error(NEO_ERR_PROTOCOL, "unsupported type for encoding");
    }

    return neo_ok();
}

NeoResult neo_protocol_encode_string(NeoProtocolBuffer *buf, const char *str) {
    uint32_t len = str ? (uint32_t)strlen(str) : 0;
    NeoResult r = neo_protocol_buffer_ensure(buf, 4 + len);
    if (r.status != NEO_OK) return r;

    buf_write(buf, &len, 4);
    if (len > 0) buf_write(buf, str, len);
    return neo_ok();
}

NeoResult neo_protocol_encode_u32(NeoProtocolBuffer *buf, uint32_t val) {
    NeoResult r = neo_protocol_buffer_ensure(buf, 4);
    if (r.status != NEO_OK) return r;
    buf_write(buf, &val, 4);
    return neo_ok();
}

NeoResult neo_protocol_encode_u64(NeoProtocolBuffer *buf, uint64_t val) {
    NeoResult r = neo_protocol_buffer_ensure(buf, 8);
    if (r.status != NEO_OK) return r;
    buf_write(buf, &val, 8);
    return neo_ok();
}

NeoResult neo_protocol_encode_f64(NeoProtocolBuffer *buf, double val) {
    NeoResult r = neo_protocol_buffer_ensure(buf, 8);
    if (r.status != NEO_OK) return r;
    buf_write(buf, &val, 8);
    return neo_ok();
}

/* ── Decode ──────────────────────────────────────────────────────── */

NeoResult neo_protocol_decode_command(NeoProtocolBuffer *buf, NeoCommand *cmd) {
    uint8_t op, seg;
    NeoResult r;

    r = buf_read(buf, &op, 1);
    if (r.status != NEO_OK) return r;

    r = buf_read(buf, &seg, 1);
    if (r.status != NEO_OK) return r;

    r = buf_read(buf, &cmd->payload_len, 4);
    if (r.status != NEO_OK) return r;

    cmd->opcode = (NeoOpCode)op;
    cmd->segment = (NeoSegmentFlag)seg;

    if (cmd->payload_len > 0) {
        cmd->payload = (uint8_t *)neo_malloc(cmd->payload_len);
        r = buf_read(buf, cmd->payload, cmd->payload_len);
        if (r.status != NEO_OK) {
            free(cmd->payload);
            cmd->payload = NULL;
            return r;
        }
    } else {
        cmd->payload = NULL;
    }

    return neo_ok();
}

NeoResult neo_protocol_decode_value(NeoProtocolBuffer *buf, NeoValue *value) {
    uint8_t type;
    NeoResult r = buf_read(buf, &type, 1);
    if (r.status != NEO_OK) return r;

    memset(value, 0, sizeof(NeoValue));
    value->type = (NeoType)type;

    switch (value->type) {
        case NEO_TYPE_U8:   return buf_read(buf, &value->as_u8, 1);
        case NEO_TYPE_U16:  return buf_read(buf, &value->as_u16, 2);
        case NEO_TYPE_U32:  return buf_read(buf, &value->as_u32, 4);
        case NEO_TYPE_U64:  return buf_read(buf, &value->as_u64, 8);
        case NEO_TYPE_I8:   return buf_read(buf, &value->as_i8, 1);
        case NEO_TYPE_I16:  return buf_read(buf, &value->as_i16, 2);
        case NEO_TYPE_I32:  return buf_read(buf, &value->as_i32, 4);
        case NEO_TYPE_I64:  return buf_read(buf, &value->as_i64, 8);
        case NEO_TYPE_F32:  return buf_read(buf, &value->as_f32, 4);
        case NEO_TYPE_F64:  return buf_read(buf, &value->as_f64, 8);
        case NEO_TYPE_BOOL: {
            uint8_t b;
            r = buf_read(buf, &b, 1);
            if (r.status == NEO_OK) value->as_bool = b != 0;
            return r;
        }
        case NEO_TYPE_STR:
            return neo_protocol_decode_string(buf, &value->as_str);
        default:
            return neo_error(NEO_ERR_PROTOCOL, "unsupported type %d", type);
    }
}

NeoResult neo_protocol_decode_string(NeoProtocolBuffer *buf, char **str) {
    uint32_t len;
    NeoResult r = buf_read(buf, &len, 4);
    if (r.status != NEO_OK) return r;

    if (len == 0) {
        *str = neo_strdup("");
        return neo_ok();
    }

    *str = (char *)neo_malloc(len + 1);
    r = buf_read(buf, *str, len);
    if (r.status != NEO_OK) {
        free(*str);
        *str = NULL;
        return r;
    }
    (*str)[len] = '\0';
    return neo_ok();
}

NeoResult neo_protocol_decode_u32(NeoProtocolBuffer *buf, uint32_t *val) {
    return buf_read(buf, val, 4);
}

NeoResult neo_protocol_decode_u64(NeoProtocolBuffer *buf, uint64_t *val) {
    return buf_read(buf, val, 8);
}

NeoResult neo_protocol_decode_f64(NeoProtocolBuffer *buf, double *val) {
    return buf_read(buf, val, 8);
}

/* ── Security Checks ─────────────────────────────────────────────── */

bool neo_protocol_is_literal(const NeoCommand *cmd) {
    return cmd && (cmd->segment & NEO_SEG_LITERAL) != 0;
}

NeoResult neo_protocol_validate(const NeoCommand *cmd) {
    if (!cmd) {
        return neo_error(NEO_ERR_PROTOCOL, "null command");
    }

    /* LITERAL segments must not have executable opcode */
    if (neo_protocol_is_literal(cmd)) {
        if (cmd->opcode != NEO_OP_LITERAL && cmd->opcode != NEO_OP_NOP) {
            return neo_error(NEO_ERR_SECURITY,
                "LITERAL segment contains executable opcode 0x%02X — blocked",
                cmd->opcode);
        }
    }

    /* Validate opcode range */
    if (cmd->opcode > NEO_OP_EOF && cmd->opcode != NEO_OP_LITERAL) {
        return neo_error(NEO_ERR_PROTOCOL, "unknown opcode 0x%02X", cmd->opcode);
    }

    return neo_ok();
}
