#include "lib/syscall.h"
#include "test_file.h"

void user_main(void) {

  for (;;) {
    console_write("DISCOS> ", 8);
    for (;;) {
      int c = keyboard_getchar(); // Blocking syscall

      if (c >= 0)
        console_putchar((char)c);

      if (c == 't') {
        ramdisk_tests_start();
      }

      if (c == '\n')
        break;
    }
  }
}
