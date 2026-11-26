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

#endif
