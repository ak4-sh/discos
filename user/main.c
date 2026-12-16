#include "lib/ringbuffer.h"
#include "lib/syscall.h"
#include "lib/utils.h"
#include "test_file.h"

static char user_buffer[513];
static char cwd[MAX_PATHNAME_LEN + 1] = "/";
static int curr_dir_fd;

static bool is_space(char c) { return c == ' ' || c == '\t'; }

static const char *skip_spaces(const char *s) {
  while (is_space(*s))
    s++;
  return s;
}

static size_t word_len(const char *s) {
  size_t n = 0;
  while (s[n] && !is_space(s[n]))
    n++;
  return n;
}

static void shell_mkdir(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: mkdir <directory>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  size_t len = 0;
  if (*arg != '/') {
    while (cwd[len]) {
      path[len] = cwd[len];
      len++;
    }
    if (len && path[len - 1] != '/')
      path[len++] = '/';
  }

  if (len + name_len > MAX_PATHNAME_LEN) {
    console_write("path too long\n", sizeof("path too long\n") - 1);
    return;
  }
  for (size_t i = 0; i < name_len; i++)
    path[len++] = arg[i];
  path[len] = '\0';

  if (mkdir(path) < 0)
    console_write("mkdir failed\n", sizeof("mkdir failed\n") - 1);
}

static void shell_touch(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: touch <filename>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  size_t len = 0;
  if (*arg != '/') {
    while (cwd[len]) {
      path[len] = cwd[len];
      len++;
    }
    if (len && path[len - 1] != '/')
      path[len++] = '/';
  }

  if (len + name_len > MAX_PATHNAME_LEN) {
    console_write("path too long\n", sizeof("path too long\n") - 1);
    return;
  }
  for (size_t i = 0; i < name_len; i++)
    path[len++] = arg[i];
  path[len] = '\0';

  if (create(path) < 0)
    console_write("touch failed\n", sizeof("touch failed\n") - 1);
}

static void shell_cd(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: cd <directory>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  size_t len = 0;
  if (*arg != '/') {
    while (cwd[len]) {
      path[len] = cwd[len];
      len++;
    }
    if (len && path[len - 1] != '/')
      path[len++] = '/';
  }

  if (len + name_len > MAX_PATHNAME_LEN) {
    console_write("path too long\n", sizeof("path too long\n") - 1);
    return;
  }
  for (size_t i = 0; i < name_len; i++)
    path[len++] = arg[i];
  path[len] = '\0';

  int fd = open(path);

  if (fd < 0) {
    console_write("cd failed\n", sizeof("cd failed\n") - 1);
    return;
  }

  if (rewind_dir(fd) < 0) {
    close(fd);
    console_write("not a directory\n", sizeof("not a directory\n") - 1);
    return;
  }

  close(curr_dir_fd);
  curr_dir_fd = fd;

  for (size_t i = 0; i <= len; i++)
    cwd[i] = path[i];
}

static void run_tests(void *arg) {
  (void)arg;
  ramdisk_tests_start();
}

void user_main(void) {
  curr_dir_fd = open(cwd);
  if (curr_dir_fd < 0) {
    char *msg = "failed to open root dir";
    size_t msg_len = sizeof(*msg);
    console_write(msg, msg_len);
  }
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

    const char *cmd = skip_spaces(user_buffer);
    size_t cmd_len = word_len(cmd);
    const char *arg = skip_spaces(cmd + cmd_len);

    if (cmd_len == sizeof("mkdir") - 1 && memcmp(cmd, "mkdir", cmd_len) == 0) {
      shell_mkdir(arg);
      continue;
    }

    if (cmd_len == sizeof("cd") - 1 && memcmp(cmd, "cd", cmd_len) == 0) {
      shell_cd(arg);
      continue;
    }

    if (cmd_len == sizeof("touch") - 1 && memcmp(cmd, "touch", cmd_len) == 0) {
      shell_touch(arg);
      continue;
    }

    if (*arg)
      continue;

    if (cmd_len == sizeof("./test") - 1 &&
        memcmp(cmd, "./test", cmd_len) == 0) {
      int tid = user_thread_create(run_tests, NULL);

      if (tid >= 0)
        user_thread_wait(tid);
    }

    if (cmd_len == sizeof("clear") - 1 && memcmp(cmd, "clear", cmd_len) == 0)
      cls();

    if (cmd_len == sizeof("pwd") - 1 && memcmp(cmd, "pwd", cmd_len) == 0) {
      console_write(cwd, strnlen(cwd));
      console_putchar('\n');
    }

    if (cmd_len == sizeof("ls") - 1 && memcmp(cmd, "ls", cmd_len) == 0) {
      ls(curr_dir_fd);
      console_putchar('\n');
    }
  }
}
