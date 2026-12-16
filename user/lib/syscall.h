#ifndef USER_SYSCALL_H
#define USER_SYSCALL_H

#include <stdbool.h>
#include <stdint.h>

int keyboard_getchar(void);
int console_putchar(char c);
int console_write(const char *buffer, uint32_t length);
int create(char *p);
int mkdir(char *p);
int open(char *p);
int close(int fd);
int read(int fd, char *addr, int n);
int write(int fd, char *addr, int n);
int lseek(int fd, int offset);
int unlink(char *p);
int readdir(int fd, char *addr);
int chmod(char *p, bool read, bool write);
int user_thread_wait(int thread_id);
int user_thread_create(void (*entry)(void *), void *arg);
_Noreturn void user_thread_exit(void);
void cls(void);
void ls(int fd);
int rewind_dir(int fd);
int console_err(const char *b, uint32_t l);
#endif
