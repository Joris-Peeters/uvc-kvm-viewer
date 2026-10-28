#define _GNU_SOURCE // eventfd
#include "devscan.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "util.h"

#define V4L_DIR "/dev/v4l/by-id"
#define SERIAL_DIR "/dev/serial/by-id"
#define DEBOUNCE_MS 300

// --- sysfs -------------------------------------------------------------------------------

// dir/name into out. Returns false if it does not fit.
static bool path_join(char *out, size_t n, const char *dir, const char *name) {
    int r = snprintf(out, n, "%s/%s", dir, name);
    return r >= 0 && (size_t)r < n;
}

// Reads a one-line sysfs attribute without its newline. Returns false if it does not exist.
static bool read_attr(const char *dir, const char *name, char *buf, size_t n) {
    char path[PATH_MAX];
    if (!path_join(path, sizeof path, dir, name))
        return false;
    FILE *f = fopen(path, "re");
    if (!f)
        return false;
    bool ok = fgets(buf, (int)n, f) != nullptr;
    fclose(f);
    if (ok)
        buf[strcspn(buf, "\n")] = '\0';
    return ok;
}

// Walks up from a device's sysfs directory to the USB device it belongs to: the first
// ancestor with an idVendor attribute.
static bool find_usb_dir(const char *sysdev, char *out, size_t n) {
    char path[PATH_MAX];
    if (!realpath(sysdev, path))
        return false;
    char attr[16];
    while (strlen(path) > strlen("/sys/devices")) {
        if (read_attr(path, "idVendor", attr, sizeof attr))
            return copy_str(out, n, path);
        *strrchr(path, '/') = '\0';
    }
    return false;
}

static void read_usb_info(const char *usb_dir, char *usb_id, size_t id_len, char *name, size_t name_len,
                          int *speed) {
    char vid[8] = "", pid[8] = "", buf[32];
    if (read_attr(usb_dir, "idVendor", vid, sizeof vid) && read_attr(usb_dir, "idProduct", pid, sizeof pid))
        snprintf(usb_id, id_len, "%s:%s", vid, pid);
    read_attr(usb_dir, "product", name, name_len);
    if (speed && read_attr(usb_dir, "speed", buf, sizeof buf))
        *speed = atoi(buf);
}

// The ALSA card id of the audio interface of this USB device: <usb>/<interface>/sound/cardN/id.
static void find_alsa(const char *usb_dir, char *out, size_t n) {
    DIR *d = opendir(usb_dir);
    if (!d)
        return;
    struct dirent *e;
    while (!*out && (e = readdir(d))) {
        if (!strchr(e->d_name, ':'))
            continue; // interfaces are named like 1-2:1.0
        char intf[PATH_MAX], sound[PATH_MAX];
        if (!path_join(intf, sizeof intf, usb_dir, e->d_name) || !path_join(sound, sizeof sound, intf, "sound"))
            continue;
        DIR *sd = opendir(sound);
        if (!sd)
            continue;
        struct dirent *c;
        while ((c = readdir(sd)))
            if (!strncmp(c->d_name, "card", 4)) {
                char card[PATH_MAX];
                if (path_join(card, sizeof card, sound, c->d_name) && read_attr(card, "id", out, n))
                    break;
            }
        closedir(sd);
    }
    closedir(d);
}

// --- V4L2 --------------------------------------------------------------------------------

static int xioctl(int fd, unsigned long req, void *arg) {
    int r;
    do
        r = ioctl(fd, req, arg);
    while (r < 0 && errno == EINTR);
    return r;
}

static void add_mode(format_caps *caps, uint32_t fourcc, int w, int h, int fd) {
    if (caps->count == FORMAT_MAX_MODES)
        return;
    format_mode *m = &caps->modes[caps->count];
    *m = (format_mode){.fourcc = fourcc, .width = w, .height = h};
    struct v4l2_frmivalenum iv = {.pixel_format = fourcc, .width = (uint32_t)w, .height = (uint32_t)h};
    for (iv.index = 0; m->nrates < FORMAT_MAX_RATES && xioctl(fd, VIDIOC_ENUM_FRAMEINTERVALS, &iv) == 0; iv.index++) {
        if (iv.type == V4L2_FRMIVAL_TYPE_DISCRETE) {
            m->rates[m->nrates++] = (format_interval){iv.discrete.numerator, iv.discrete.denominator};
        } else {
            // Stepwise or continuous: offer the fastest and the slowest.
            m->rates[m->nrates++] = (format_interval){iv.stepwise.min.numerator, iv.stepwise.min.denominator};
            if (m->nrates < FORMAT_MAX_RATES)
                m->rates[m->nrates++] = (format_interval){iv.stepwise.max.numerator, iv.stepwise.max.denominator};
            break;
        }
    }
    if (m->nrates)
        caps->count++;
}

static void read_caps(int fd, format_caps *caps) {
    struct v4l2_fmtdesc fd_desc = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    for (fd_desc.index = 0; xioctl(fd, VIDIOC_ENUM_FMT, &fd_desc) == 0; fd_desc.index++) {
        if (!format_supported(fd_desc.pixelformat))
            continue;
        struct v4l2_frmsizeenum fs = {.pixel_format = fd_desc.pixelformat};
        for (fs.index = 0; xioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fs) == 0; fs.index++) {
            if (fs.type == V4L2_FRMSIZE_TYPE_DISCRETE) {
                add_mode(caps, fd_desc.pixelformat, (int)fs.discrete.width, (int)fs.discrete.height, fd);
            } else {
                add_mode(caps, fd_desc.pixelformat, (int)fs.stepwise.max_width, (int)fs.stepwise.max_height, fd);
                break;
            }
        }
    }
}

// Fills in a card from its by-id link. Returns false for nodes that do not capture video.
static bool probe_card(const char *link, devscan_card *c) {
    char node[PATH_MAX];
    if (!realpath(link, node))
        return false;
    int fd = open(node, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    struct v4l2_capability cap;
    bool ok = xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0;
    uint32_t caps = ok ? (cap.capabilities & V4L2_CAP_DEVICE_CAPS ? cap.device_caps : cap.capabilities) : 0;
    if (!(caps & V4L2_CAP_VIDEO_CAPTURE) || !(caps & V4L2_CAP_STREAMING)) {
        close(fd);
        return false;
    }
    *c = (devscan_card){0};
    copy_str(c->path, sizeof c->path, link);
    copy_str(c->node, sizeof c->node, node);
    copy_str(c->name, sizeof c->name, (const char *)cap.card);
    c->caps = xcalloc(1, sizeof *c->caps);
    read_caps(fd, c->caps);
    close(fd);

    char sys[PATH_MAX];
    snprintf(sys, sizeof sys, "/sys/class/video4linux/%s/device", strrchr(node, '/') + 1);
    if (find_usb_dir(sys, c->usb_dir, sizeof c->usb_dir)) {
        read_usb_info(c->usb_dir, c->usb_id, sizeof c->usb_id, c->name, sizeof c->name, &c->speed_mbps);
        find_alsa(c->usb_dir, c->alsa_id, sizeof c->alsa_id);
    }
    return true;
}

static bool probe_port(const char *link, devscan_port *p) {
    char node[PATH_MAX];
    if (!realpath(link, node))
        return false;
    *p = (devscan_port){0};
    copy_str(p->path, sizeof p->path, link);
    copy_str(p->node, sizeof p->node, node);
    copy_str(p->name, sizeof p->name, strrchr(link, '/') + 1);
    char sys[PATH_MAX];
    snprintf(sys, sizeof sys, "/sys/class/tty/%s/device", strrchr(node, '/') + 1);
    if (find_usb_dir(sys, p->usb_dir, sizeof p->usb_dir))
        read_usb_info(p->usb_dir, p->usb_id, sizeof p->usb_id, p->name, sizeof p->name, nullptr);
    return true;
}

// --- Scan --------------------------------------------------------------------------------

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// The entries of a by-id directory as full paths, sorted. Returns the count.
static int list_dir(const char *dir, char ***out) {
    *out = nullptr;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        char path[PATH_MAX];
        if (!path_join(path, sizeof path, dir, e->d_name))
            continue;
        *out = xrealloc(*out, (size_t)(n + 1) * sizeof **out);
        (*out)[n++] = xstrdup(path);
    }
    closedir(d);
    qsort(*out, (size_t)n, sizeof **out, compare_names);
    return n;
}

void devscan_scan(devscan_result *out) {
    *out = (devscan_result){0};
    char **names;
    int n = list_dir(V4L_DIR, &names);
    for (int i = 0; i < n; i++) {
        devscan_card c;
        if (strlen(names[i]) < DEVSCAN_PATH_LEN && probe_card(names[i], &c)) {
            out->cards = xrealloc(out->cards, (size_t)(out->ncards + 1) * sizeof *out->cards);
            out->cards[out->ncards++] = c;
        }
        free(names[i]);
    }
    free(names);

    n = list_dir(SERIAL_DIR, &names);
    for (int i = 0; i < n; i++) {
        devscan_port p;
        if (strlen(names[i]) < DEVSCAN_PATH_LEN && probe_port(names[i], &p)) {
            out->ports = xrealloc(out->ports, (size_t)(out->nports + 1) * sizeof *out->ports);
            out->ports[out->nports++] = p;
        }
        free(names[i]);
    }
    free(names);
}

void devscan_free(devscan_result *r) {
    for (int i = 0; i < r->ncards; i++)
        free(r->cards[i].caps);
    free(r->cards);
    free(r->ports);
    *r = (devscan_result){0};
}

int devscan_find_card(const devscan_result *r, const char *path) {
    for (int i = 0; i < r->ncards; i++)
        if (!strcmp(r->cards[i].path, path))
            return i;
    return -1;
}

int devscan_find_port(const devscan_result *r, const char *path) {
    for (int i = 0; i < r->nports; i++)
        if (!strcmp(r->ports[i].path, path))
            return i;
    return -1;
}

// The hub a USB device hangs off: its parent directory, unless that is a root hub (usbN),
// where everything plugged into the computer would match.
static bool parent_hub(const char *usb_dir, char *out, size_t n) {
    if (!*usb_dir || !copy_str(out, n, usb_dir))
        return false;
    char *slash = strrchr(out, '/');
    if (!slash)
        return false;
    *slash = '\0';
    const char *base = strrchr(out, '/');
    return base && strncmp(base + 1, "usb", 3) != 0;
}

// Whether two hubs are the SuperSpeed and High-Speed halves of one USB 3 hub.
static bool hubs_are_peers(const char *a, const char *b) {
    char pa[PATH_MAX], pb[PATH_MAX], link[PATH_MAX];
    if (!path_join(link, sizeof link, a, "port/peer") || !realpath(link, pa))
        return false;
    if (!path_join(link, sizeof link, b, "port") || !realpath(link, pb))
        return false;
    return !strcmp(pa, pb);
}

int devscan_pair(const devscan_result *r, int card) {
    char hub[PATH_MAX], other[PATH_MAX];
    if (card < 0 || card >= r->ncards || !parent_hub(r->cards[card].usb_dir, hub, sizeof hub))
        return -1;
    for (int i = 0; i < r->nports; i++)
        if (parent_hub(r->ports[i].usb_dir, other, sizeof other) && !strcmp(hub, other))
            return i;
    for (int i = 0; i < r->nports; i++)
        if (parent_hub(r->ports[i].usb_dir, other, sizeof other) && hubs_are_peers(hub, other))
            return i;
    return -1;
}

// --- Hotplug -----------------------------------------------------------------------------

struct devscan_watch {
    int ifd, wake_fd;
    int dev_wd; // the watch on /dev
    pthread_t thread;
    void (*notify)(void *ctx);
    void *ctx;
};

// Watching a directory twice returns the same watch, so this can run after every event to
// pick up directories that were created since.
static int add_watches(int ifd) {
    uint32_t dir_mask = IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM | IN_ONLYDIR;
    int dev_wd = inotify_add_watch(ifd, "/dev", IN_CREATE | IN_MOVED_TO | IN_ONLYDIR);
    inotify_add_watch(ifd, "/dev/v4l", dir_mask);
    inotify_add_watch(ifd, "/dev/serial", dir_mask);
    inotify_add_watch(ifd, V4L_DIR, dir_mask);
    inotify_add_watch(ifd, SERIAL_DIR, dir_mask);
    return dev_wd;
}

// Reads pending events. Returns true if one of them is about the by-id directories.
static bool read_events(const devscan_watch *w) {
    alignas(struct inotify_event) char buf[4096];
    bool relevant = false;
    ssize_t n;
    while ((n = read(w->ifd, buf, sizeof buf)) > 0) {
        for (char *p = buf; p < buf + n;) {
            struct inotify_event *e = (struct inotify_event *)p;
            // /dev itself sees every device node; only v4l and serial matter there.
            if (e->wd != w->dev_wd || (e->len && (!strcmp(e->name, "v4l") || !strcmp(e->name, "serial"))))
                relevant = true;
            p += sizeof *e + e->len;
        }
    }
    return relevant;
}

static void *watch_thread(void *arg) {
    devscan_watch *w = arg;
    bool pending = false;
    for (;;) {
        struct pollfd fds[2] = {{.fd = w->wake_fd, .events = POLLIN}, {.fd = w->ifd, .events = POLLIN}};
        int r = poll(fds, 2, pending ? DEBOUNCE_MS : -1);
        if (r < 0 && errno != EINTR)
            break;
        if (fds[0].revents)
            break;
        if (fds[1].revents & POLLIN) {
            if (read_events(w)) {
                add_watches(w->ifd);
                pending = true;
            }
        } else if (r == 0 && pending) {
            pending = false;
            w->notify(w->ctx);
        }
    }
    return nullptr;
}

devscan_watch *devscan_watch_start(void (*notify)(void *ctx), void *ctx) {
    devscan_watch *w = xcalloc(1, sizeof *w);
    w->notify = notify;
    w->ctx = ctx;
    w->ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    w->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (w->ifd < 0 || w->wake_fd < 0)
        goto fail;
    w->dev_wd = add_watches(w->ifd);
    if (pthread_create(&w->thread, nullptr, watch_thread, w) != 0)
        goto fail;
    return w;

fail:
    if (w->ifd >= 0)
        close(w->ifd);
    if (w->wake_fd >= 0)
        close(w->wake_fd);
    free(w);
    return nullptr;
}

void devscan_watch_stop(devscan_watch *w) {
    if (!w)
        return;
    uint64_t one = 1;
    (void)!write(w->wake_fd, &one, sizeof one);
    pthread_join(w->thread, nullptr);
    close(w->ifd);
    close(w->wake_fd);
    free(w);
}
