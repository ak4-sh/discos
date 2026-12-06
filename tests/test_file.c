/*
   COPYRIGHT RICH WEST, BOSTON UNIVERSITY

   The use of this file is permitted only for classroom purposes.
   Public distribution of this file, or its contents in part, is strictly
   forbidden. Violators will be subjected to forty two hours of listening
   to Vogon poetry!

   -- template test file for RAMDISK Filesystem Assignment.
   -- include a case for:
   -- two processes (LINUX) or threads in DISCOS
   -- largest number of files (should be 1024 max -- 1023 discounting "/")
   -- largest single file (start with direct blocks [2048 bytes max],
   then single-indirect [18432 bytes max] and finally double
   indirect [1067008 bytes max])
   -- creating and unlinking files to avoid memory leaks
   -- each file operation
   -- error checking on invalid inputs
*/

#include "test_file.h"
#include "arch/x86/interrupts.h"
#include "sched/scheduling.h"
#include "fs/syscalls.h"
#include "common/utils.h"
#include "memory/vmm.h"
#include <stddef.h>
#include <stdint.h>

#define PATH_CALL(name)                                                        \
  static int name(char *path) {                                                \
    uint32_t flags = irq_save();                                               \
    int result = sys_##name(path);                                             \
    irq_restore(flags);                                                        \
    return result;                                                             \
  }
PATH_CALL(creat)
PATH_CALL(mkdir)
PATH_CALL(open)
PATH_CALL(unlink)

#define FD_CALL(name)                                                          \
  static int name(int fd) {                                                    \
    int result = sys_##name(fd);                                               \
    return result;                                                             \
  }
FD_CALL(close)

#define BUFFER_CALL(name)                                                      \
  static int name(int fd, char *data, int n) {                                 \
    int result = sys_##name(fd, data, n);                                      \
    return result;                                                             \
  }
BUFFER_CALL(read)
BUFFER_CALL(write)

static int seek(int fd, int offset) {
  int result = sys_lseek(fd, offset);
  return result;
}

static int readdir(int fd, char *entry) {
  int result = sys_readdir(fd, entry);
  return result;
}

static int chmod(char *path, AccessMode mode) {
  int result = sys_chmod(path, mode);
  return result;
}

enum {
  MAX_FILES = 1023,
  BLOCK_SIZE = 256,
  DIRECT_SIZE = 2048,
  SINGLE_SIZE = 16384,
  DOUBLE_SIZE = 1048576,
  MAX_FILE_SIZE = DIRECT_SIZE + SINGLE_SIZE + DOUBLE_SIZE
};

/* Static storage keeps the large buffers off the one-page kernel stack. */
static char data1[DIRECT_SIZE];
static char data2[SINGLE_SIZE];
static char data3[DOUBLE_SIZE];
static char scratch[DOUBLE_SIZE];
static unsigned output_row;
static unsigned checks;

/* Mirror the VGA output to QEMU's debug console for reproducible headless runs.
 */
static void emit(const char *text) {
  print(text, 7);
  for (; *text; ++text)
    outb(0xe9, (uint8_t)*text);
}

static void number(unsigned value) {
  char digits[11];
  unsigned n = 0;
  do {
    digits[n++] = (char)('0' + value % 10);
    value /= 10;
  } while (value);
  while (n) {
    char character[2] = {digits[--n], 0};
    emit(character);
  }
}

static void line(const char *text) {
  uint32_t flags = irq_save();
  if (output_row == HEIGHT) {
    clear_screen();
    output_row = 0;
  }
  set_cursor(output_row++ * WIDTH);
  emit(text);
  emit("\n");
  screen_copy();
  irq_restore(flags);
}

static _Noreturn void finish(bool success) {
  __asm__ volatile("cli" ::: "memory");
  /* isa-debug-exit returns (value << 1) | 1 to the host. */
  outb(0xf4, success ? 0x10 : 0x11);
  for (;;)
    __asm__ volatile("hlt");
}

static void expect(int actual, int expected, const char *operation,
                   unsigned at) {
  uint32_t flags = irq_save();
  ++checks;
  if (actual != expected) {
    line("FAIL: filesystem assertion");
    emit(operation);
    emit(" at test_file.c:");
    number(at);
    emit(" expected ");
    if (expected < 0)
      emit("-");
    number(expected < 0 ? (unsigned)-expected : (unsigned)expected);
    emit(" actual ");
    if (actual < 0)
      emit("-");
    number(actual < 0 ? (unsigned)-actual : (unsigned)actual);
    emit("\n");
    screen_copy();
    finish(false);
  }
  irq_restore(flags);
}
#define EXPECT(actual, expected) expect((actual), (expected), #actual, __LINE__)

static void fill(char *data, size_t size, char value) {
  for (size_t i = 0; i < size; ++i)
    data[i] = value;
}

static void verify(const char *data, size_t size, char value) {
  for (size_t i = 0; i < size; ++i) {
    if (data[i] != value)
      expect((unsigned char)data[i], (unsigned char)value,
             "file byte comparison", __LINE__);
  }
  EXPECT(1, 1);
}

/* No sprintf: each caller owns its pathname, including both worker threads. */
static void pathname(char out[32], const char *prefix, unsigned index) {
  unsigned used = 0;
  while (*prefix)
    out[used++] = *prefix++;
  char reverse[10];
  unsigned count = 0;
  do {
    reverse[count++] = (char)('0' + index % 10);
    index /= 10;
  } while (index);
  while (count)
    out[used++] = reverse[--count];
  out[used] = 0;
}

static void maximum_files(void) {
  char path[32];
  for (unsigned i = 0; i < MAX_FILES; ++i) {
    pathname(path, "/file", i);
    EXPECT(creat(path), 0);
  }
  EXPECT(creat("/overflow"), -1);
  for (unsigned i = 0; i < MAX_FILES; ++i) {
    pathname(path, "/file", i);
    EXPECT(unlink(path), 0);
  }
  /* Reusing an inode after exhaustion must work. */
  EXPECT(creat("/reused"), 0);
  EXPECT(unlink("/reused"), 0);
  line("PASS TEST1: 1023 files, overflow rejected, deleted and reused");
}

static int largest_file(void) {
  fill(data1, sizeof(data1), '1');
  fill(data2, sizeof(data2), '2');
  fill(data3, sizeof(data3), '3');
  EXPECT(creat("/bigfile"), 0);
  int fd = open("/bigfile");
  EXPECT(fd >= 0, 1);
  EXPECT(write(fd, data1, sizeof(data1)), sizeof(data1));
  line("PASS TEST2a: 2048 bytes through direct blocks");
  EXPECT(write(fd, data2, sizeof(data2)), sizeof(data2));
  line("PASS TEST2b: 18432 bytes through single-indirect blocks");
  EXPECT(write(fd, data3, sizeof(data3)), sizeof(data3));
  EXPECT(seek(fd, MAX_FILE_SIZE), MAX_FILE_SIZE);
  EXPECT(write(fd, data1, 1), -1);
  line("PASS TEST2c: 1067008 bytes, double-indirect and size limit");
  return fd;
}

static void seek_and_read(int fd) {
  EXPECT(seek(fd, 0), 0);
  EXPECT(read(fd, scratch, sizeof(data1)), sizeof(data1));
  verify(scratch, sizeof(data1), '1');
  EXPECT(read(fd, scratch, sizeof(data2)), sizeof(data2));
  verify(scratch, sizeof(data2), '2');
  EXPECT(read(fd, scratch, sizeof(data3)), sizeof(data3));
  verify(scratch, sizeof(data3), '3');
  EXPECT(read(fd, scratch, 1), 0);
  /* Read across both pointer-level transitions. */
  EXPECT(seek(fd, DIRECT_SIZE - 1), DIRECT_SIZE - 1);
  EXPECT(read(fd, scratch, 2), 2);
  EXPECT(scratch[0], '1');
  EXPECT(scratch[1], '2');
  EXPECT(seek(fd, DIRECT_SIZE + SINGLE_SIZE - 1),
         DIRECT_SIZE + SINGLE_SIZE - 1);
  EXPECT(read(fd, scratch, 2), 2);
  EXPECT(scratch[0], '2');
  EXPECT(scratch[1], '3');
  EXPECT(close(fd), 0);
  EXPECT(unlink("/bigfile"), 0);
  line("PASS TEST3: every byte verified, boundary reads, EOF, close/unlink");
}

static bool entry_name(const char entry[16], const char *name) {
  for (unsigned i = 0; i < 14; ++i) {
    if (entry[i] != name[i])
      return false;
    if (!name[i])
      return true;
  }
  return true;
}

static void directories(void) {
  EXPECT(mkdir("/dir1"), 0);
  EXPECT(mkdir("/dir1/dir2"), 0);
  EXPECT(mkdir("/dir1/dir3"), 0);
  EXPECT(unlink("/dir1"), -1);
  int fd = open("/dir1");
  EXPECT(fd >= 0, 1);
  unsigned seen = 0;
  for (unsigned i = 0; i < 2; ++i) {
    char entry[16];
    EXPECT(readdir(fd, entry), 1);
    unsigned bit = entry_name(entry, "dir2")   ? 1
                   : entry_name(entry, "dir3") ? 2
                                               : 0;
    EXPECT(bit != 0 && (seen & bit) == 0, 1);
    seen |= bit;
    /* Bytes 14..15 are a binary uint16_t inode number, not ASCII for atoi. */
    uint16_t inode = (uint8_t)entry[14] | ((uint16_t)(uint8_t)entry[15] << 8);
    EXPECT(inode > 0 && inode < 1024, 1);
  }
  EXPECT(seen, 3);
  EXPECT(readdir(fd, scratch), 0);
  EXPECT(close(fd), 0);
  EXPECT(unlink("/dir1/dir2"), 0);
  EXPECT(unlink("/dir1/dir3"), 0);
  EXPECT(unlink("/dir1"), 0);
  line("PASS TEST4: nested directories, exact entries, binary inode, cleanup");
}

static volatile unsigned worker_ready[2];
static volatile unsigned worker_done[2];
static unsigned worker_id[2] = {0, 1};
static ThreadArgs_t worker_args[2] = {
    {.args = &worker_id[0], .priority = MEDIUM},
    {.args = &worker_id[1], .priority = MEDIUM},
};

static void worker(void *arg) {
  unsigned id = *(unsigned *)arg;
  char path[32];
  const char *prefix = id ? "/file_c_" : "/file_p_";
  char value = id ? 'C' : 'P';
  for (unsigned i = 0; i < 300; ++i) {
    pathname(path, prefix, i);
    EXPECT(creat(path), 0);
  }
  pathname(path, prefix, 0);
  int fd = open(path);
  EXPECT(fd, 3); /* Both threads independently own descriptor 3. */
  EXPECT(write(fd, &value, 1), 1);
  worker_ready[id] = 1;
  while (!worker_ready[1 - id])
    __asm__ volatile("pause");
  EXPECT(seek(fd, 0), 0);
  char got;
  EXPECT(read(fd, &got, 1), 1);
  EXPECT(got, value);
  /* Deliberately leave fd open: thread destruction must close it. */
  /* Publish completion without being preempted before thread_entry exits. */
  __asm__ volatile("cli" ::: "memory");
  worker_done[id] = 1;
}

static void two_threads(void) {
  uint32_t flags = irq_save();
  for (unsigned i = 0; i < 2; ++i) {
    EXPECT(thread_create(worker, &worker_args[i]) >= 0, 1);
  }
  irq_restore(flags);
  /* Unlink refuses open files, so unlink below checks exit FD cleanup.
   */
  while (!worker_done[0] || !worker_done[1])
    __asm__ volatile("pause");
  /* A timer interrupt reaps a terminated thread on a different stack. */
  uint64_t start = get_ticks();
  while (get_ticks() - start < 2)
    __asm__ volatile("pause");
  char path[32];
  for (unsigned id = 0; id < 2; ++id) {
    for (unsigned i = 0; i < 300; ++i) {
      pathname(path, id ? "/file_c_" : "/file_p_", i);
      EXPECT(unlink(path), 0);
    }
  }
  line("PASS TEST5: two threads x 300 files, private FDs, exit cleanup");
}

static void invalid_inputs(void) {
  EXPECT(open("/missing"), -1);
  EXPECT(creat("relative"), -1);
  EXPECT(creat("/missing/child"), -1);
  EXPECT(creat("/name-is-too-long"), -1);
  EXPECT(unlink("/"), -1);
  EXPECT(close(-1), -1);
  EXPECT(close(9999), -1);
  EXPECT(read(-1, scratch, 1), -1);
  EXPECT(write(-1, scratch, 1), -1);
  EXPECT(creat("/errors"), 0);
  EXPECT(creat("/errors"), -1);
  int fd = open("/errors");
  EXPECT(fd >= 0, 1);
  EXPECT(unlink("/errors"), -1);
  EXPECT(read(fd, scratch, -1), -1);
  EXPECT(write(fd, scratch, -1), -1);
  EXPECT(read(fd, NULL, 1), -1);
  EXPECT(write(fd, NULL, 1), -1);
  EXPECT(seek(fd, -1), -1);
  EXPECT(readdir(fd, scratch), -1);
  EXPECT(read(fd, scratch, 0), 0);
  EXPECT(write(fd, scratch, 0), 0);
  EXPECT(close(fd), 0);
  EXPECT(close(fd), -1);
  EXPECT(read(fd, scratch, 1), -1);
  EXPECT(chmod("/errors", ((AccessMode){.read = true, .write = true})), 0);
  EXPECT(chmod("/missing", ((AccessMode){0})), -1);
  EXPECT(unlink("/errors"), 0);
  line("PASS EXTRA: invalid inputs and chmod return values");
}

static void run_tests(void *arg) {
  (void)arg;
  line("MICROS RAMDISK TESTS (kernel threads, sys_* API)");
  maximum_files();
  int fd = largest_file();
  seek_and_read(fd);
  /* Repeat a maximum allocation after unlink to check large-block reuse. */
  fd = largest_file();
  seek_and_read(fd);
  directories();
  invalid_inputs();
  two_threads();
  line("ALL RAMDISK TESTS PASSED");
  emit("Assertions: ");
  number(checks);
  emit("\n");
  finish(true);
}

void ramdisk_tests_start(void) {
  static ThreadArgs_t args = {.priority = LOW};
  if (thread_create(run_tests, &args) < 0)
    fatal("failed to create ramdisk test thread");
}
