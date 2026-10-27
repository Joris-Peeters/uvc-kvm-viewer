// CH9329 serial protocol: frame encoding, reply parsing and payload layouts. No I/O.
//
// Every frame, in both directions, is `57 AB <addr> <cmd> <len> <data…> <sum>`, where sum is
// the low byte of the sum of all preceding bytes. The chip answers every command with
// `cmd | 0x80` on success, or `cmd | 0xC0` plus a 1-byte error code. The CH32V208 firmware in
// Openterface KVM-GO / Mini-KVM v1.2 speaks the same protocol.
#ifndef CH9329_PROTO_H
#define CH9329_PROTO_H

#include <stddef.h>
#include <stdint.h>

typedef enum : uint8_t {
    CH9329_CMD_GET_INFO = 0x01,
    CH9329_CMD_KEYBOARD = 0x02,
    CH9329_CMD_MEDIA = 0x03,
    CH9329_CMD_MOUSE_ABS = 0x04,
    CH9329_CMD_MOUSE_REL = 0x05,
    CH9329_CMD_GET_PARA_CFG = 0x08,
    CH9329_CMD_USB_SWITCH = 0x17, // CH32V208 only: USB-A / SD card routing
} ch9329_cmd;

// Bits added to the command byte of a reply.
typedef enum : uint8_t {
    CH9329_REPLY_OK = 0x80,
    CH9329_REPLY_ERROR = 0xC0,
} ch9329_reply;

// Status byte: the only data byte of a `cmd | 0xC0` error reply, and of the success reply
// to commands that return no data, such as keyboard and mouse frames.
typedef enum : uint8_t {
    CH9329_STATUS_OK = 0x00,
    CH9329_STATUS_TIMEOUT = 0xE1,
    CH9329_STATUS_HEADER = 0xE2,
    CH9329_STATUS_COMMAND = 0xE3,
    CH9329_STATUS_CHECKSUM = 0xE4,
    CH9329_STATUS_PARAM = 0xE5,
    CH9329_STATUS_FAILED = 0xE6,
} ch9329_status_code;

// Lock LED bits in the GET_INFO reply.
typedef enum : uint8_t {
    CH9329_LED_NUM = 1 << 0,
    CH9329_LED_CAPS = 1 << 1,
    CH9329_LED_SCROLL = 1 << 2,
} ch9329_led;

// Modifier bits: the first byte of the keyboard report. Bit n is HID keyboard usage 0xE0 + n.
typedef enum : uint8_t {
    CH9329_MOD_LEFT_CTRL = 1 << 0,
    CH9329_MOD_LEFT_SHIFT = 1 << 1,
    CH9329_MOD_LEFT_ALT = 1 << 2,
    CH9329_MOD_LEFT_GUI = 1 << 3,
    CH9329_MOD_RIGHT_CTRL = 1 << 4,
    CH9329_MOD_RIGHT_SHIFT = 1 << 5,
    CH9329_MOD_RIGHT_ALT = 1 << 6,
    CH9329_MOD_RIGHT_GUI = 1 << 7,
} ch9329_mod;

// Mouse button bits. The relative mouse only has the first three.
typedef enum : uint8_t {
    CH9329_BUTTON_LEFT = 1 << 0,
    CH9329_BUTTON_RIGHT = 1 << 1,
    CH9329_BUTTON_MIDDLE = 1 << 2,
    CH9329_BUTTON_BACK = 1 << 3,
    CH9329_BUTTON_FORWARD = 1 << 4,
} ch9329_button;

// Media and application key bits: the 24-bit consumer key bitmap, in the order of the chip's
// report descriptor. The comments give the HID Consumer page usage of each bit.
typedef enum : uint32_t {
    CH9329_CONSUMER_VOLUME_UP = 1 << 0,     // 0x0E9
    CH9329_CONSUMER_VOLUME_DOWN = 1 << 1,   // 0x0EA
    CH9329_CONSUMER_MUTE = 1 << 2,          // 0x0E2
    CH9329_CONSUMER_PLAY_PAUSE = 1 << 3,    // 0x0CD
    CH9329_CONSUMER_NEXT = 1 << 4,          // 0x0B5
    CH9329_CONSUMER_PREVIOUS = 1 << 5,      // 0x0B6
    CH9329_CONSUMER_STOP = 1 << 6,          // 0x0B7
    CH9329_CONSUMER_EJECT = 1 << 7,         // 0x0B8
    CH9329_CONSUMER_MAIL = 1 << 8,          // 0x18A
    CH9329_CONSUMER_SEARCH = 1 << 9,        // 0x221
    CH9329_CONSUMER_BOOKMARKS = 1 << 10,    // 0x22A
    CH9329_CONSUMER_HOME = 1 << 11,         // 0x223
    CH9329_CONSUMER_BACK = 1 << 12,         // 0x224
    CH9329_CONSUMER_FORWARD = 1 << 13,      // 0x225
    CH9329_CONSUMER_BROWSER_STOP = 1 << 14, // 0x226
    CH9329_CONSUMER_REFRESH = 1 << 15,      // 0x227
    CH9329_CONSUMER_MEDIA_PLAYER = 1 << 16, // 0x183
    CH9329_CONSUMER_BROWSER = 1 << 17,      // 0x196
    CH9329_CONSUMER_CALCULATOR = 1 << 18,   // 0x192
    CH9329_CONSUMER_LOCK = 1 << 19,         // 0x19E, screen lock / screensaver
    CH9329_CONSUMER_FILE_BROWSER = 1 << 20, // 0x194
    CH9329_CONSUMER_MINIMIZE = 1 << 21,     // 0x206
    CH9329_CONSUMER_RECORD = 1 << 22,       // 0x0B2
    CH9329_CONSUMER_REWIND = 1 << 23,       // 0x0B4
} ch9329_consumer;

// System control key bits.
typedef enum : uint8_t {
    CH9329_SYSTEM_POWER = 1 << 0,
    CH9329_SYSTEM_SLEEP = 1 << 1,
    CH9329_SYSTEM_WAKE = 1 << 2,
} ch9329_system;

#define CH9329_MAX_DATA 64
#define CH9329_FRAME_OVERHEAD 6
#define CH9329_MAX_FRAME (CH9329_MAX_DATA + CH9329_FRAME_OVERHEAD)

typedef enum : uint8_t {
    CH9329_VARIANT_AUTO,     // decide from the GET_INFO reply
    CH9329_VARIANT_WCH,      // a WCH CH9329 (or a clone)
    CH9329_VARIANT_CH32V208, // Openterface firmware on a CH32V208
} ch9329_variant;

// A received frame. `data` points into the parser and is only valid during the callback.
typedef struct {
    uint8_t addr;
    uint8_t cmd;
    uint8_t len;
    const uint8_t *data;
} ch9329_frame;

typedef void ch9329_frame_fn(const ch9329_frame *frame, void *ctx);

typedef struct {
    uint8_t buf[CH9329_MAX_FRAME];
    size_t n;
} ch9329_parser;

// Fields of the GET_INFO reply.
typedef struct {
    uint8_t version; // WCH: firmware, 0x30 + minor (0x38 = V1.8). CH32V208: board id 1-3
    bool target_usb; // the target has enumerated the HID side
    ch9329_led leds; // as set by the target
    uint8_t raw[8];
} ch9329_info;

// Fields of the 50-byte GET_PARA_CFG reply. A mode of -1 means the chip's pins decide.
typedef struct {
    int work_mode;
    int serial_mode;
    uint8_t address;
    uint32_t baud;
} ch9329_para_cfg;

// Writes a frame into buf (at least CH9329_FRAME_OVERHEAD + len bytes) and returns its
// length. len must be at most CH9329_MAX_DATA.
size_t ch9329_encode(uint8_t *buf, uint8_t addr, ch9329_cmd cmd, const uint8_t *data, size_t len);

// Frames for the input reports. buf must hold CH9329_MAX_FRAME bytes. Values out of range
// are clamped: x and y to 0..4095, dx, dy and wheel to -127..127.
size_t ch9329_encode_keyboard(uint8_t *buf, uint8_t addr, ch9329_mod mods, const uint8_t keys[6]);
size_t ch9329_encode_mouse_abs(uint8_t *buf, uint8_t addr, ch9329_button buttons, int x, int y, int wheel);
size_t ch9329_encode_mouse_rel(uint8_t *buf, uint8_t addr, ch9329_button buttons, int dx, int dy, int wheel);
// keys holds every held key of its kind; a cleared bit releases that key.
size_t ch9329_encode_consumer(uint8_t *buf, uint8_t addr, ch9329_consumer keys);
size_t ch9329_encode_system(uint8_t *buf, uint8_t addr, ch9329_system keys);

void ch9329_parser_reset(ch9329_parser *p);
// Feeds received bytes. Calls fn for every complete frame with a valid checksum. Garbage
// and corrupted frames are skipped.
void ch9329_parser_feed(ch9329_parser *p, const uint8_t *bytes, size_t n, ch9329_frame_fn *fn, void *ctx);

// Decodes the data of a GET_INFO or GET_PARA_CFG reply. Return false if the frame is not a
// successful reply to that command, or if it is too short.
bool ch9329_decode_info(const ch9329_frame *f, ch9329_info *out);
bool ch9329_decode_para_cfg(const ch9329_frame *f, ch9329_para_cfg *out);

// Which chip sent this GET_INFO reply. Unknown chips are treated as WCH.
ch9329_variant ch9329_guess_variant(const ch9329_info *info);

const char *ch9329_status_name(ch9329_status_code status);

#endif
