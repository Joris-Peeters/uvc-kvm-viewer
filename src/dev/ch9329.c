#define _GNU_SOURCE // eventfd
#include "ch9329.h"

#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

#include "serial.h"

#define MS 1000000LL // in ns

#define QUEUE_LEN 128
#define INFO_INTERVAL (1000 * MS) // GET_INFO poll: LEDs, target status, liveness
#define LED_DELAY (50 * MS)       // poll this soon after a lock key, once the target set its LEDs
#define MAX_TIMEOUTS 3            // unanswered commands in a row before the link counts as lost
#define CLOSE_DRAIN (250 * MS)
#define PROBE_PAUSE (1000 * MS)   // between rounds of baud rate probing
#define SWITCH_INTERVAL (1600 * MS) // CH32V208 USB switch state poll

// Probing order after the preferred rate: the common rates first, then the rest.
static const int probe_rates[] = {115200, 57600, 9600, 1200, 2400, 4800, 19200, 38400};

typedef enum {
    REPORT_KEYBOARD,
    REPORT_CONSUMER,
    REPORT_SYSTEM,
    REPORT_MOUSE_ABS,
    REPORT_MOUSE_REL,
} report_kind;

// One queued report. Each one carries the complete state of its device, so collapsing the
// queue can lose intermediate presses but never leaves the target in a wrong final state.
typedef struct {
    report_kind kind;
    bool motion;     // only movement or wheel: later movement may be merged into it
    uint8_t keys[8]; // keyboard: modifiers, 0, 6 keys
    uint32_t bits;   // consumer and system key bitmap
    ch9329_button buttons;
    int x, y;  // absolute: position. relative: deltas not sent yet
    int wheel; // steps not sent yet
} report;

struct ch9329 {
    int fd;
    int wake_fd;
    uint8_t addr;
    int baud;
    void (*notify)(void *ctx);
    void *notify_ctx;
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t idle; // broadcast when nothing is queued or in flight

    // Everything below is protected by lock.
    bool stop;
    ch9329_status status;

    // Input state as the caller set it last.
    ch9329_mod mods;
    uint8_t held[32]; // bitmap of held keyboard usages, modifiers excluded
    int nheld;
    ch9329_consumer consumer;
    ch9329_system system;
    bool media_used; // media or system keys were used, so resync their state too
    ch9329_mouse_mode mouse_mode;
    ch9329_button buttons;
    int abs_x, abs_y;
    bool abs_valid;

    report queue[QUEUE_LEN];
    int head, count;

    // I/O thread.
    ch9329_parser parser;
    ch9329_cmd in_flight; // command waiting for its reply, 0 if none
    int64_t sent_at;
    int64_t deadline;
    int64_t next_info;
    int timeouts_in_row;
    bool want_para_cfg;
    bool para_cfg_done;
    bool warned_silent;
    int want_switch; // USB switch op to send, -1 if none
    int64_t next_switch_poll;
    bool busy;       // reports were queued since the queue last drained
    bool changed;    // call notify before sleeping

    // Baud rates to probe, the preferred one first. Only one with a fixed rate.
    int rates[1 + sizeof probe_rates / sizeof *probe_rates];
    int nrates;
    int rate_index;
};

static int64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 * MS + ts.tv_nsec;
}

static int clamp(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static void wake(ch9329 *dev) {
    uint64_t one = 1;
    (void)!write(dev->wake_fd, &one, sizeof one);
}

// --- Queue -------------------------------------------------------------------------------

static report *queue_tail(ch9329 *dev) {
    return dev->count ? &dev->queue[(dev->head + dev->count - 1) % QUEUE_LEN] : nullptr;
}

static void queue_push(ch9329 *dev, const report *r) {
    if (dev->count < QUEUE_LEN)
        dev->queue[(dev->head + dev->count++) % QUEUE_LEN] = *r;
}

static void keyboard_report(const ch9329 *dev, report *r) {
    *r = (report){.kind = REPORT_KEYBOARD, .keys = {dev->mods}};
    if (dev->nheld > 6) {
        memset(r->keys + 2, 0x01, 6); // ErrorRollOver: the target keeps its current state
        return;
    }
    for (int usage = 0, n = 2; usage < 256 && n < 8; usage++)
        if (dev->held[usage / 8] & 1 << usage % 8)
            r->keys[n++] = (uint8_t)usage;
}

static report mouse_report(const ch9329 *dev, bool motion, int x, int y, int wheel) {
    return (report){
        .kind = dev->mouse_mode == CH9329_MOUSE_ABS ? REPORT_MOUSE_ABS : REPORT_MOUSE_REL,
        .motion = motion,
        .buttons = dev->buttons,
        .x = x,
        .y = y,
        .wheel = wheel,
    };
}

// Queues the complete current state of every device.
static void queue_full_state(ch9329 *dev) {
    report r;
    keyboard_report(dev, &r);
    queue_push(dev, &r);
    if (dev->media_used) {
        queue_push(dev, &(report){.kind = REPORT_CONSUMER, .bits = dev->consumer});
        queue_push(dev, &(report){.kind = REPORT_SYSTEM, .bits = dev->system});
    }
    if (dev->mouse_mode == CH9329_MOUSE_REL)
        r = mouse_report(dev, false, 0, 0, 0);
    else if (dev->abs_valid)
        r = mouse_report(dev, false, dev->abs_x, dev->abs_y, 0);
    else
        return;
    queue_push(dev, &r);
}

// Queues a report that the caller's state change produced. The state itself must already
// be updated.
static void enqueue(ch9329 *dev, const report *r) {
    if (dev->status.link != CH9329_LINK_OK)
        return; // the state is sent when the chip answers again
    if (dev->count == QUEUE_LEN) {
        dev->count = 0;
        queue_full_state(dev);
    } else {
        queue_push(dev, r);
    }
    dev->busy = true;
    wake(dev);
}

static void enqueue_mouse(ch9329 *dev, bool motion, int x, int y, int wheel) {
    report r = mouse_report(dev, motion, x, y, wheel);
    report *tail = queue_tail(dev);
    if (motion && dev->status.link == CH9329_LINK_OK && tail && tail->motion && tail->kind == r.kind &&
        tail->buttons == r.buttons) {
        if (r.kind == REPORT_MOUSE_ABS) {
            tail->x = x;
            tail->y = y;
        } else {
            tail->x += x;
            tail->y += y;
        }
        tail->wheel += wheel;
        wake(dev);
        return;
    }
    enqueue(dev, &r);
}

// --- I/O thread --------------------------------------------------------------------------

// Builds the frame for the report at the head of the queue, and removes the report once it
// is fully sent. Relative movement and wheel steps beyond ±127 take several frames.
static size_t encode_head(ch9329 *dev, uint8_t *buf) {
    report *r = &dev->queue[dev->head];
    size_t n = 0;
    bool done = true;
    switch (r->kind) {
    case REPORT_KEYBOARD: n = ch9329_encode_keyboard(buf, dev->addr, r->keys[0], r->keys + 2); break;
    case REPORT_CONSUMER: n = ch9329_encode_consumer(buf, dev->addr, r->bits); break;
    case REPORT_SYSTEM: n = ch9329_encode_system(buf, dev->addr, (ch9329_system)r->bits); break;
    case REPORT_MOUSE_ABS: {
        int wheel = clamp(r->wheel, -127, 127);
        n = ch9329_encode_mouse_abs(buf, dev->addr, r->buttons, r->x, r->y, wheel);
        r->wheel -= wheel;
        done = r->wheel == 0;
        break;
    }
    case REPORT_MOUSE_REL: {
        int dx = clamp(r->x, -127, 127), dy = clamp(r->y, -127, 127);
        int wheel = clamp(r->wheel, -127, 127);
        n = ch9329_encode_mouse_rel(buf, dev->addr, r->buttons, dx, dy, wheel);
        r->x -= dx;
        r->y -= dy;
        r->wheel -= wheel;
        done = !r->x && !r->y && !r->wheel;
        break;
    }
    }
    if (done) {
        dev->head = (dev->head + 1) % QUEUE_LEN;
        dev->count--;
    } else {
        r->motion = true; // its button change is sent, the rest is movement
    }
    return n;
}

// Picks the next frame to send: queued input first, then status polls.
static size_t next_frame(ch9329 *dev, uint8_t *buf, int64_t now) {
    bool ok = dev->status.link == CH9329_LINK_OK;
    // Constant mouse movement on a slow link must not starve the poll forever.
    bool info_overdue = now >= dev->next_info + INFO_INTERVAL;
    if (ok && dev->count && !info_overdue)
        return encode_head(dev, buf);
    if (ok && dev->want_para_cfg) {
        dev->want_para_cfg = false;
        return ch9329_encode(buf, dev->addr, CH9329_CMD_GET_PARA_CFG, nullptr, 0);
    }
    if (ok && dev->status.variant == CH9329_VARIANT_CH32V208 && (dev->want_switch >= 0 || now >= dev->next_switch_poll)) {
        uint8_t op = dev->want_switch >= 0 ? (uint8_t)dev->want_switch : 3; // 0 host, 1 target, 3 query
        dev->want_switch = -1;
        dev->next_switch_poll = now + SWITCH_INTERVAL;
        return ch9329_encode(buf, dev->addr, CH9329_CMD_USB_SWITCH, (uint8_t[]){0, 0, 0, 0, op}, 5);
    }
    if (now >= dev->next_info) {
        dev->next_info = now + INFO_INTERVAL;
        return ch9329_encode(buf, dev->addr, CH9329_CMD_GET_INFO, nullptr, 0);
    }
    return 0;
}

// How long to wait for the reply to a frame of n bytes: twice the time on the wire for the
// frame and its reply, plus 10 ms for the chip and the USB-serial adapter.
static int64_t reply_timeout(const ch9329 *dev, size_t n, ch9329_cmd cmd) {
    size_t reply_len = CH9329_FRAME_OVERHEAD + (cmd == CH9329_CMD_GET_INFO       ? 8
                                                : cmd == CH9329_CMD_GET_PARA_CFG ? 50
                                                                                 : 1);
    return 2 * (int64_t)(n + reply_len) * 10 * 1000 * MS / dev->baud + 10 * MS;
}

static void link_down(ch9329 *dev, int err) {
    if (dev->status.link == CH9329_LINK_DOWN)
        return;
    fprintf(stderr, "ch9329: serial port lost: %s\n", strerror(err));
    dev->status.link = CH9329_LINK_DOWN;
    dev->in_flight = 0;
    dev->count = 0;
    dev->changed = true;
}

// Sets the probing order: preferred first, then probe_rates without it. A fixed rate is the
// only one.
static void probe_reset(ch9329 *dev, int preferred, bool fixed) {
    dev->nrates = 0;
    dev->rate_index = 0;
    if (preferred)
        dev->rates[dev->nrates++] = preferred;
    if (fixed && preferred)
        return;
    for (size_t i = 0; i < sizeof probe_rates / sizeof *probe_rates; i++)
        if (probe_rates[i] != preferred)
            dev->rates[dev->nrates++] = probe_rates[i];
}

static void set_baud(ch9329 *dev, int baud) {
    if (baud == dev->baud)
        return;
    if (serial_set_baud(dev->fd, baud) < 0) {
        link_down(dev, errno);
        return;
    }
    dev->baud = baud;
    dev->status.baud = baud;
    ch9329_parser_reset(&dev->parser);
}

// The chip did not answer at this rate: move on to the next one. A round over every rate is
// followed by a pause, so a chip without power does not keep the thread busy.
static void probe_next(ch9329 *dev, int64_t now) {
    if (dev->nrates <= 1)
        return; // fixed rate: GET_INFO is retried at the normal interval
    dev->rate_index = (dev->rate_index + 1) % dev->nrates;
    dev->next_info = dev->rate_index == 0 ? now + PROBE_PAUSE : now;
    set_baud(dev, dev->rates[dev->rate_index]);
}

// Forgets every key, media key and button the caller holds.
static void clear_input(ch9329 *dev) {
    dev->mods = 0;
    memset(dev->held, 0, sizeof dev->held);
    dev->nheld = 0;
    dev->consumer = 0;
    dev->system = 0;
    dev->buttons = 0;
}

static void link_up(ch9329 *dev) {
    const ch9329_status *s = &dev->status;
    if (s->variant == CH9329_VARIANT_CH32V208)
        fprintf(stderr, "ch9329: connected to Openterface CH32V208, board %u", s->version);
    else if (s->version >= 0x30 && s->version <= 0x39)
        fprintf(stderr, "ch9329: connected to CH9329 V1.%d", s->version - 0x30);
    else
        fprintf(stderr, "ch9329: connected to CH9329, version 0x%02x", s->version);
    fprintf(stderr, ", target USB %s\n", s->target_usb ? "enumerated" : "not connected");

    dev->status.link = CH9329_LINK_OK;
    dev->timeouts_in_row = 0;
    dev->warned_silent = false;
    dev->changed = true;
    // If the link drops again, the rate that worked is tried first.
    probe_reset(dev, dev->baud, dev->status.baud_fixed);
    dev->next_switch_poll = 0;
    // The CH32V208 firmware answers GET_PARA_CFG with a fixed block, so only ask a CH9329.
    if (!dev->para_cfg_done && s->variant == CH9329_VARIANT_WCH)
        dev->want_para_cfg = true;
    // The target may have missed changes while the chip was silent, or the chip was just
    // powered up. Release everything, so nothing pressed before the outage stays held.
    clear_input(dev);
    dev->count = 0;
    queue_full_state(dev);
    dev->busy = true;
}

static void on_timeout(ch9329 *dev, int64_t now) {
    dev->in_flight = 0;
    dev->status.timeouts++;
    if (dev->status.link == CH9329_LINK_OK) {
        if (++dev->timeouts_in_row >= MAX_TIMEOUTS) {
            fprintf(stderr, "ch9329: no reply from the chip; is the target end powered?\n");
            dev->status.link = CH9329_LINK_NO_REPLY;
            dev->status.usb_switch = -1;
            dev->count = 0;
            dev->changed = true;
        }
        return;
    }
    if (!dev->warned_silent && (dev->nrates <= 1 || dev->rate_index == dev->nrates - 1)) {
        if (dev->nrates <= 1)
            fprintf(stderr, "ch9329: no reply at %d baud, address %u; is the target end plugged in?\n", dev->baud,
                    dev->addr);
        else
            fprintf(stderr, "ch9329: no reply at any baud rate, address %u; is the target end plugged in?\n",
                    dev->addr);
        dev->warned_silent = true;
    }
    probe_next(dev, now);
}

static void on_info(ch9329 *dev, const ch9329_frame *f) {
    ch9329_info info;
    if (!ch9329_decode_info(f, &info))
        return;
    if (info.version != dev->status.version || info.target_usb != dev->status.target_usb ||
        info.leds != dev->status.leds)
        dev->changed = true;
    dev->status.version = info.version;
    dev->status.target_usb = info.target_usb;
    dev->status.leds = info.leds;
    if (dev->status.variant == CH9329_VARIANT_AUTO)
        dev->status.variant = ch9329_guess_variant(&info);
    if (dev->status.link == CH9329_LINK_NO_REPLY)
        link_up(dev);
}

static void on_para_cfg(ch9329 *dev, const ch9329_frame *f) {
    ch9329_para_cfg cfg;
    if (!ch9329_decode_para_cfg(f, &cfg))
        return;
    dev->para_cfg_done = true;
    dev->status.work_mode = cfg.work_mode;
    if (cfg.work_mode == -1)
        fprintf(stderr, "ch9329: work mode is set by the MODE pins (mode 0 if unconnected); "
                        "mode 2 is recommended\n");
    else if (cfg.work_mode == 1)
        fprintf(stderr, "ch9329: work mode 1 (keyboard only): the mouse will not work\n");
    else if (cfg.work_mode == 3)
        fprintf(stderr, "ch9329: work mode 3 (custom HID only): keyboard and mouse will not work\n");
}

static void on_frame(const ch9329_frame *f, void *ctx) {
    ch9329 *dev = ctx;
    if (f->addr != dev->addr || !(f->cmd & CH9329_REPLY_OK))
        return;
    ch9329_cmd cmd = f->cmd & ~CH9329_REPLY_ERROR;
    bool rejected = (f->cmd & CH9329_REPLY_ERROR) == CH9329_REPLY_ERROR;

    if (cmd == dev->in_flight) {
        dev->in_flight = 0;
        dev->status.rtt_us = (uint32_t)((now_ns() - dev->sent_at) / 1000);
    }
    dev->timeouts_in_row = 0;

    // These replies carry data, not a status byte.
    bool has_data = cmd == CH9329_CMD_GET_INFO || cmd == CH9329_CMD_GET_PARA_CFG || cmd == CH9329_CMD_USB_SWITCH;
    if (rejected || (!has_data && f->len && f->data[0] != CH9329_STATUS_OK)) {
        dev->status.errors++;
        fprintf(stderr, "ch9329: command 0x%02x failed: %s\n", cmd,
                f->len ? ch9329_status_name(f->data[0]) : "no status");
    } else if (cmd == CH9329_CMD_GET_INFO) {
        on_info(dev, f);
    } else if (cmd == CH9329_CMD_GET_PARA_CFG) {
        on_para_cfg(dev, f);
    } else if (cmd == CH9329_CMD_USB_SWITCH && f->len >= 1 && f->data[0] <= 1 && dev->status.usb_switch != f->data[0]) {
        dev->status.usb_switch = f->data[0];
        dev->changed = true;
    }
}

// When the thread next has to act on its own: a reply deadline, a poll or a probe.
static int64_t next_wake(const ch9329 *dev) {
    if (dev->in_flight)
        return dev->deadline;
    int64_t until = dev->next_info;
    if (dev->status.link == CH9329_LINK_OK && dev->status.variant == CH9329_VARIANT_CH32V208 &&
        dev->next_switch_poll < until)
        until = dev->next_switch_poll;
    return until;
}

static void *io_thread(void *arg) {
    ch9329 *dev = arg;
    pthread_mutex_lock(&dev->lock);
    while (!dev->stop) {
        int64_t now = now_ns();
        if (dev->in_flight && now >= dev->deadline)
            on_timeout(dev, now);

        if (!dev->in_flight && dev->status.link != CH9329_LINK_DOWN) {
            uint8_t buf[CH9329_MAX_FRAME];
            size_t n = next_frame(dev, buf, now);
            if (n) {
                dev->in_flight = buf[3];
                dev->sent_at = now;
                dev->deadline = now + reply_timeout(dev, n, buf[3]);
                pthread_mutex_unlock(&dev->lock);
                ssize_t w = write(dev->fd, buf, n);
                int err = errno;
                pthread_mutex_lock(&dev->lock);
                if (w < 0 && err != EAGAIN && err != EINTR)
                    link_down(dev, err);
            }
        }
        if (!dev->in_flight && !dev->count) {
            pthread_cond_broadcast(&dev->idle);
            if (dev->busy) {
                dev->busy = false;
                dev->changed = true;
            }
        }

        // Sleep until a reply, new input, the reply deadline or the next poll.
        int timeout = -1;
        if (dev->status.link != CH9329_LINK_DOWN) {
            int64_t until = next_wake(dev);
            timeout = until <= now ? 0 : (int)((until - now + MS - 1) / MS);
        }
        struct pollfd fds[2] = {
            {.fd = dev->wake_fd, .events = POLLIN},
            {.fd = dev->status.link == CH9329_LINK_DOWN ? -1 : dev->fd, .events = POLLIN},
        };
        bool notify = dev->changed && dev->notify;
        dev->changed = false;
        pthread_mutex_unlock(&dev->lock);

        if (notify)
            dev->notify(dev->notify_ctx);
        poll(fds, 2, timeout);
        if (fds[0].revents & POLLIN) {
            uint64_t v;
            (void)!read(dev->wake_fd, &v, sizeof v);
        }
        uint8_t rx[256];
        ssize_t r = 0;
        int err = 0;
        if (fds[1].revents & POLLIN) {
            r = read(dev->fd, rx, sizeof rx);
            err = errno;
        }

        pthread_mutex_lock(&dev->lock);
        if (r > 0)
            ch9329_parser_feed(&dev->parser, rx, (size_t)r, on_frame, dev);
        else if (r < 0 && err != EAGAIN && err != EINTR)
            link_down(dev, err);
        else if (fds[1].revents & (POLLHUP | POLLERR | POLLNVAL))
            link_down(dev, EIO);
    }
    pthread_cond_broadcast(&dev->idle);
    pthread_mutex_unlock(&dev->lock);
    return nullptr;
}

// --- Public API --------------------------------------------------------------------------

ch9329 *ch9329_open(const ch9329_config *cfg) {
    int err;
    ch9329 *dev = calloc(1, sizeof *dev);
    if (!dev)
        return nullptr;
    bool fixed = cfg->baud != 0;
    probe_reset(dev, fixed ? cfg->baud : cfg->preferred_baud, fixed);
    dev->fd = serial_open(cfg->path, dev->rates[0]);
    if (dev->fd < 0)
        goto fail_free;
    dev->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (dev->wake_fd < 0)
        goto fail_fd;

    dev->addr = cfg->address;
    dev->baud = dev->rates[0];
    dev->notify = cfg->notify;
    dev->notify_ctx = cfg->notify_ctx;
    dev->want_switch = -1;
    dev->status.baud = dev->baud;
    dev->status.baud_fixed = fixed;
    dev->status.usb_switch = -1;
    dev->status.link = CH9329_LINK_NO_REPLY; // until GET_INFO is answered
    dev->status.variant = cfg->variant;
    dev->status.work_mode = -1;
    dev->mouse_mode = CH9329_MOUSE_ABS;

    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&dev->idle, &attr);
    pthread_condattr_destroy(&attr);
    pthread_mutex_init(&dev->lock, nullptr);

    err = pthread_create(&dev->thread, nullptr, io_thread, dev);
    if (err) {
        pthread_mutex_destroy(&dev->lock);
        pthread_cond_destroy(&dev->idle);
        close(dev->wake_fd);
        errno = err;
        goto fail_fd;
    }
    return dev;

fail_fd:
    err = errno;
    close(dev->fd);
    errno = err;
fail_free:
    free(dev);
    return nullptr;
}

void ch9329_close(ch9329 *dev) {
    if (!dev)
        return;
    ch9329_release_all(dev);

    pthread_mutex_lock(&dev->lock);
    int64_t until = now_ns() + CLOSE_DRAIN;
    struct timespec ts = {.tv_sec = until / (1000 * MS), .tv_nsec = until % (1000 * MS)};
    while (dev->status.link == CH9329_LINK_OK && (dev->count || dev->in_flight))
        if (pthread_cond_timedwait(&dev->idle, &dev->lock, &ts) == ETIMEDOUT)
            break;
    dev->stop = true;
    pthread_mutex_unlock(&dev->lock);
    wake(dev);
    pthread_join(dev->thread, nullptr);

    pthread_mutex_destroy(&dev->lock);
    pthread_cond_destroy(&dev->idle);
    close(dev->wake_fd);
    close(dev->fd);
    free(dev);
}

bool ch9329_release_all(ch9329 *dev) {
    pthread_mutex_lock(&dev->lock);
    dev->mods = 0;
    memset(dev->held, 0, sizeof dev->held);
    dev->nheld = 0;
    report r;
    keyboard_report(dev, &r);
    enqueue(dev, &r); // always, in case the target holds something we don't know about
    if (dev->consumer) {
        dev->consumer = 0;
        enqueue(dev, &(report){.kind = REPORT_CONSUMER});
    }
    if (dev->system) {
        dev->system = 0;
        enqueue(dev, &(report){.kind = REPORT_SYSTEM});
    }
    if (dev->buttons) {
        dev->buttons = 0;
        enqueue_mouse(dev, false, dev->mouse_mode == CH9329_MOUSE_ABS ? dev->abs_x : 0,
                      dev->mouse_mode == CH9329_MOUSE_ABS ? dev->abs_y : 0, 0);
    }
    bool ok = dev->status.link == CH9329_LINK_OK;
    pthread_mutex_unlock(&dev->lock);
    return ok;
}

void ch9329_key(ch9329 *dev, uint8_t usage, bool down) {
    if (usage < 0x04)
        return; // "no key" and the error codes
    pthread_mutex_lock(&dev->lock);
    bool changed;
    if (usage >= 0xE0 && usage <= 0xE7) {
        ch9329_mod bit = 1 << (usage - 0xE0);
        changed = !(dev->mods & bit) == down;
        dev->mods = down ? dev->mods | bit : dev->mods & ~bit;
    } else {
        uint8_t *byte = &dev->held[usage / 8], bit = (uint8_t)(1 << usage % 8);
        changed = !(*byte & bit) == down;
        if (changed) {
            *byte ^= bit;
            dev->nheld += down ? 1 : -1;
        }
    }
    if (changed) {
        report r;
        keyboard_report(dev, &r);
        enqueue(dev, &r);
        // Num Lock, Caps Lock, Scroll Lock: read the target's new LED state soon.
        if (usage == 0x53 || usage == 0x39 || usage == 0x47) {
            int64_t soon = now_ns() + LED_DELAY;
            if (soon < dev->next_info)
                dev->next_info = soon;
        }
    }
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_tap(ch9329 *dev, ch9329_mod mods, uint8_t usage) {
    pthread_mutex_lock(&dev->lock);
    report r;
    keyboard_report(dev, &r);
    report press = r;
    press.keys[0] |= mods;
    // Into the first free slot; with all six in use, the key replaces the last one.
    int slot = 2;
    while (slot < 7 && press.keys[slot])
        slot++;
    press.keys[slot] = usage;
    enqueue(dev, &press);
    enqueue(dev, &r);
    pthread_mutex_unlock(&dev->lock);
}

int ch9329_pending(ch9329 *dev) {
    pthread_mutex_lock(&dev->lock);
    int n = dev->count + (dev->in_flight ? 1 : 0);
    pthread_mutex_unlock(&dev->lock);
    return n;
}

void ch9329_usb_switch(ch9329 *dev, bool to_target) {
    pthread_mutex_lock(&dev->lock);
    dev->want_switch = to_target ? 1 : 0;
    pthread_mutex_unlock(&dev->lock);
    wake(dev);
}

void ch9329_consumer_key(ch9329 *dev, ch9329_consumer keys, bool down) {
    keys &= 0xFFFFFF; // the 24 bits of the report
    pthread_mutex_lock(&dev->lock);
    ch9329_consumer bits = down ? dev->consumer | keys : dev->consumer & ~keys;
    if (bits != dev->consumer) {
        dev->consumer = bits;
        dev->media_used = true;
        enqueue(dev, &(report){.kind = REPORT_CONSUMER, .bits = bits});
    }
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_system_key(ch9329 *dev, ch9329_system keys, bool down) {
    keys &= CH9329_SYSTEM_POWER | CH9329_SYSTEM_SLEEP | CH9329_SYSTEM_WAKE;
    pthread_mutex_lock(&dev->lock);
    ch9329_system bits = down ? dev->system | keys : dev->system & ~keys;
    if (bits != dev->system) {
        dev->system = bits;
        dev->media_used = true;
        enqueue(dev, &(report){.kind = REPORT_SYSTEM, .bits = bits});
    }
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_set_mouse_mode(ch9329 *dev, ch9329_mouse_mode mode) {
    pthread_mutex_lock(&dev->lock);
    if (mode != dev->mouse_mode) {
        if (dev->buttons) {
            dev->buttons = 0;
            bool abs = dev->mouse_mode == CH9329_MOUSE_ABS;
            enqueue_mouse(dev, false, abs ? dev->abs_x : 0, abs ? dev->abs_y : 0, 0);
        }
        dev->mouse_mode = mode;
    }
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_mouse_buttons(ch9329 *dev, ch9329_button buttons) {
    pthread_mutex_lock(&dev->lock);
    if (buttons != dev->buttons) {
        dev->buttons = buttons;
        bool abs = dev->mouse_mode == CH9329_MOUSE_ABS;
        enqueue_mouse(dev, false, abs ? dev->abs_x : 0, abs ? dev->abs_y : 0, 0);
    }
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_mouse_move_abs(ch9329 *dev, int x, int y) {
    x = clamp(x, 0, 4095);
    y = clamp(y, 0, 4095);
    pthread_mutex_lock(&dev->lock);
    if (dev->mouse_mode == CH9329_MOUSE_ABS && (!dev->abs_valid || x != dev->abs_x || y != dev->abs_y)) {
        dev->abs_x = x;
        dev->abs_y = y;
        dev->abs_valid = true;
        enqueue_mouse(dev, true, x, y, 0);
    }
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_mouse_move_rel(ch9329 *dev, int dx, int dy) {
    pthread_mutex_lock(&dev->lock);
    if (dev->mouse_mode == CH9329_MOUSE_REL && (dx || dy))
        enqueue_mouse(dev, true, dx, dy, 0);
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_mouse_wheel(ch9329 *dev, int steps) {
    pthread_mutex_lock(&dev->lock);
    if (steps && dev->mouse_mode == CH9329_MOUSE_REL)
        enqueue_mouse(dev, true, 0, 0, steps);
    else if (steps && dev->abs_valid) // an absolute report without a position would move the pointer
        enqueue_mouse(dev, true, dev->abs_x, dev->abs_y, steps);
    pthread_mutex_unlock(&dev->lock);
}

void ch9329_get_status(ch9329 *dev, ch9329_status *out) {
    pthread_mutex_lock(&dev->lock);
    *out = dev->status;
    pthread_mutex_unlock(&dev->lock);
}
