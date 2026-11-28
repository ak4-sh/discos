#ifndef KERNEL_ALLOCATOR_H
#define KERNEL_ALLOCATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct SlabCache SlabCache;
typedef struct Slab Slab;
typedef struct FreeObject FreeObject;
typedef struct SlabList SlabList;
bool kmalloc_init(void);

#endif
