#ifndef FILESYSTEM_H
#define FILESYSTEM_H
#include <stdbool.h>

typedef struct RamDisk RamDisk;
typedef struct Block Block;
typedef struct SuperBlock SuperBlock;
typedef struct inode inode;
typedef struct Directory Directory;
typedef struct DirectoryEntry DirectoryEntry;
typedef struct DirectoryBlock DirectoryBlock;
bool filesystem_init(void);

#endif
