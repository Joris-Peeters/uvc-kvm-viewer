#define _POSIX_C_SOURCE 200809L // clock_gettime, strdup
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void *check(void *p) {
    if (!p) {
        fputs("out of memory\n", stderr);
        abort();
    }
    return p;
}

void *xmalloc(size_t n) {
    return check(malloc(n ? n : 1));
}

void *xcalloc(size_t n, size_t size) {
    return check(calloc(n ? n : 1, size ? size : 1));
}

void *xrealloc(void *p, size_t n) {
    return check(realloc(p, n ? n : 1));
}

char *xstrdup(const char *s) {
    return check(strdup(s));
}

bool copy_str(char *dst, size_t n, const char *src) {
    size_t len = strlen(src);
    bool fits = len < n;
    if (!fits)
        len = n - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return fits;
}

int64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000 * MS_NS + ts.tv_nsec;
}
