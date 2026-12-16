#include "lib/ringbuffer.h"
#include "lib/syscall.h"
#include "lib/utils.h"
#include "test_file.h"
#include <limits.h>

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

static size_t build_path(char *path, const char *arg, size_t name_len) {
  size_t len = 0;
  if (*arg != '/')
    len = strnlen(cwd);
  bool separator = len && cwd[len - 1] != '/';
  if (len + separator + name_len > MAX_PATHNAME_LEN) {
    console_write("path too long\n", sizeof("path too long\n") - 1);
    return 0;
  }

  for (size_t i = 0; i < len; i++)
    path[i] = cwd[i];
  if (separator)
    path[len++] = '/';
  for (size_t i = 0; i < name_len; i++)
    path[len++] = arg[i];
  path[len] = '\0';
  return len;
}

static void shell_mkdir(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: mkdir <directory>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  if (name_len > 14) {
    console_err("pathname too long\n", sizeof("pathname too long\n") - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  if (!build_path(path, arg, name_len))
    return;

  if (mkdir(path) < 0)
    console_err("mkdir failed\n", sizeof("mkdir failed\n") - 1);
}

static bool append_line(char *path, char *line, int len) {
  int fd = open(path);
  if (fd < 0 && create(path) == 0)
    fd = open(path);
  if (fd < 0)
    return false;

  int written = 0;
  if (lseek(fd, INT_MAX) >= 0) {
    while (written < len) {
      int n = write(fd, line + written, len - written);
      if (n <= 0)
        break;
      written += n;
    }
  }

  int result = close(fd);
  return written == len && result == 0;
}

static void shell_echo(const char *arg) {
  const char *op = arg;
  while (*op && *op != '>')
    op++;

  size_t len = op - arg;
  if (!*op) {
    console_write(arg, len);
    console_putchar('\n');
    return;
  }

  static const char usage[] = "usage: echo [text] [>> file]\n";
  if (op[1] != '>') {
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  const char *filename = skip_spaces(op + 2);
  size_t name_len = 0;
  while (filename[name_len] && !is_space(filename[name_len]) &&
         filename[name_len] != '>')
    name_len++;
  if (!name_len || *skip_spaces(filename + name_len) ||
      filename[name_len - 1] == '/') {
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  if (!build_path(path, filename, name_len))
    return;

  while (len > 0 && is_space(arg[len - 1]))
    len--;
  char line[sizeof(user_buffer)];
  for (size_t i = 0; i < len; i++)
    line[i] = arg[i];
  line[len++] = '\n';

  if (!append_line(path, line, (int)len))
    console_err("echo failed\n", sizeof("echo failed\n") - 1);
}

static void shell_cat(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: cat <filename>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }
  char path[MAX_PATHNAME_LEN + 1];
  if (!build_path(path, arg, name_len))
    return;

  int fd = open(path);
  if (fd < 0) {
    console_err("invalid path\n", sizeof("invalid path\n") - 1);
    return;
  }

  char out_buf[128];
  int n;
  while ((n = read(fd, out_buf, sizeof(out_buf))) > 0)
    console_write(out_buf, n);

  if (n < 0)
    console_err("failed to read file\n", sizeof("failed to read file\n") - 1);

  if (close(fd) < 0)
    console_err("failed to close file\n", sizeof("failed to close file\n") - 1);
}

static void shell_touch(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: touch <filename>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  if (!build_path(path, arg, name_len))
    return;

  if (create(path) < 0)
    console_err("touch failed\n", sizeof("touch failed\n") - 1);
}

static void shell_cd(const char *arg) {
  size_t name_len = word_len(arg);
  if (name_len == 0 || *skip_spaces(arg + name_len)) {
    static const char usage[] = "usage: cd <directory>\n";
    console_write(usage, sizeof(usage) - 1);
    return;
  }

  char path[MAX_PATHNAME_LEN + 1];
  size_t len = build_path(path, arg, name_len);
  if (!len)
    return;

  int fd = open(path);

  if (fd < 0) {
    console_err("cd failed\n", sizeof("cd failed\n") - 1);
    return;
  }

  if (rewind_dir(fd) < 0) {
    close(fd);
    console_err("not a directory\n", sizeof("not a directory\n") - 1);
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
    console_err(msg, msg_len);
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

    if (cmd_len == sizeof("echo") - 1 && memcmp(cmd, "echo", cmd_len) == 0) {
      shell_echo(arg);
      continue;
    }

    if (cmd_len == sizeof("cat") - 1 && memcmp(cmd, "cat", cmd_len) == 0) {
      shell_cat(arg);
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
