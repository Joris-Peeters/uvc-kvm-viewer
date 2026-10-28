// Raw serial port setup.
#ifndef SERIAL_H
#define SERIAL_H

// Opens path as a raw, non-blocking 8N1 serial port with no flow control, in exclusive mode,
// with DTR and RTS cleared. baud must be a standard rate from 1200 to 115200. Returns the fd,
// or -1 with errno set.
int serial_open(const char *path, int baud);

// Changes the rate of an open port and drops any data in flight. Returns 0, or -1 with errno set.
int serial_set_baud(int fd, int baud);

#endif
