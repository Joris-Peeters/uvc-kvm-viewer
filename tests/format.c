#include "format.h"

#include "test.h"

static void add(format_caps *caps, uint32_t fourcc, int w, int h, const int *fps, int n) {
    format_mode *m = &caps->modes[caps->count++];
    *m = (format_mode){.fourcc = fourcc, .width = w, .height = h, .nrates = n};
    for (int i = 0; i < n; i++)
        m->rates[i] = (format_interval){1, (uint32_t)fps[i]};
}

#define ADD(caps, fmt, w, h, ...)                                                                                      \
    add(caps, fmt, w, h, (const int[]){__VA_ARGS__}, (int)(sizeof((const int[]){__VA_ARGS__}) / sizeof(int)))

// The MS2109 from hardware.md, partly.
static void ms2109(format_caps *c) {
    *c = (format_caps){0};
    ADD(c, FMT_MJPG, 1920, 1080, 60, 30, 25, 20, 10);
    ADD(c, FMT_MJPG, 1600, 1200, 60, 30, 25, 20, 10);
    ADD(c, FMT_MJPG, 1280, 720, 60, 50, 30, 20, 10);
    ADD(c, FMT_MJPG, 640, 480, 60, 50, 30, 20, 10);
    ADD(c, FMT_YUYV, 1920, 1080, 5);
    ADD(c, FMT_YUYV, 1600, 1200, 5);
    ADD(c, FMT_YUYV, 1280, 720, 10);
    ADD(c, FMT_YUYV, 640, 480, 30, 20, 10, 5);
}

// The UltraSemi USB3 card: both formats at every size, 60 50 30 20 10.
static void ultrasemi(format_caps *c) {
    *c = (format_caps){0};
    ADD(c, FMT_YUYV, 1920, 1080, 60, 50, 30, 20, 10);
    ADD(c, FMT_YUYV, 1280, 720, 60, 50, 30, 20, 10);
    ADD(c, FMT_MJPG, 1920, 1080, 60, 50, 30, 20, 10);
    ADD(c, FMT_MJPG, 1280, 720, 60, 50, 30, 20, 10);
    ADD(c, FMT_MJPG, 3840, 2160, 30); // made up, to test the size cap
}

int main(void) {
    format_caps c;
    int w, h, fps;
    format_choice ch;

    ms2109(&c);
    format_size sizes[16];
    int n = format_sizes(&c, sizes, 16);
    CHECK(n == 4);
    CHECK(sizes[0].width == 1920 && sizes[1].width == 1600 && sizes[3].width == 640);
    int rates[16];
    n = format_rates(&c, 640, 480, rates, 16);
    CHECK(n == 6 && rates[0] == 60 && rates[5] == 5);

    CHECK(format_default(&c, &w, &h, &fps));
    CHECK(w == 1920 && h == 1080 && fps == 60);
    CHECK(format_choose(&c, 1920, 1080, 60, &ch));
    CHECK(ch.fourcc == FMT_MJPG && !ch.raw && ch.interval.den == 60);
    CHECK_STR(ch.note, "MJPEG (compressed). Raw only goes up to 5 fps at this size.");
    CHECK(format_choose(&c, 640, 480, 30, &ch));
    CHECK(ch.fourcc == FMT_YUYV && ch.raw);
    CHECK_STR(ch.note, "Raw (YUYV), uncompressed.");
    CHECK(format_choose(&c, 1920, 1080, 5, &ch)); // only raw offers 5
    CHECK(ch.fourcc == FMT_YUYV);
    // A size the card no longer offers falls back to the default, a rate to the best one.
    CHECK(format_choose(&c, 1024, 768, 60, &ch));
    CHECK(ch.width == 1920 && ch.fps == 60);
    CHECK(format_choose(&c, 1280, 720, 75, &ch));
    CHECK(ch.width == 1280 && ch.fps == 60 && ch.fourcc == FMT_MJPG);

    ultrasemi(&c);
    CHECK(format_default(&c, &w, &h, &fps));
    CHECK(w == 1920 && h == 1080 && fps == 60);
    CHECK(format_choose(&c, 1920, 1080, 60, &ch));
    CHECK(ch.fourcc == FMT_YUYV && ch.raw);
    CHECK(format_choose(&c, 3840, 2160, 30, &ch));
    CHECK(ch.fourcc == FMT_MJPG);
    CHECK_STR(ch.note, "MJPEG (compressed). Raw is not offered at this size.");

    // Only an unsupported format: nothing usable.
    c = (format_caps){0};
    ADD(&c, FOURCC('H', '2', '6', '4'), 1920, 1080, 30);
    CHECK(!format_default(&c, &w, &h, &fps));
    CHECK(!format_choose(&c, 1920, 1080, 30, &ch));

    // Only 4K and only above 60 fps: the smallest size and the lowest rate.
    c = (format_caps){0};
    ADD(&c, FMT_MJPG, 3840, 2160, 120, 90);
    CHECK(format_default(&c, &w, &h, &fps));
    CHECK(w == 3840 && fps == 90);

    // 59.94 rounds to 60.
    CHECK(format_fps((format_interval){1001, 60000}) == 60);
    char name[5];
    CHECK_STR(format_name(FMT_NV12, name), "NV12");
    return test_result();
}
