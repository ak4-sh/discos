#ifndef SYSCALLS_H
#define SYSCALLS_H

#include "filesystem.h"

int sys_open(char *p);
int sys_creat(char *p);
int sys_mkdir(char *p);
int sys_close(int fd);
int sys_read(int fd, char *addr, int n);
int sys_write(int fd, char *addr, int n);
int sys_lseek(int fd, int offset);
int sys_unlink(char *p);
int sys_readdir(int fd, char *addr);
int sys_chmod(char *p, AccessMode m);
int sys_rewind_dir(int fd);

#endif
