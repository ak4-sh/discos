#include "syscall.h"
#include "utils.h"
#include <stddef.h>
#include <stdint.h>

#define SYS_CONSOLE_WRITE 0
#define SYS_CONSOLE_READ 1
#define SYS_CONSOLE_ERR 2
#define SYS_KEYBR_GETCH 3
#define SYS_FS_CREAT 4
#define SYS_FS_MKDIR 5
#define SYS_FS_OPEN 6
#define SYS_FS_CLOSE 7
#define SYS_FS_READ 8
#define SYS_FS_WRITE 9
#define SYS_FS_LSEEK 10
#define SYS_FS_UNLINK 11
#define SYS_FS_READDIR 12
#define SYS_FS_CHMOD 13
#define SYS_THREAD_CREATE 14
#define SYS_THREAD_WAIT 15
#define SYS_THREAD_EXIT 16
#define SYS_CLS 17
#define SYS_REWIND_DIR 18

static char buf[300];

extern void user_thread_return(void);

static inline int syscall3(uint32_t number, uint32_t arg1, uint32_t arg2,
                           uint32_t arg3) {
  int result;

  __asm__ volatile("int $0x31"
                   : "=a"(result)
                   : "a"(number), "b"(arg1), "c"(arg2), "d"(arg3)
                   : "memory", "cc");

  return result;
}

int console_err(const char *b, uint32_t l) {
  return syscall3(SYS_CONSOLE_ERR, (uint32_t)(uintptr_t)b, l, 0);
}

int console_write(const char *b, uint32_t l) {
  return syscall3(SYS_CONSOLE_WRITE, (uint32_t)(uintptr_t)b, l, 0);
}

int console_putchar(char c) { return console_write(&c, 1); }

int keyboard_getchar(void) { return syscall3(SYS_KEYBR_GETCH, 0, 0, 0); }

int create(char *p) {
  return syscall3(SYS_FS_CREAT, (uint32_t)(uintptr_t)p, 0, 0);
}

int mkdir(char *p) {
  return syscall3(SYS_FS_MKDIR, (uint32_t)(uintptr_t)p, 0, 0);
}

int open(char *p) {
  return syscall3(SYS_FS_OPEN, (uint32_t)(uintptr_t)p, 0, 0);
}

int close(int fd) { return syscall3(SYS_FS_CLOSE, fd, 0, 0); }

int read(int fd, char *addr, int n) {
  return syscall3(SYS_FS_READ, fd, (uint32_t)(uintptr_t)addr, (uint32_t)n);
}

int write(int fd, char *addr, int n) {
  return syscall3(SYS_FS_WRITE, fd, (uint32_t)(uintptr_t)addr, (uint32_t)n);
}

int lseek(int fd, int offset) {
  return syscall3(SYS_FS_LSEEK, (uint32_t)fd, (uint32_t)offset, 0);
}

int unlink(char *p) {
  return syscall3(SYS_FS_UNLINK, (uint32_t)(uintptr_t)p, 0, 0);
}

int readdir(int fd, char *addr) {
  return syscall3(SYS_FS_READDIR, (uint32_t)fd, (uint32_t)(uintptr_t)addr, 0);
}

int chmod(char *p, bool read, bool write) {
  return syscall3(SYS_FS_CHMOD, (uint32_t)(uintptr_t)p, read, write);
}

int user_thread_wait(int thread_id) {
  return syscall3(SYS_THREAD_WAIT, thread_id, 0, 0);
}
int user_thread_create(void (*entry)(void *), void *arg) {
  return syscall3(SYS_THREAD_CREATE, (uint32_t)(uintptr_t)entry,
                  (uint32_t)(uintptr_t)arg,
                  (uint32_t)(uintptr_t)&user_thread_return);
}

_Noreturn void user_thread_exit(void) {
  syscall3(SYS_THREAD_EXIT, 0, 0, 0);
  for (;;)
    __asm__ volatile("pause");
}

void cls(void) { syscall3(SYS_CLS, 0, 0, 0); }

void ls(int fd) {
  uint8_t word_count = 0;
  char *msg;
  if (fd < 0)
    return;

  if (rewind_dir(fd) != 0) {
    msg = "failed to reset directory cursor back to the start of the file\n";
    console_write(msg, strnlen(msg));
    return;
  }

  for (;;) {
    int res = readdir(fd, buf);

    if (res == 0)
      break;

    if (res == -1) {
      msg = "failed to read directory entries\n";
      console_write(msg, strnlen(msg));
      return;
    }

    buf[14] = '\0';
    console_write(buf, strnlen(buf));
    console_putchar(' ');
    word_count++;
    if (word_count == 4) {
      console_putchar('\n');
      word_count = 0;
    }
  }
}

int rewind_dir(int fd) {
  if (fd < 0)
    return -1;

  return syscall3(SYS_REWIND_DIR, fd, 0, 0);
}
