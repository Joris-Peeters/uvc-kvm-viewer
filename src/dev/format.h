// Chooses the capture size, frame rate and pixel format from what a card offers. Pure: the
// capabilities come from devscan, which reads them with V4L2 ioctls.
#ifndef FORMAT_H
#define FORMAT_H

#include <stdint.h>

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define FMT_YUYV FOURCC('Y', 'U', 'Y', 'V')
#define FMT_UYVY FOURCC('U', 'Y', 'V', 'Y')
#define FMT_NV12 FOURCC('N', 'V', '1', '2')
#define FMT_YU12 FOURCC('Y', 'U', '1', '2') // planar 4:2:0, SDL's IYUV
#define FMT_MJPG FOURCC('M', 'J', 'P', 'G')
#define FMT_JPEG FOURCC('J', 'P', 'E', 'G')

#define FORMAT_MAX_RATES 16
#define FORMAT_MAX_MODES 256

// One discrete frame interval, num/den seconds.
typedef struct {
    uint32_t num, den;
} format_interval;

// One pixel format at one size, with every rate the card offers for it.
typedef struct {
    uint32_t fourcc;
    int width, height;
    int nrates;
    format_interval rates[FORMAT_MAX_RATES];
} format_mode;

typedef struct {
    int count;
    format_mode modes[FORMAT_MAX_MODES];
} format_caps;

typedef struct {
    int width, height;
} format_size;

typedef struct {
    uint32_t fourcc;
    int width, height;
    int fps;
    format_interval interval;
    bool raw;
    char note[96]; // for the connect panel, such as "Raw (YUYV), uncompressed."
} format_choice;

// Frames per second of an interval, rounded.
int format_fps(format_interval iv);

// Whether the app can show this format: raw formats that SDL textures take as they are, and MJPEG.
bool format_supported(uint32_t fourcc);
bool format_is_raw(uint32_t fourcc);

// "YUYV", "MJPG", …; buf holds at least 5 bytes.
const char *format_name(uint32_t fourcc, char *buf);

// Every size in any supported format, largest area first. Returns the count.
int format_sizes(const format_caps *caps, format_size *out, int max);

// Every rate at this size in any supported format, highest first. Returns the count.
int format_rates(const format_caps *caps, int width, int height, int *out, int max);

// The largest size up to 1920x1080, at the highest rate up to 60 fps for that size. Returns
// false if the card offers no supported format.
bool format_default(const format_caps *caps, int *width, int *height, int *fps);

// Picks the format for a size and rate: raw if the card delivers it at that size and rate,
// MJPEG otherwise. A size or rate the card does not offer falls back to the default. Returns
// false if there is nothing usable.
bool format_choose(const format_caps *caps, int width, int height, int fps, format_choice *out);

#endif
