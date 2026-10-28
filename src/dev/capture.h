// V4L2 capture: a thread dequeues buffers, decodes them and puts the result in a newest-frame
// slot. The main thread takes the newest frame when it renders; frames it does not pick up in
// time are overwritten, so there is never a backlog.
#ifndef CAPTURE_H
#define CAPTURE_H

#include <stdint.h>

#include "decode.h"
#include "format.h"

typedef struct capture capture;

typedef enum {
    CAPTURE_STARTING,  // streaming, no frame yet
    CAPTURE_STREAMING,
    CAPTURE_NO_SIGNAL, // no frame for a second: no HDMI signal, or the card is stuck
    CAPTURE_LOST,      // the device is gone; close it and open it again when it is back
} capture_state;

typedef struct {
    capture_state state;
    uint32_t fourcc; // as the driver set it
    int width, height;
    format_interval interval;
    float fps;       // measured over the last second
    uint64_t frames;
    uint64_t dropped; // skipped by the card or the driver, or not picked up in time
    uint64_t errors;  // corrupt or short buffers
} capture_status;

// Opens the device and starts streaming the chosen format. notify is called from the capture
// thread when a frame is ready or the state changes. Returns nullptr and writes a message to
// err on failure.
capture *capture_open(const char *path, const format_choice *fmt, void (*notify)(void *ctx), void *ctx, char *err,
                      size_t err_len);

void capture_close(capture *c);

// The newest frame, if one arrived since the last call; nullptr otherwise. It stays valid until
// the next call.
const frame *capture_take(capture *c);

void capture_get_status(capture *c, capture_status *out);

#endif
