#include "lib/ringbuffer.h"
#include "lib/syscall.h"
#include "test_file.h"

static char user_buffer[513];

static inline int memcmp(const void *dst, const void *src, size_t n) {
  const uint8_t *p = dst, *q = src;
  if (n == 0)
    return 0;

  __asm__ volatile("repe cmpsb" : "+S"(p), "+D"(q), "+c"(n) : : "memory", "cc");
  return (int)*(p - 1) - (int)*(q - 1);
}

static void run_tests(void *arg) {
  (void)arg;
  ramdisk_tests_start();
}

void user_main(void) {

  for (;;) {
    size_t len = 0;
    console_write("DISCOS> ", 8);
    for (;;) {
      int c = keyboard_getchar(); // Blocking syscall

      if (c < 0)
        continue;

      if (c == '\n') {
        console_putchar('\n');
        break;
      }

      if (c == '\b') {
        if (len > 0) {
          len--;
          console_putchar('\b');
        }
        continue;
      }

      if (len < sizeof(user_buffer) - 1) {
        user_buffer[len++] = (char)c;
        console_putchar((char)c);
      }
    }
    user_buffer[len] = '\0';

    if (len == sizeof("./test") - 1 &&
        memcmp(user_buffer, "./test", len) == 0) {
      int tid = user_thread_create(run_tests, NULL);

      if (tid >= 0)
        user_thread_wait(tid);
    }

    if (len == sizeof("clear") - 1 && memcmp(user_buffer, "clear", len) == 0)
      cls();
  }
}
