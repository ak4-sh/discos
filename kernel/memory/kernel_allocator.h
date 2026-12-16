/*
 * @file
 * @brief Public API for the kernel allocator
 *
 *
 * @note We pause maskable interrupts during `kmalloc` and `kfree`
 * */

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
void *kmalloc(size_t size);
void kfree(void *ptr);
#endif
