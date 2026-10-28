#define _GNU_SOURCE // eventfd
#include "capture.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "util.h"

#define NBUFS 4
#define NO_SIGNAL_MS 1000

typedef struct {
    void *start;
    size_t len;
} mapping;

struct capture {
    int fd;
    int wake_fd;
    pthread_t thread;
    bool thread_started;
    void (*notify)(void *ctx);
    void *ctx;

    mapping bufs[NBUFS];
    int nbufs;
    uint32_t fourcc;
    int width, height, bytesperline;
    frame_colorspace colorspace;
    decoder *dec;

    // Newest-frame slot: the capture thread owns slots[writing], the main thread
    // slots[reading]. They swap with slots[ready] under the lock.
    pthread_mutex_t lock;
    frame slots[3];
    int writing, ready, reading;
    bool ready_new;
    atomic_bool stop;
    capture_status status;
};

static int xioctl(int fd, unsigned long req, void *arg) {
    int r;
    do
        r = ioctl(fd, req, arg);
    while (r < 0 && errno == EINTR);
    return r;
}

// From the driver's colorimetry, with its defaults resolved the way the V4L2 spec says.
static frame_colorspace colorspace_of(const struct v4l2_pix_format *p) {
    unsigned enc = p->ycbcr_enc, quant = p->quantization;
    if (enc == V4L2_YCBCR_ENC_DEFAULT)
        enc = V4L2_MAP_YCBCR_ENC_DEFAULT(p->colorspace);
    if (quant == V4L2_QUANTIZATION_DEFAULT)
        quant = V4L2_MAP_QUANTIZATION_DEFAULT(false, p->colorspace, enc);
    bool full = quant == V4L2_QUANTIZATION_FULL_RANGE;
    if (enc == V4L2_YCBCR_ENC_709 || enc == V4L2_YCBCR_ENC_XV709)
        return full ? FRAME_BT709_FULL : FRAME_BT709_LIMITED;
    return full ? FRAME_BT601_FULL : FRAME_BT601_LIMITED;
}

static void set_state(capture *c, capture_state s) {
    pthread_mutex_lock(&c->lock);
    bool changed = c->status.state != s;
    c->status.state = s;
    pthread_mutex_unlock(&c->lock);
    if (changed)
        c->notify(c->ctx);
}

// Takes every filled buffer and keeps only the newest; the others count as dropped. Returns
// the index of the newest, -1 if there is none, or -2 if the device is gone.
static int dequeue_newest(capture *c, struct v4l2_buffer *newest, uint64_t *skipped) {
    int found = -1;
    *skipped = 0;
    for (;;) {
        struct v4l2_buffer b = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
        if (xioctl(c->fd, VIDIOC_DQBUF, &b) < 0) {
            if (errno == EAGAIN)
                return found;
            return errno == EIO && found >= 0 ? found : -2;
        }
        if (found >= 0) {
            xioctl(c->fd, VIDIOC_QBUF, newest);
            (*skipped)++;
        }
        *newest = b;
        found = (int)b.index;
    }
}

static void *capture_thread(void *arg) {
    capture *c = arg;
    uint32_t last_seq = 0;
    bool have_seq = false;
    int64_t window_start = now_ns();
    uint64_t window_frames = 0;

    while (!c->stop) {
        struct pollfd fds[2] = {{.fd = c->wake_fd, .events = POLLIN}, {.fd = c->fd, .events = POLLIN}};
        int r = poll(fds, 2, NO_SIGNAL_MS);
        if (fds[0].revents || c->stop)
            break;
        if (r == 0) {
            if (c->status.state != CAPTURE_NO_SIGNAL)
                set_state(c, CAPTURE_NO_SIGNAL);
            continue;
        }
        if (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL) && !(fds[1].revents & POLLIN)) {
            set_state(c, CAPTURE_LOST);
            break;
        }

        struct v4l2_buffer b;
        uint64_t skipped;
        int idx = dequeue_newest(c, &b, &skipped);
        if (idx == -2) {
            fprintf(stderr, "capture: %s\n", strerror(errno));
            set_state(c, CAPTURE_LOST);
            break;
        }
        if (idx < 0)
            continue;

        uint64_t gap = have_seq && b.sequence > last_seq + 1 ? b.sequence - last_seq - 1 : 0;
        last_seq = b.sequence;
        have_seq = true;

        frame *f = &c->slots[c->writing];
        bool ok = !(b.flags & V4L2_BUF_FLAG_ERROR) && b.bytesused > 0 &&
                  decode_frame(c->dec, c->fourcc, c->width, c->height, c->bytesperline, c->bufs[idx].start,
                               b.bytesused, f);
        f->colorspace = c->colorspace;
        xioctl(c->fd, VIDIOC_QBUF, &b);

        int64_t now = now_ns();
        pthread_mutex_lock(&c->lock);
        c->status.dropped += gap + skipped;
        if (ok) {
            if (c->ready_new)
                c->status.dropped++; // the main thread did not take the previous one
            int t = c->ready;
            c->ready = c->writing;
            c->writing = t;
            c->ready_new = true;
            c->status.frames++;
            window_frames++;
        } else {
            c->status.errors++;
        }
        if (now - window_start >= 1000 * MS_NS) {
            c->status.fps = (float)((double)window_frames * 1e9 / (double)(now - window_start));
            window_frames = 0;
            window_start = now;
        }
        capture_state prev = c->status.state;
        if (ok)
            c->status.state = CAPTURE_STREAMING;
        pthread_mutex_unlock(&c->lock);
        if (ok || prev != c->status.state)
            c->notify(c->ctx);
    }
    return nullptr;
}

static void cleanup(capture *c) {
    if (c->fd >= 0) {
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(c->fd, VIDIOC_STREAMOFF, &type);
    }
    for (int i = 0; i < c->nbufs; i++)
        munmap(c->bufs[i].start, c->bufs[i].len);
    if (c->fd >= 0)
        close(c->fd);
    if (c->wake_fd >= 0)
        close(c->wake_fd);
    for (int i = 0; i < 3; i++)
        frame_free(&c->slots[i]);
    decoder_destroy(c->dec);
    pthread_mutex_destroy(&c->lock);
    free(c);
}

static capture *fail(capture *c, char *err, size_t n, const char *what) {
    int e = errno;
    if (e == EBUSY)
        snprintf(err, n, "%s: the capture card is busy (is another app using it?)", what);
    else
        snprintf(err, n, "%s: %s", what, strerror(e));
    cleanup(c);
    return nullptr;
}

capture *capture_open(const char *path, const format_choice *fmt, void (*notify)(void *ctx), void *ctx, char *err,
                      size_t err_len) {
    capture *c = xcalloc(1, sizeof *c);
    c->fd = c->wake_fd = -1;
    c->notify = notify;
    c->ctx = ctx;
    c->writing = 0;
    c->ready = 1;
    c->reading = 2;
    pthread_mutex_init(&c->lock, nullptr);

    c->dec = decoder_create();
    if (!c->dec) {
        errno = ENOMEM;
        return fail(c, err, err_len, "JPEG decoder");
    }
    c->fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (c->fd < 0)
        return fail(c, err, err_len, "Cannot open the capture card");
    c->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (c->wake_fd < 0)
        return fail(c, err, err_len, "eventfd");

    struct v4l2_format f = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    f.fmt.pix.width = (uint32_t)fmt->width;
    f.fmt.pix.height = (uint32_t)fmt->height;
    f.fmt.pix.pixelformat = fmt->fourcc;
    f.fmt.pix.field = V4L2_FIELD_ANY;
    if (xioctl(c->fd, VIDIOC_S_FMT, &f) < 0)
        return fail(c, err, err_len, "Cannot set the capture format");
    if (f.fmt.pix.pixelformat != fmt->fourcc) {
        errno = EINVAL;
        return fail(c, err, err_len, "The card refused the capture format");
    }
    c->fourcc = f.fmt.pix.pixelformat;
    c->width = (int)f.fmt.pix.width;
    c->height = (int)f.fmt.pix.height;
    c->bytesperline = (int)f.fmt.pix.bytesperline;
    c->colorspace = colorspace_of(&f.fmt.pix);

    struct v4l2_streamparm parm = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    parm.parm.capture.timeperframe.numerator = fmt->interval.num;
    parm.parm.capture.timeperframe.denominator = fmt->interval.den;
    xioctl(c->fd, VIDIOC_S_PARM, &parm); // not every driver supports it; the rate is then fixed
    format_interval iv = fmt->interval;
    if (xioctl(c->fd, VIDIOC_G_PARM, &parm) == 0 && parm.parm.capture.timeperframe.numerator)
        iv = (format_interval){parm.parm.capture.timeperframe.numerator, parm.parm.capture.timeperframe.denominator};

    struct v4l2_requestbuffers req = {.count = NBUFS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
    if (xioctl(c->fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2)
        return fail(c, err, err_len, "Cannot allocate capture buffers");
    for (uint32_t i = 0; i < req.count && i < NBUFS; i++) {
        struct v4l2_buffer b = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i};
        if (xioctl(c->fd, VIDIOC_QUERYBUF, &b) < 0)
            return fail(c, err, err_len, "VIDIOC_QUERYBUF");
        void *p = mmap(nullptr, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, c->fd, b.m.offset);
        if (p == MAP_FAILED)
            return fail(c, err, err_len, "Cannot map capture buffers");
        c->bufs[c->nbufs++] = (mapping){p, b.length};
        if (xioctl(c->fd, VIDIOC_QBUF, &b) < 0)
            return fail(c, err, err_len, "VIDIOC_QBUF");
    }
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(c->fd, VIDIOC_STREAMON, &type) < 0)
        return fail(c, err, err_len, "Cannot start streaming");

    c->status = (capture_status){
        .state = CAPTURE_STARTING,
        .fourcc = c->fourcc,
        .width = c->width,
        .height = c->height,
        .interval = iv,
    };
    if (pthread_create(&c->thread, nullptr, capture_thread, c) != 0) {
        errno = EAGAIN;
        return fail(c, err, err_len, "Cannot start the capture thread");
    }
    c->thread_started = true;
    return c;
}

void capture_close(capture *c) {
    if (!c)
        return;
    c->stop = true;
    uint64_t one = 1;
    (void)!write(c->wake_fd, &one, sizeof one);
    if (c->thread_started)
        pthread_join(c->thread, nullptr);
    cleanup(c);
}

const frame *capture_take(capture *c) {
    pthread_mutex_lock(&c->lock);
    const frame *f = nullptr;
    if (c->ready_new) {
        int t = c->reading;
        c->reading = c->ready;
        c->ready = t;
        c->ready_new = false;
        f = &c->slots[c->reading];
    }
    pthread_mutex_unlock(&c->lock);
    return f;
}

void capture_get_status(capture *c, capture_status *out) {
    pthread_mutex_lock(&c->lock);
    *out = c->status;
    pthread_mutex_unlock(&c->lock);
}
