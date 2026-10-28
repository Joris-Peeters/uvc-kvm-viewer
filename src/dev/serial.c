#define _DEFAULT_SOURCE // cfmakeraw, CRTSCTS
#include "serial.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static speed_t baud_constant(int baud)
{
    switch (baud) {
    case 1200: return B1200;
    case 2400: return B2400;
    case 4800: return B4800;
    case 9600: return B9600;
    case 19200: return B19200;
    case 38400: return B38400;
    case 57600: return B57600;
    case 115200: return B115200;
    default: return B0;
    }
}

int serial_open(const char *path, int baud)
{
    speed_t speed = baud_constant(baud);
    if (speed == B0) {
        errno = EINVAL;
        return -1;
    }

    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;

    // Linux raises DTR and RTS on open. On Openterface Mini-KVMs DTR can reset the USB bus
    // and holding RTS restores factory settings, so drop both at once.
    int lines = TIOCM_DTR | TIOCM_RTS;
    ioctl(fd, TIOCMBIC, &lines); // fails harmlessly on ports without modem lines

    struct termios t;
    if (ioctl(fd, TIOCEXCL) < 0 || tcgetattr(fd, &t) < 0)
        goto fail;
    cfmakeraw(&t);
    t.c_cflag &= ~(CSTOPB | CRTSCTS);
    t.c_cflag |= CS8 | CLOCAL | CREAD;
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    if (cfsetspeed(&t, speed) < 0 || tcsetattr(fd, TCSANOW, &t) < 0)
        goto fail;
    tcflush(fd, TCIOFLUSH);
    return fd;

fail:
    int saved = errno;
    close(fd);
    errno = saved;
    return -1;
}

int serial_set_baud(int fd, int baud)
{
    speed_t speed = baud_constant(baud);
    if (speed == B0) {
        errno = EINVAL;
        return -1;
    }
    struct termios t;
    if (tcgetattr(fd, &t) < 0 || cfsetspeed(&t, speed) < 0 || tcsetattr(fd, TCSANOW, &t) < 0)
        return -1;
    tcflush(fd, TCIOFLUSH);
    return 0;
}
