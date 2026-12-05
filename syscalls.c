#include "filesystem.h"
#include "kernel_allocator.h"
#include "scheduling.h"
#include "threading.h"
#include "utils.h"
#include "vmm.h"
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int sys_open(char *p) {
  Thread *t = get_curr_running_thread();
  if (t == NULL)
    return -1;

  FdTable *fdt = t->fdt;

  int open_file_idx = rd_open(p);
  if (open_file_idx == -1)
    return -1;
  FileDescriptor fd;

  if (alloc_fd(fdt, open_file_idx, &fd)) {
    if (rd_close(open_file_idx))
      fatal("failed to close file that was just opened");
    return -1;
  }

  return (int)fd;
}

int sys_creat(char *p) { return rd_creat(p); }

int sys_mkdir(char *p) { return rd_mkdir(p); }

int sys_close(int fd) {
  if (fd < 0)
    return -1;

  Thread *t = get_curr_running_thread();
  if (t == NULL)
    return -1;

  FdTable *fdt = t->fdt;
  if (fdt == NULL || (size_t)fd >= fdt->max_count)
    return -1;

  uint32_t file_idx = fdt->fds[fd];
  if (file_idx == FD_UNUSED || file_idx == FD_RESERVED)
    return -1;

  if (rd_close((int)file_idx) < 0)
    return -1;

  if (remove_fd(fdt, (FileDescriptor)fd))
    return -1;
  return 0;
}

int sys_read(int fd, char *addr, int n) {
  if (fd < 0)
    return -1;

  Thread *t = get_curr_running_thread();
  if (t == NULL)
    return -1;

  FdTable *fdt = t->fdt;

  if (fdt == NULL || (size_t)fd >= fdt->max_count)
    return -1;

  uint32_t file_idx = fdt->fds[fd];

  if (file_idx == FD_UNUSED || file_idx == FD_RESERVED)
    return -1;

  return rd_read((int)file_idx, addr, n);
}

int sys_write(int fd, char *addr, int n) {
  if (fd < 0)
    return -1;

  Thread *t = get_curr_running_thread();
  if (t == NULL)
    return -1;

  FdTable *fdt = t->fdt;

  if (fdt == NULL || (size_t)fd >= fdt->max_count)
    return -1;

  uint32_t file_idx = fdt->fds[fd];

  if (file_idx == FD_UNUSED || file_idx == FD_RESERVED)
    return -1;

  return rd_write((int)file_idx, addr, n);
}

int sys_lseek(int fd, int offset) {
  if (fd < 0)
    return -1;

  Thread *t = get_curr_running_thread();
  if (t == NULL)
    return -1;

  FdTable *fdt = t->fdt;

  if (fdt == NULL || (size_t)fd >= fdt->max_count)
    return -1;
  uint32_t file_idx = fdt->fds[fd];

  if (file_idx == FD_RESERVED || file_idx == FD_UNUSED)
    return -1;

  return rd_lseek((int)file_idx, offset);
}

int sys_unlink(char *p) { return rd_unlink(p); }

int sys_readdir(int fd, char *addr) {
  if (fd < 0)
    return -1;
  Thread *t = get_curr_running_thread();
  if (t == NULL)
    return -1;
  FdTable *fdt = t->fdt;
  if (fdt == NULL || (size_t)fd >= fdt->max_count)
    return -1;

  uint32_t file_idx = fdt->fds[fd];
  if (file_idx == FD_RESERVED || file_idx == FD_UNUSED)
    return -1;

  return rd_readdir((int)file_idx, addr);
}

int sys_chmod(char *p, AccessMode m) { return rd_chmod(p, m); }
