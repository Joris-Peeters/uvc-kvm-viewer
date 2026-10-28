#include "format.h"

#include <stdio.h>

#define DEFAULT_MAX_W 1920
#define DEFAULT_MAX_H 1080
#define DEFAULT_MAX_FPS 60
#define COUNT_RATES (FORMAT_MAX_RATES * 8) // rates of one size across all formats

// In order of preference.
static const uint32_t raw_formats[] = {FMT_YUYV, FMT_UYVY, FMT_NV12, FMT_YU12};

int format_fps(format_interval iv) {
    if (!iv.num)
        return 0;
    return (int)((iv.den + iv.num / 2) / iv.num);
}

bool format_is_raw(uint32_t fourcc) {
    for (unsigned i = 0; i < sizeof raw_formats / sizeof *raw_formats; i++)
        if (raw_formats[i] == fourcc)
            return true;
    return false;
}

bool format_supported(uint32_t fourcc) {
    return format_is_raw(fourcc) || fourcc == FMT_MJPG || fourcc == FMT_JPEG;
}

const char *format_name(uint32_t fourcc, char *buf) {
    for (int i = 0; i < 4; i++) {
        char c = (char)(fourcc >> 8 * i);
        buf[i] = c >= 0x20 && c < 0x7F ? c : '?';
    }
    buf[4] = '\0';
    return buf;
}

static long area(int w, int h) {
    return (long)w * h;
}

int format_sizes(const format_caps *caps, format_size *out, int max) {
    int n = 0;
    for (int i = 0; i < caps->count; i++) {
        const format_mode *m = &caps->modes[i];
        if (!format_supported(m->fourcc) || !m->nrates)
            continue;
        bool seen = false;
        for (int j = 0; j < n && !seen; j++)
            seen = out[j].width == m->width && out[j].height == m->height;
        if (seen || n == max)
            continue;
        // Insert sorted: largest area first, wider first on a tie.
        int at = n;
        while (at > 0 && (area(out[at - 1].width, out[at - 1].height) < area(m->width, m->height) ||
                          (area(out[at - 1].width, out[at - 1].height) == area(m->width, m->height) &&
                           out[at - 1].width < m->width))) {
            out[at] = out[at - 1];
            at--;
        }
        out[at] = (format_size){m->width, m->height};
        n++;
    }
    return n;
}

int format_rates(const format_caps *caps, int width, int height, int *out, int max) {
    int n = 0;
    for (int i = 0; i < caps->count; i++) {
        const format_mode *m = &caps->modes[i];
        if (!format_supported(m->fourcc) || m->width != width || m->height != height)
            continue;
        for (int r = 0; r < m->nrates; r++) {
            int fps = format_fps(m->rates[r]);
            bool seen = fps <= 0;
            for (int j = 0; j < n && !seen; j++)
                seen = out[j] == fps;
            if (seen || n == max)
                continue;
            int at = n;
            while (at > 0 && out[at - 1] < fps) {
                out[at] = out[at - 1];
                at--;
            }
            out[at] = fps;
            n++;
        }
    }
    return n;
}

static int default_rate(const int *rates, int n) {
    for (int i = 0; i < n; i++)
        if (rates[i] <= DEFAULT_MAX_FPS)
            return rates[i];
    return rates[n - 1]; // every rate is above the cap: the lowest
}

bool format_default(const format_caps *caps, int *width, int *height, int *fps) {
    format_size sizes[FORMAT_MAX_MODES];
    int n = format_sizes(caps, sizes, FORMAT_MAX_MODES);
    if (!n)
        return false;
    format_size pick = sizes[n - 1]; // nothing fits the cap: the smallest
    for (int i = 0; i < n; i++)
        if (sizes[i].width <= DEFAULT_MAX_W && sizes[i].height <= DEFAULT_MAX_H) {
            pick = sizes[i];
            break;
        }
    int rates[COUNT_RATES];
    int nrates = format_rates(caps, pick.width, pick.height, rates, COUNT_RATES);
    *width = pick.width;
    *height = pick.height;
    *fps = default_rate(rates, nrates);
    return true;
}

// The mode of this format and size, or nullptr.
static const format_mode *find_mode(const format_caps *caps, uint32_t fourcc, int width, int height) {
    for (int i = 0; i < caps->count; i++) {
        const format_mode *m = &caps->modes[i];
        if (m->fourcc == fourcc && m->width == width && m->height == height)
            return m;
    }
    return nullptr;
}

// The interval of this mode that gives fps, if there is one.
static bool find_rate(const format_mode *m, int fps, format_interval *out) {
    for (int r = 0; r < m->nrates; r++)
        if (format_fps(m->rates[r]) == fps) {
            *out = m->rates[r];
            return true;
        }
    return false;
}

static int max_fps(const format_mode *m) {
    int best = 0;
    for (int r = 0; r < m->nrates; r++)
        if (format_fps(m->rates[r]) > best)
            best = format_fps(m->rates[r]);
    return best;
}

bool format_choose(const format_caps *caps, int width, int height, int fps, format_choice *out) {
    int rates[COUNT_RATES];
    int nrates = format_rates(caps, width, height, rates, COUNT_RATES);
    if (!nrates) {
        if (!format_default(caps, &width, &height, &fps))
            return false;
        nrates = format_rates(caps, width, height, rates, COUNT_RATES);
    }
    bool offered = false;
    for (int i = 0; i < nrates; i++)
        offered |= rates[i] == fps;
    if (!offered)
        fps = default_rate(rates, nrates);

    *out = (format_choice){.width = width, .height = height, .fps = fps};
    char name[5];

    // Raw, if any raw format has this size at this rate. Remember the best raw rate for the note.
    int raw_best = 0;
    for (unsigned i = 0; i < sizeof raw_formats / sizeof *raw_formats; i++) {
        const format_mode *m = find_mode(caps, raw_formats[i], width, height);
        if (!m)
            continue;
        if (find_rate(m, fps, &out->interval)) {
            out->fourcc = m->fourcc;
            out->raw = true;
            snprintf(out->note, sizeof out->note, "Raw (%s), uncompressed.", format_name(m->fourcc, name));
            return true;
        }
        if (max_fps(m) > raw_best)
            raw_best = max_fps(m);
    }

    const format_mode *m = find_mode(caps, FMT_MJPG, width, height);
    if (!m || !find_rate(m, fps, &out->interval))
        m = find_mode(caps, FMT_JPEG, width, height);
    if (!m || !find_rate(m, fps, &out->interval))
        return false; // not reached: fps is one of the offered rates, and raw did not have it
    out->fourcc = m->fourcc;

    bool any_raw = false;
    for (int i = 0; i < caps->count && !any_raw; i++)
        any_raw = format_is_raw(caps->modes[i].fourcc);
    if (raw_best)
        snprintf(out->note, sizeof out->note, "MJPEG (compressed). Raw only goes up to %d fps at this size.",
                 raw_best);
    else if (any_raw)
        snprintf(out->note, sizeof out->note, "MJPEG (compressed). Raw is not offered at this size.");
    else
        snprintf(out->note, sizeof out->note, "MJPEG (compressed). The card offers no raw format.");
    return true;
}
