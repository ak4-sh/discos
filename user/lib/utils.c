#include "utils.h"
#include <stdint.h>

int memcmp(const void *dst, const void *src, size_t n) {
  const uint8_t *p = dst, *q = src;
  if (n == 0)
    return 0;

  __asm__ volatile("repe cmpsb" : "+S"(p), "+D"(q), "+c"(n) : : "memory", "cc");
  return (int)*(p - 1) - (int)*(q - 1);
}

size_t strnlen(const char *buf) {
  size_t len = 0;
  while (len < MAX_PATHNAME_LEN && buf[len] != '\0') {
    len++;
  }
  return len;
}
