#ifndef FILESYSTEM_H
#define FILESYSTEM_H
#include <stdbool.h>

typedef struct RamDisk RamDisk;
typedef struct Block Block;
typedef struct SuperBlock SuperBlock;
typedef struct inode inode;
bool filesystem_init(void);

#endif
