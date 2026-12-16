#include "common/utils.h"
#include "filesystem.h"
#include "memory/kernel_allocator.h"
#include "memory/vmm.h"
#include "sched/scheduling.h"
#include "sched/threading.h"
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int sys_open(char *p) {
  uint32_t f = irq_save();
  Thread *t = get_curr_running_thread();
  if (t == NULL) {

    irq_restore(f);
    return -1;
  }

  FdTable *fdt = t->fdt;

  int open_file_idx = rd_open(p);
  if (open_file_idx == -1) {

    irq_restore(f);
    return -1;
  }
  FileDescriptor fd;

  if (alloc_fd(fdt, open_file_idx, &fd)) {
    if (rd_close(open_file_idx))
      fatal("failed to close file that was just opened");
    irq_restore(f);
    return -1;
  }

  irq_restore(f);
  return (int)fd;
}

int sys_creat(char *p) {
  uint32_t f = irq_save();
  int ret = rd_creat(p);
  irq_restore(f);
  return ret;
}

int sys_mkdir(char *p) {
  uint32_t f = irq_save();
  int ret = rd_mkdir(p);
  irq_restore(f);
  return ret;
}

int sys_close(int fd) {
  uint32_t f = irq_save();
  if (fd < 0) {

    irq_restore(f);
    return -1;
  }

  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }

  FdTable *fdt = t->fdt;
  if (fdt == NULL || (size_t)fd >= fdt->max_count) {
    irq_restore(f);
    return -1;
  }

  uint32_t file_idx = fdt->fds[fd];
  if (file_idx == FD_UNUSED || file_idx == FD_RESERVED) {
    irq_restore(f);
    return -1;
  }

  if (rd_close((int)file_idx) < 0) {
    irq_restore(f);
    return -1;
  }

  if (remove_fd(fdt, (FileDescriptor)fd)) {
    irq_restore(f);
    return -1;
  }
  irq_restore(f);
  return 0;
}

int sys_read(int fd, char *addr, int n) {
  uint32_t f = irq_save();
  if (fd < 0) {
    irq_restore(f);
    return -1;
  }

  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }

  FdTable *fdt = t->fdt;

  if (fdt == NULL || (size_t)fd >= fdt->max_count) {
    irq_restore(f);
    return -1;
  }

  uint32_t file_idx = fdt->fds[fd];

  if (file_idx == FD_UNUSED || file_idx == FD_RESERVED) {
    irq_restore(f);
    return -1;
  }

  int ret = rd_read((int)file_idx, addr, n);
  irq_restore(f);
  return ret;
}

int sys_write(int fd, char *addr, int n) {
  uint32_t f = irq_save();
  if (fd < 0) {
    irq_restore(f);
    return -1;
  }

  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }

  FdTable *fdt = t->fdt;

  if (fdt == NULL || (size_t)fd >= fdt->max_count) {
    irq_restore(f);
    return -1;
  }

  uint32_t file_idx = fdt->fds[fd];

  if (file_idx == FD_UNUSED || file_idx == FD_RESERVED) {
    irq_restore(f);
    return -1;
  }

  int ret = rd_write((int)file_idx, addr, n);
  irq_restore(f);
  return ret;
}

int sys_lseek(int fd, int offset) {
  uint32_t f = irq_save();
  if (fd < 0) {
    irq_restore(f);
    return -1;
  }

  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }

  FdTable *fdt = t->fdt;

  if (fdt == NULL || (size_t)fd >= fdt->max_count) {
    irq_restore(f);
    return -1;
  }
  uint32_t file_idx = fdt->fds[fd];

  if (file_idx == FD_RESERVED || file_idx == FD_UNUSED) {
    irq_restore(f);
    return -1;
  }

  int ret = rd_lseek((int)file_idx, offset);
  irq_restore(f);
  return ret;
}

int sys_unlink(char *p) {
  uint32_t f = irq_save();
  int ret = rd_unlink(p);
  irq_restore(f);
  return ret;
}

int sys_readdir(int fd, char *addr) {
  uint32_t f = irq_save();
  if (fd < 0) {
    irq_restore(f);
    return -1;
  }
  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }
  FdTable *fdt = t->fdt;
  if (fdt == NULL || (size_t)fd >= fdt->max_count) {
    irq_restore(f);
    return -1;
  }

  uint32_t file_idx = fdt->fds[fd];
  if (file_idx == FD_RESERVED || file_idx == FD_UNUSED) {
    irq_restore(f);
    return -1;
  }

  int ret = rd_readdir((int)file_idx, addr);
  irq_restore(f);
  return ret;
}

int sys_chmod(char *p, AccessMode m) {
  uint32_t f = irq_save();
  int ret = rd_chmod(p, m);
  irq_restore(f);
  return ret;
}

int sys_file_size(int fd, uint32_t *out_size) {
  uint32_t f = irq_save();
  if (fd < 0) {
    irq_restore(f);
    return -1;
  }

  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }

  if (t->fdt == NULL || (size_t)fd > t->fdt->max_count) {
    irq_restore(f);
    return -1;
  }

  int ret = rd_file_size(t->fdt->fds[fd], out_size);
  irq_restore(f);
  return ret;
}

int sys_rewind_dir(int fd) {
  uint32_t f = irq_save();
  if (fd < 0) {
    irq_restore(f);
    return -1;
  }

  Thread *t = get_curr_running_thread();
  if (t == NULL) {
    irq_restore(f);
    return -1;
  }

  if (t->fdt == NULL || (size_t)fd >= t->fdt->max_count) {
    irq_restore(f);
    return -1;
  }

  uint32_t file_idx = t->fdt->fds[fd];
  if (file_idx == FD_RESERVED || file_idx == FD_UNUSED) {
    irq_restore(f);
    return -1;
  }

  int ret = rd_rewind_dir(file_idx);
  irq_restore(f);
  return ret;
}
