#ifndef FILESYSTEM_H
#define FILESYSTEM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct RamDisk RamDisk;
typedef struct Block Block;
typedef struct SuperBlock SuperBlock;
typedef struct Inode Inode;
typedef struct Directory Directory;
typedef struct DirectoryEntry DirectoryEntry;
typedef struct DirectoryBlock DirectoryBlock;

typedef uint32_t FileDescriptor;

typedef struct File {
  uint32_t c;
  Inode *i;
} File;

typedef struct FdTable {
  FileDescriptor *fds;
  size_t max_count;
} FdTable;

typedef struct OpenFileTable {
  File *files;
  size_t max_count;
} OpenFileTable;

typedef struct AccessMode {
  bool read;
  bool write;
} AccessMode;

bool get_inode_block(Inode *i, uint32_t n, uint32_t *res, bool alloc);

bool fd_table_init(FdTable **t, size_t capacity);
bool openfile_table_init(OpenFileTable **t, size_t capacity);

bool alloc_open_file(OpenFileTable *table, Inode *inode, uint32_t *file_idx);
bool release_open_file(OpenFileTable *table, uint32_t file_idx);

bool alloc_fd(FdTable *table, uint32_t file_idx, FileDescriptor *fd);
bool remove_fd(FdTable *table, FileDescriptor fd);

bool resolve_fd(FdTable *fds, OpenFileTable *files, FileDescriptor fd,
                uint32_t *res);

bool filesystem_init(OpenFileTable *t);

int rd_creat(char *p);
int rd_mkdir(char *p);
int rd_open(char *p);
int rd_close(int open_file_idx);
int rd_read(int open_file_idx, char *addr, int n);
int rd_write(int open_file_idx, char *addr, int n);
int rd_lseek(int open_file_idx, int offset);
int rd_unlink(char *p);
int rd_readdir(int open_file_idx, char *addr);
int rd_chmod(char *p, AccessMode m);
bool close_all_fds(FdTable *fdt);
int rd_file_size(int open_file_idx, uint32_t *out_size);
int rd_rewind_dir(int open_file_idx);

#define FD_UNUSED UINT32_MAX
#define FD_RESERVED (UINT32_MAX - 1)
#endif
