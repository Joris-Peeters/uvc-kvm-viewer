// Turns a captured V4L2 buffer into a frame the renderer can upload. MJPEG is decoded with
// libjpeg-turbo; raw formats are copied as they are, because SDL textures take them directly.
#ifndef DECODE_H
#define DECODE_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    FRAME_XRGB8888, // decoded MJPEG: B, G, R, X in memory
    FRAME_YUY2,
    FRAME_UYVY,
    FRAME_NV12, // Y plane, then interleaved UV at half height
    FRAME_IYUV, // Y, U, V planes; U and V at half width and height
} frame_format;

// How raw YUV maps to RGB. Decoded MJPEG is RGB already.
typedef enum {
    FRAME_BT601_LIMITED,
    FRAME_BT601_FULL,
    FRAME_BT709_LIMITED,
    FRAME_BT709_FULL,
} frame_colorspace;

typedef struct {
    frame_format format;
    frame_colorspace colorspace;
    int width, height;
    int pitch; // bytes per row of the first plane; chroma planes of IYUV use pitch / 2
    uint8_t *data;
    size_t size, cap;
} frame;

typedef struct decoder decoder;

decoder *decoder_create(void);
void decoder_destroy(decoder *d);

// Fills out from one buffer of fourcc at width x height with bytesperline. Returns false for a
// short or corrupt buffer, which should be dropped.
bool decode_frame(decoder *d, uint32_t fourcc, int width, int height, int bytesperline, const uint8_t *src,
                  size_t len, frame *out);

void frame_free(frame *f);

#endif
