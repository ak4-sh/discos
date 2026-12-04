#ifndef FILESYSTEM_H
#define FILESYSTEM_H
#include <stdbool.h>
#include <stdint.h>

typedef struct RamDisk RamDisk;
typedef struct Block Block;
typedef struct SuperBlock SuperBlock;
typedef struct Inode Inode;
typedef struct Directory Directory;
typedef struct DirectoryEntry DirectoryEntry;
typedef struct DirectoryBlock DirectoryBlock;
bool filesystem_init(void);
typedef struct Fd Fd;
typedef struct FdTable FdTable;

bool get_inode_block(Inode *i, uint32_t n, uint32_t *res, bool alloc);
#endif
