// Finds capture cards and serial ports through their stable /dev/…/by-id paths, reads what
// they are from V4L2 and sysfs, pairs a card with the serial port of the same device, and
// watches the by-id directories for hotplug.
#ifndef DEVSCAN_H
#define DEVSCAN_H

#include "format.h"

#define DEVSCAN_PATH_LEN 256

typedef struct {
    char path[DEVSCAN_PATH_LEN];     // /dev/v4l/by-id/…
    char node[64];                   // /dev/videoN
    char name[128];                  // USB product name, or the V4L2 card name
    char usb_id[16];                 // "345f:2130", "" if not a USB device
    int speed_mbps;                  // USB link speed, 0 if unknown
    char usb_dir[DEVSCAN_PATH_LEN];  // sysfs directory of the USB device
    char alsa_id[32];                // ALSA card id of its audio interface, "" if none
    format_caps *caps;
} devscan_card;

typedef struct {
    char path[DEVSCAN_PATH_LEN]; // /dev/serial/by-id/…
    char node[64];               // /dev/ttyUSBN
    char name[128];              // USB product name
    char usb_id[16];
    char usb_dir[DEVSCAN_PATH_LEN];
} devscan_port;

typedef struct {
    devscan_card *cards;
    int ncards;
    devscan_port *ports;
    int nports;
} devscan_result;

// Lists every capture card (nodes with video capture; metadata nodes are skipped) and every
// serial port, sorted by path.
void devscan_scan(devscan_result *out);
void devscan_free(devscan_result *r);

int devscan_find_card(const devscan_result *r, const char *path);
int devscan_find_port(const devscan_result *r, const char *path);

// The serial port behind the same USB hub as this card, or -1. All-in-one devices have both
// behind an internal hub; on USB 3 the two halves of that hub are peers.
int devscan_pair(const devscan_result *r, int card);

// The hotplug watcher: a thread that calls notify, about 300 ms after the last change to the
// by-id directories. The caller then scans again.
typedef struct devscan_watch devscan_watch;

devscan_watch *devscan_watch_start(void (*notify)(void *ctx), void *ctx);
void devscan_watch_stop(devscan_watch *w);

#endif
