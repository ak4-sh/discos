#ifndef UTILS_H
#define UTILS_H
#include <stddef.h>

#define MAX_PATHNAME_LEN 300

size_t strnlen(const char *buf);
int memcmp(const void *dst, const void *src, size_t n);

#endif
