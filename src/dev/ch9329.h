// CH9329 serial-to-HID bridge: sends keyboard and mouse input to the target.
//
// All input functions only update state and queue a report. A background thread does the
// serial I/O, so callers never wait on the link. The thread sends one frame at a time and
// waits for the chip's reply, coalescing mouse movement while it waits.
//
// While the chip does not answer, the thread keeps probing for it with GET_INFO, trying every
// baud rate in turn unless the rate is fixed. When it answers again, everything is released.
#ifndef CH9329_H
#define CH9329_H

#include <stdint.h>

#include "ch9329_proto.h"

typedef struct ch9329 ch9329;

typedef enum {
    CH9329_MOUSE_ABS, // absolute pointer, 0..4095 on both axes
    CH9329_MOUSE_REL, // relative mouse
} ch9329_mouse_mode;

typedef enum {
    CH9329_LINK_DOWN,     // the serial port is gone (adapter unplugged); close and reopen
    CH9329_LINK_NO_REPLY, // the chip does not answer: target off, wrong baud or address
    CH9329_LINK_OK,
} ch9329_link;

typedef struct {
    const char *path;       // prefer a /dev/serial/by-id path
    int baud;               // a fixed rate, 1200 to 115200, or 0 to find it
    int preferred_baud;     // with baud 0: the rate to try first, such as the one found last time
    uint8_t address;        // the chip's serial address, usually 0
    ch9329_variant variant; // CH9329_VARIANT_AUTO decides from the chip's GET_INFO reply
    // Called from the I/O thread when the status changes or the queue has drained. It must
    // not call back into this module.
    void (*notify)(void *ctx);
    void *notify_ctx;
} ch9329_config;

typedef struct {
    ch9329_link link;
    ch9329_variant variant; // AUTO until the chip has answered
    uint8_t version;        // WCH firmware version byte, or CH32V208 board id
    bool target_usb;        // the target has enumerated the HID side
    ch9329_led leds;        // the target's lock key state
    int work_mode;          // WCH work mode (0-3), -1 if unknown or set by the MODE pins
    uint32_t errors;        // commands the chip rejected
    uint32_t timeouts;      // commands the chip did not answer
    uint32_t rtt_us;        // round trip of the last answered command
    int baud;               // the rate in use: the one found once the link is OK
    bool baud_fixed;        // the rate was given, not probed
    int usb_switch;         // CH32V208 only: 0 host, 1 target; -1 unknown or not supported
} ch9329_status;

// Opens the serial port and starts the I/O thread. Returns nullptr with errno set if the
// port cannot be opened. A chip that does not answer is not an error: see the status.
ch9329 *ch9329_open(const ch9329_config *cfg);

// Releases everything on the target, waits up to 250 ms for that to be sent, then closes.
void ch9329_close(ch9329 *dev);

// Releases every key, media key and mouse button on the target. Returns false if the chip
// is not answering, in which case the release is sent once it answers again.
bool ch9329_release_all(ch9329 *dev);

// A key on the HID keyboard page (0x07), which is also SDL's scancode numbering. Usages
// 0xE0-0xE7 are the modifiers. With more than 6 other keys held, the target sees rollover.
void ch9329_key(ch9329 *dev, uint8_t usage, bool down);

// Presses a key with these modifiers and releases it again, as two reports. Keys the caller
// holds stay held.
void ch9329_tap(ch9329 *dev, ch9329_mod mods, uint8_t usage);

// Reports queued or waiting for their reply. The queue drains at the chip's pace.
int ch9329_pending(ch9329 *dev);

// Presses or releases media and application keys, such as CH9329_CONSUMER_VOLUME_UP.
void ch9329_consumer_key(ch9329 *dev, ch9329_consumer keys, bool down);

// Presses or releases CH9329_SYSTEM_* keys (power, sleep, wake) on the target.
void ch9329_system_key(ch9329 *dev, ch9329_system keys, bool down);

// Switches between the target's absolute and relative mouse. Buttons held on the old one
// are released. The default is absolute.
void ch9329_set_mouse_mode(ch9329 *dev, ch9329_mouse_mode mode);

// Sets the held buttons as CH9329_BUTTON_* bits. Back and forward only exist on the absolute
// mouse.
void ch9329_mouse_buttons(ch9329 *dev, ch9329_button buttons);

// Absolute mode only: moves the pointer. x and y are clamped to 0..4095.
void ch9329_mouse_move_abs(ch9329 *dev, int x, int y);

// Relative mode only: moves the mouse. Large moves are sent in steps of at most 127.
void ch9329_mouse_move_rel(ch9329 *dev, int dx, int dy);

// Scrolls the wheel. Positive is up, away from the user.
void ch9329_mouse_wheel(ch9329 *dev, int steps);

// CH32V208 only: routes the switchable USB-A port or SD card reader to the target or the host.
// The status follows the device, which a physical switch can change too.
void ch9329_usb_switch(ch9329 *dev, bool to_target);

void ch9329_get_status(ch9329 *dev, ch9329_status *out);

#endif
