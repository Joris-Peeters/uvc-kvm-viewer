#include "decode.h"

#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>

#include "format.h"
#include "util.h"

struct decoder {
    tjhandle tj;
};

decoder *decoder_create(void) {
    decoder *d = xcalloc(1, sizeof *d);
    d->tj = tj3Init(TJINIT_DECOMPRESS);
    if (!d->tj) {
        free(d);
        return nullptr;
    }
    // Speed over the last bit of accuracy: this is a live view, not a photo.
    tj3Set(d->tj, TJPARAM_FASTDCT, 1);
    tj3Set(d->tj, TJPARAM_FASTUPSAMPLE, 1);
    return d;
}

void decoder_destroy(decoder *d) {
    if (!d)
        return;
    tj3Destroy(d->tj);
    free(d);
}

void frame_free(frame *f) {
    free(f->data);
    *f = (frame){0};
}

static void reserve(frame *f, size_t size) {
    if (f->cap < size) {
        free(f->data);
        f->data = xmalloc(size);
        f->cap = size;
    }
    f->size = size;
}

static bool decode_jpeg(decoder *d, const uint8_t *src, size_t len, frame *out) {
    if (tj3DecompressHeader(d->tj, src, len) < 0)
        return false;
    int w = tj3Get(d->tj, TJPARAM_JPEGWIDTH), h = tj3Get(d->tj, TJPARAM_JPEGHEIGHT);
    if (w <= 0 || h <= 0)
        return false;
    reserve(out, (size_t)w * (size_t)h * 4);
    out->format = FRAME_XRGB8888;
    out->width = w;
    out->height = h;
    out->pitch = w * 4;
    // Frames with a few corrupt bytes decode with a warning; show them anyway. UVC MJPEG
    // without Huffman tables decodes with the standard ones.
    if (tj3Decompress8(d->tj, src, len, out->data, out->pitch, TJPF_BGRX) < 0 &&
        tj3GetErrorCode(d->tj) != TJERR_WARNING)
        return false;
    return true;
}

bool decode_frame(decoder *d, uint32_t fourcc, int width, int height, int bytesperline, const uint8_t *src,
                  size_t len, frame *out) {
    if (fourcc == FMT_MJPG || fourcc == FMT_JPEG)
        return decode_jpeg(d, src, len, out);

    size_t size;
    switch (fourcc) {
    case FMT_YUYV:
    case FMT_UYVY:
        out->format = fourcc == FMT_YUYV ? FRAME_YUY2 : FRAME_UYVY;
        if (bytesperline < width * 2)
            bytesperline = width * 2;
        size = (size_t)bytesperline * (size_t)height;
        break;
    case FMT_NV12:
    case FMT_YU12:
        out->format = fourcc == FMT_NV12 ? FRAME_NV12 : FRAME_IYUV;
        if (bytesperline < width)
            bytesperline = width;
        size = (size_t)bytesperline * (size_t)height * 3 / 2;
        break;
    default: return false;
    }
    if (len < size)
        return false; // a short frame: the card dropped part of it
    reserve(out, size);
    memcpy(out->data, src, size);
    out->width = width;
    out->height = height;
    out->pitch = bytesperline;
    return true;
}
