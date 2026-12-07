#ifndef VMM_H
#define VMM_H
#include "paging.h"
#include <stdbool.h>
#include <stdint.h>

#define PAGE_WRITABLE (1u << 1)
#define PAGE_USER (1u << 2)
void vmm_init(void);

typedef struct {
  // Pointer to page directory entry
  PageDirectoryEntry *virtual_addr;
  uint32_t physical_addr;

} AddressSpace;

/*
 * Struct used to store
 * nodes for free list allocator
 * in VMM
 * */
typedef struct {
  uint32_t start;  // first virtual page num of the range
  uint32_t length; // num of virtual pages occupied by node
  uint32_t next;   // node_pool index of the next node or VMM_NILL
} VmmNode;

/*
 * Return kernel's bootstrapped address
 * space
 */
AddressSpace *vmm_kernel_space(void);
/*
 * Map a virtual address to a physical address
 * in the given address space,
 * along with the given flags
 */
bool vmm_map_page(AddressSpace *space, uint32_t virt_addr,
                  uint32_t physical_addr, uint32_t flags);
/*
 * Unmap a virtual address from a physical
 * address in the given address space
 * */
bool vmm_unmap_page(AddressSpace *space, uint32_t virt_addr,
                    uint32_t *physical_addr);
bool vmm_alloc(uint32_t n, uint32_t flags, uint32_t *virt_addr);
bool vmm_free(uint32_t virt_addr, uint32_t n);

static inline uint32_t irq_save(void) {
  uint32_t f;
  __asm__ volatile("pushfl; popl %0; cli" : "=r"(f)::"memory");
  return f;
}

static inline void irq_restore(uint32_t f) {
  if (f & (1u << 9))
    __asm__ volatile("sti" ::: "memory");
}

bool vmm_alloc_at(uint32_t address, uint32_t pages, uint32_t flags);
#endif
