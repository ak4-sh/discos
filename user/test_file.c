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
#include "lib/syscall.h"
#include "lib/utils.h"

/* Comment out a switch to skip that test. TEST3 uses the file from TEST2. */
#define TEST1
#define TEST2
#define TEST3
#define TEST4
#define TEST5
#define TEST_SINGLE_INDIRECT
#define TEST_DOUBLE_INDIRECT

/* Additional DISCOS regression checks beyond the instructor's five tests. */
#define TEST_EXTRA

#define PATH_PREFIX ""
#define PATH_SIZE (sizeof(PATH_PREFIX) + 80 - 1)
#define CREAT create
#define OPEN open
#define WRITE write
#define READ read
#define UNLINK unlink
#define MKDIR mkdir
#define READDIR readdir
#define CLOSE close
#define LSEEK lseek

#define MAX_FILES 1023
#define BLK_SZ 256
#define DIRECT 8
#define PTR_SZ 4
#define PTRS_PB (BLK_SZ / PTR_SZ)

/* The full buffers live in .bss, outside each thread's 16 KiB stack. */
static char data1[DIRECT * BLK_SZ];
static char data2[PTRS_PB * BLK_SZ];
static char data3[PTRS_PB * PTRS_PB * BLK_SZ];
static char addr[sizeof(data3) + 1];

static unsigned checks;
static volatile bool failed;

static void emit(const char *text) {
  if (failed)
    console_err(text, strnlen(text));
  else
    console_write(text, strnlen(text));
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
  emit(text);
  emit("\n");
}

static _Noreturn void finish(bool success) {
  if (!success) {
    failed = true;
    line("USER RAMDISK TESTS FAILED\n");
  }
  user_thread_exit();
}

static void expect(int actual, int expected, const char *operation,
                   unsigned at) {
  /* Workers may be preempted between assertions on this shared image. */
  __asm__ volatile("lock incl %0" : "+m"(checks) : : "cc");
  if (actual != expected) {
    failed = true;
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
    finish(false);
  }
}
#define EXPECT(actual, expected) expect((actual), (expected), #actual, __LINE__)

static void fill(char *data, size_t size, char value) {
  for (size_t i = 0; i < size; ++i)
    data[i] = value;
}

#if defined(TEST1) || defined(TEST5)
/* No sprintf: each caller owns its pathname, including both worker threads. */
static void pathname(char out[PATH_SIZE], const char *prefix, unsigned index) {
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
#endif

#ifdef TEST1
/* TEST 1: maximum file creation, including the expected failure at /file1023.
 */
static void maximum_files(void) {
  char path[PATH_SIZE];
  int fd = OPEN(PATH_PREFIX "/");
  EXPECT(fd >= 0, 1);
  int first = READDIR(fd, addr);
  EXPECT(CLOSE(fd), 0);
  if (first > 0) {
    line("TEST1 needs an empty RAM disk. Run ./test immediately after boot.");
    finish(false);
  }
  EXPECT(first, 0);

  for (unsigned i = 0; i < MAX_FILES + 1; ++i) {
    pathname(path, PATH_PREFIX "/file", i);
    EXPECT(CREAT(path), i == MAX_FILES ? -1 : 0);
  }
  for (unsigned i = 0; i < MAX_FILES; ++i) {
    pathname(path, PATH_PREFIX "/file", i);
    EXPECT(UNLINK(path), 0);
  }
#ifdef TEST_EXTRA
  EXPECT(CREAT("/reused"), 0);
  EXPECT(UNLINK("/reused"), 0);
#endif
  line("PASS TEST1: 1023 files created and deleted, /file1023 rejected");
}
#endif

#if defined(TEST2) || defined(TEST3)
/* TEST 2: fill all direct, then single- and double-indirect blocks. */
static int largest_file(bool report) {
  EXPECT(CREAT(PATH_PREFIX "/bigfile"), 0);
  int fd = OPEN(PATH_PREFIX "/bigfile");
  EXPECT(fd >= 0, 1);
  EXPECT(WRITE(fd, data1, sizeof(data1)), sizeof(data1));
  if (report)
    line("PASS TEST2 STAGE1: 2048 bytes through direct blocks");
#ifdef TEST_SINGLE_INDIRECT
  EXPECT(WRITE(fd, data2, sizeof(data2)), sizeof(data2));
  if (report)
    line("PASS TEST2 STAGE2: 18432 bytes through single-indirect blocks");
#ifdef TEST_DOUBLE_INDIRECT
  EXPECT(WRITE(fd, data3, sizeof(data3)), sizeof(data3));
  if (report)
    line("PASS TEST2 STAGE3: 1067008 bytes through double-indirect blocks");
#ifdef TEST_EXTRA
  const int limit = sizeof(data1) + sizeof(data2) + sizeof(data3);
  EXPECT(LSEEK(fd, limit), limit);
  EXPECT(WRITE(fd, data1, 1), -1);
#endif
#endif
#endif
  return fd;
}
#endif

#ifdef TEST3
/* VGA has 25 lines. Show a sample of the actual read and check every byte. */
static void read_stage(int fd, int size, char value, bool report) {
  EXPECT(READ(fd, addr, size), size);
  addr[size] = '\0';
  for (int i = 0; i < size; ++i) {
    if (addr[i] != value)
      expect((unsigned char)addr[i], value, "file byte comparison", __LINE__);
  }
  if (report) {
    emit("Data at addr: ");
    console_write(addr, 12);
    emit("... (");
    number(size);
    line(" bytes verified)");
  }
}

/* TEST 3: seek to the beginning, then read each stage in write order. */
static void seek_and_read(int fd, bool report) {
  EXPECT(LSEEK(fd, 0), 0);
  read_stage(fd, sizeof(data1), '1', report);
#ifdef TEST_SINGLE_INDIRECT
  read_stage(fd, sizeof(data2), '2', report);
#ifdef TEST_DOUBLE_INDIRECT
  read_stage(fd, sizeof(data3), '3', report);
#endif
#endif
  EXPECT(READ(fd, addr, 1), 0);
#if defined(TEST_EXTRA) && defined(TEST_SINGLE_INDIRECT)
  EXPECT(LSEEK(fd, sizeof(data1) - 1), sizeof(data1) - 1);
  EXPECT(READ(fd, addr, 2), 2);
  EXPECT(addr[0], '1');
  EXPECT(addr[1], '2');
#ifdef TEST_DOUBLE_INDIRECT
  const int boundary = sizeof(data1) + sizeof(data2);
  EXPECT(LSEEK(fd, boundary - 1), boundary - 1);
  EXPECT(READ(fd, addr, 2), 2);
  EXPECT(addr[0], '2');
  EXPECT(addr[1], '3');
#endif
#endif
  EXPECT(CLOSE(fd), 0);
  EXPECT(UNLINK(PATH_PREFIX "/bigfile"), 0);
  if (report)
    line("PASS TEST3: seek, read, EOF, close and unlink");
}
#endif

#ifdef TEST4
/* TEST 4: read the directory until READDIR returns zero. */
static void directories(void) {
  EXPECT(MKDIR(PATH_PREFIX "/dir1"), 0);
  EXPECT(MKDIR(PATH_PREFIX "/dir1/dir2"), 0);
  EXPECT(MKDIR(PATH_PREFIX "/dir1/dir3"), 0);
#ifdef TEST_EXTRA
  EXPECT(UNLINK(PATH_PREFIX "/dir1"), -1);
#endif
  int fd = OPEN(PATH_PREFIX "/dir1");
  EXPECT(fd >= 0, 1);
  unsigned seen = 0;
  int retval;
  while ((retval = READDIR(fd, addr)) != 0) {
    EXPECT(retval, 1);
    /* DISCOS stores a binary little-endian inode after the 14-byte name. */
    unsigned index_node_number = (uint8_t)addr[14] | ((uint8_t)addr[15] << 8);
    addr[14] = '\0';
    emit("Contents at addr: [");
    emit(addr);
    emit(",");
    number(index_node_number);
    line("]");
    EXPECT(index_node_number > 0 && index_node_number <= MAX_FILES, 1);
    unsigned bit = memcmp(addr, "dir2", sizeof("dir2")) == 0   ? 1
                   : memcmp(addr, "dir3", sizeof("dir3")) == 0 ? 2
                                                               : 0;
    EXPECT(bit != 0 && (seen & bit) == 0, 1);
    seen |= bit;
  }
  EXPECT(seen, 3);
  EXPECT(CLOSE(fd), 0);
#ifdef TEST_EXTRA
  EXPECT(UNLINK(PATH_PREFIX "/dir1/dir2"), 0);
  EXPECT(UNLINK(PATH_PREFIX "/dir1/dir3"), 0);
  EXPECT(UNLINK(PATH_PREFIX "/dir1"), 0);
#endif
  line("PASS TEST4: mkdir and readdir");
}
#endif

#ifdef TEST5
/* TEST 5: two user threads replace the parent and child of fork(). */
#ifdef TEST_EXTRA
static volatile bool worker_ready[2];
#endif
static const char *const prefixes[] = {PATH_PREFIX "/file_p_",
                                       PATH_PREFIX "/file_c_"};
static unsigned worker_id[2] = {0, 1};

static void worker(void *arg) {
  unsigned id = *(unsigned *)arg;
  char path[PATH_SIZE];
  const char *prefix = prefixes[id];
  for (unsigned i = 0; i < 300; ++i) {
    pathname(path, prefix, i);
    EXPECT(CREAT(path), 0);
  }
#ifdef TEST_EXTRA
  char value = id ? 'C' : 'P';
  pathname(path, prefix, 0);
  int fd = OPEN(path);
  EXPECT(fd, 3); /* Both threads independently own descriptor 3. */
  EXPECT(WRITE(fd, &value, 1), 1);
  __asm__ volatile("" ::: "memory");
  worker_ready[id] = true;
  while (!worker_ready[1 - id] && !failed)
    __asm__ volatile("pause");
  __asm__ volatile("" ::: "memory");
  EXPECT(LSEEK(fd, 0), 0);
  char got;
  EXPECT(READ(fd, &got, 1), 1);
  EXPECT(got, value);
#endif
  user_thread_exit();
}

static void two_threads(void) {
#ifdef TEST_EXTRA
  worker_ready[0] = worker_ready[1] = false;
#endif
  int workers[2];
  for (unsigned i = 0; i < 2; ++i) {
    workers[i] = user_thread_create(worker, &worker_id[i]);
    if (workers[i] < 0) {
      failed = true;
      if (i == 1)
        user_thread_wait(workers[0]);
      finish(false);
    }
  }
  for (unsigned i = 0; i < 2; ++i)
    EXPECT(user_thread_wait(workers[i]), 0);
  if (failed)
    user_thread_exit();

#ifdef TEST_EXTRA
  /* Unlink also verifies that exiting workers released their descriptors. */
  char path[PATH_SIZE];
  for (unsigned id = 0; id < 2; ++id) {
    for (unsigned i = 0; i < 300; ++i) {
      pathname(path, prefixes[id], i);
      EXPECT(UNLINK(path), 0);
    }
  }
#endif
  line("PASS TEST5: two user threads created 300 files each");
}
#endif

#ifdef TEST_EXTRA
static void permissions(void) {
  EXPECT(create("/perms"), 0);
  int fd = open("/perms");
  EXPECT(fd >= 0, 1);

  /* Mode changes apply to the open descriptor without moving its cursor. */
  EXPECT(chmod("/perms", false, true), 0);
  EXPECT(write(fd, "A", 1), 1);
  EXPECT(lseek(fd, 0), 0);
  EXPECT(read(fd, addr, 1), -1);
  EXPECT(chmod("/perms", true, false), 0);
  EXPECT(write(fd, "B", 1), -1);
  EXPECT(read(fd, addr, 1), 1);
  EXPECT(addr[0], 'A');

  EXPECT(chmod("/perms", false, false), 0);
  EXPECT(read(fd, addr, 1), -1);
  EXPECT(write(fd, "B", 1), -1);
  EXPECT(read(fd, addr, 0), -1);
  EXPECT(write(fd, "B", 0), -1);
  EXPECT(chmod("/perms", true, true), 0);
  EXPECT(write(fd, "B", 1), 1);
  EXPECT(lseek(fd, 0), 0);
  EXPECT(read(fd, addr, 2), 2);
  EXPECT(addr[0], 'A');
  EXPECT(addr[1], 'B');
  EXPECT(close(fd), 0);
  EXPECT(unlink("/perms"), 0);
  line("PASS EXTRA: chmod enforces read and write access on open files");
}

static void invalid_inputs(void) {
  EXPECT(open("/missing"), -1);
  EXPECT(create("relative"), -1);
  EXPECT(create("/missing/child"), -1);
  EXPECT(create("/name-is-too-long"), -1);
  EXPECT(unlink("/"), -1);
  EXPECT(close(-1), -1);
  EXPECT(close(9999), -1);
  EXPECT(read(-1, addr, 1), -1);
  EXPECT(write(-1, addr, 1), -1);
  EXPECT(create("/errors"), 0);
  EXPECT(create("/errors"), -1);
  int fd = open("/errors");
  EXPECT(fd >= 0, 1);
  EXPECT(unlink("/errors"), -1);
  EXPECT(read(fd, addr, -1), -1);
  EXPECT(write(fd, addr, -1), -1);
  EXPECT(read(fd, NULL, 1), -1);
  EXPECT(write(fd, NULL, 1), -1);
  EXPECT(lseek(fd, -1), -1);
  EXPECT(readdir(fd, addr), -1);
  EXPECT(read(fd, addr, 0), 0);
  EXPECT(write(fd, addr, 0), 0);
  EXPECT(close(fd), 0);
  EXPECT(close(fd), -1);
  EXPECT(read(fd, addr, 1), -1);
  EXPECT(chmod("/errors", true, true), 0);
  EXPECT(chmod("/missing", false, false), -1);
  EXPECT(unlink("/errors"), 0);
  line("PASS EXTRA: invalid inputs and chmod return values");
}
#endif

void ramdisk_tests_start(void) {
  cls();
  checks = 0;
  failed = false;
  line("MICROS RAMDISK TESTS (DISCOS userspace)");
  fill(data1, sizeof(data1), '1');
  fill(data2, sizeof(data2), '2');
  fill(data3, sizeof(data3), '3');

#ifdef TEST1
  maximum_files();
#endif
#if defined(TEST2) || defined(TEST3)
  /* If only TEST3 is selected, still prepare its input file. */
#ifdef TEST2
  int fd = largest_file(true);
#else
  int fd = largest_file(false);
#endif
#ifdef TEST3
  seek_and_read(fd, true);
#else
  EXPECT(CLOSE(fd), 0);
  EXPECT(UNLINK(PATH_PREFIX "/bigfile"), 0);
#endif
#endif
#ifdef TEST4
  directories();
#endif
#ifdef TEST5
  two_threads();
#endif

#ifdef TEST_EXTRA
#if defined(TEST2) && defined(TEST3)
  /* Reallocate the entire file after unlink to check block reuse. */
  seek_and_read(largest_file(false), false);
  line("PASS EXTRA: large file reallocation and readback");
#endif
  invalid_inputs();
  permissions();
#endif
  emit("Assertions: ");
  number(checks);
  emit("\n");
  line("Congratulations, you have passed all tests!!");
  finish(true);
}
