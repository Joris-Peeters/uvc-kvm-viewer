// Small helpers shared by every layer. No dependencies beyond libc.
#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <stdint.h>

#define MS_NS 1000000LL // one millisecond in ns
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

// Allocation that never returns nullptr: running out of memory aborts.
void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);

// Copies src into dst of size n, always terminated. Returns false if it was truncated.
bool copy_str(char *dst, size_t n, const char *src);

// CLOCK_MONOTONIC in ns.
int64_t now_ns(void);

#endif
