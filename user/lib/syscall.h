#ifndef USER_SYSCALL_H
#define USER_SYSCALL_H

#include <stdint.h>

int keyboard_getchar(void);
int console_putchar(char c);
int console_write(const char *buffer, uint32_t length);

#endif
