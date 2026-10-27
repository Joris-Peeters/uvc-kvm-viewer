#include "ch9329_proto.h"

#include <string.h>

static int clamp(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

size_t ch9329_encode(uint8_t *buf, uint8_t addr, ch9329_cmd cmd, const uint8_t *data, size_t len) {
    buf[0] = 0x57;
    buf[1] = 0xAB;
    buf[2] = addr;
    buf[3] = cmd;
    buf[4] = (uint8_t)len;
    if (len)
        memcpy(buf + 5, data, len);
    uint8_t sum = 0;
    for (size_t i = 0; i < 5 + len; i++)
        sum += buf[i];
    buf[5 + len] = sum;
    return CH9329_FRAME_OVERHEAD + len;
}

size_t ch9329_encode_keyboard(uint8_t *buf, uint8_t addr, ch9329_mod mods, const uint8_t keys[6]) {
    // The CH32V208 firmware rejects anything but exactly 8 bytes.
    uint8_t d[8] = {mods, 0};
    memcpy(d + 2, keys, 6);
    return ch9329_encode(buf, addr, CH9329_CMD_KEYBOARD, d, sizeof d);
}

size_t ch9329_encode_mouse_abs(uint8_t *buf, uint8_t addr, ch9329_button buttons, int x, int y, int wheel) {
    x = clamp(x, 0, 4095);
    y = clamp(y, 0, 4095);
    uint8_t d[7] = {
        0x02,
        buttons,
        (uint8_t)x,
        (uint8_t)(x >> 8),
        (uint8_t)y,
        (uint8_t)(y >> 8),
        (uint8_t)clamp(wheel, -127, 127),
    };
    return ch9329_encode(buf, addr, CH9329_CMD_MOUSE_ABS, d, sizeof d);
}

size_t ch9329_encode_mouse_rel(uint8_t *buf, uint8_t addr, ch9329_button buttons, int dx, int dy, int wheel) {
    uint8_t d[5] = {
        0x01,
        buttons,
        (uint8_t)clamp(dx, -127, 127),
        (uint8_t)clamp(dy, -127, 127),
        (uint8_t)clamp(wheel, -127, 127),
    };
    return ch9329_encode(buf, addr, CH9329_CMD_MOUSE_REL, d, sizeof d);
}

size_t ch9329_encode_consumer(uint8_t *buf, uint8_t addr, ch9329_consumer keys) {
    uint8_t d[4] = {0x02, (uint8_t)keys, (uint8_t)(keys >> 8), (uint8_t)(keys >> 16)};
    return ch9329_encode(buf, addr, CH9329_CMD_MEDIA, d, sizeof d);
}

size_t ch9329_encode_system(uint8_t *buf, uint8_t addr, ch9329_system keys) {
    uint8_t d[2] = {0x01, keys};
    return ch9329_encode(buf, addr, CH9329_CMD_MEDIA, d, sizeof d);
}

void ch9329_parser_reset(ch9329_parser *p) {
    p->n = 0;
}

static void parser_push(ch9329_parser *p, uint8_t b, ch9329_frame_fn *fn, void *ctx);

// Drops the first byte of the buffered frame and looks for the next frame start in the rest.
static void parser_resync(ch9329_parser *p, ch9329_frame_fn *fn, void *ctx) {
    uint8_t rest[CH9329_MAX_FRAME];
    size_t n = p->n - 1;
    memcpy(rest, p->buf + 1, n);
    p->n = 0;
    for (size_t i = 0; i < n; i++)
        parser_push(p, rest[i], fn, ctx);
}

static void parser_push(ch9329_parser *p, uint8_t b, ch9329_frame_fn *fn, void *ctx) {
    p->buf[p->n++] = b;
    if (p->n == 1) {
        if (b != 0x57)
            p->n = 0;
        return;
    }
    if (p->n == 2) {
        if (b != 0xAB)
            parser_resync(p, fn, ctx);
        return;
    }
    if (p->n == 5 && b > CH9329_MAX_DATA) {
        parser_resync(p, fn, ctx);
        return;
    }
    if (p->n < 5 || p->n < (size_t)CH9329_FRAME_OVERHEAD + p->buf[4])
        return;

    uint8_t sum = 0;
    for (size_t i = 0; i < p->n - 1; i++)
        sum += p->buf[i];
    if (sum != p->buf[p->n - 1]) {
        parser_resync(p, fn, ctx);
        return;
    }
    ch9329_frame f = {.addr = p->buf[2], .cmd = p->buf[3], .len = p->buf[4], .data = p->buf + 5};
    p->n = 0;
    fn(&f, ctx);
}

void ch9329_parser_feed(ch9329_parser *p, const uint8_t *bytes, size_t n, ch9329_frame_fn *fn, void *ctx) {
    for (size_t i = 0; i < n; i++)
        parser_push(p, bytes[i], fn, ctx);
}

bool ch9329_decode_info(const ch9329_frame *f, ch9329_info *out) {
    if (f->cmd != (CH9329_CMD_GET_INFO | CH9329_REPLY_OK) || f->len < 8)
        return false;
    memcpy(out->raw, f->data, 8);
    out->version = f->data[0];
    out->target_usb = f->data[1] != 0;
    out->leds = f->data[2] & (CH9329_LED_NUM | CH9329_LED_CAPS | CH9329_LED_SCROLL);
    return true;
}

bool ch9329_decode_para_cfg(const ch9329_frame *f, ch9329_para_cfg *out) {
    if (f->cmd != (CH9329_CMD_GET_PARA_CFG | CH9329_REPLY_OK) || f->len < 15)
        return false;
    const uint8_t *d = f->data;
    // With bit 7 set, the MODE and CFG pins choose the mode and the low bits are ignored.
    out->work_mode = d[0] & 0x80 ? -1 : d[0];
    out->serial_mode = d[1] & 0x80 ? -1 : d[1];
    out->address = d[2];
    out->baud = (uint32_t)d[3] << 24 | (uint32_t)d[4] << 16 | (uint32_t)d[5] << 8 | d[6];
    return true;
}

ch9329_variant ch9329_guess_variant(const ch9329_info *info) {
    // The CH32V208 firmware puts its board id (1 KVM-GO, 2 Mini-KVM v1.2, 3 KeyMod) where
    // the CH9329 has its version, and sets byte 3 to 6.
    if (info->version >= 1 && info->version <= 3 && info->raw[3] == 0x06)
        return CH9329_VARIANT_CH32V208;
    return CH9329_VARIANT_WCH;
}

const char *ch9329_status_name(ch9329_status_code status) {
    switch (status) {
    case CH9329_STATUS_OK: return "ok";
    case CH9329_STATUS_TIMEOUT: return "serial receive timeout";
    case CH9329_STATUS_HEADER: return "bad frame header";
    case CH9329_STATUS_COMMAND: return "unknown command";
    case CH9329_STATUS_CHECKSUM: return "checksum mismatch";
    case CH9329_STATUS_PARAM: return "invalid parameter";
    case CH9329_STATUS_FAILED: return "operation failed";
    default: return "unknown error";
    }
}
