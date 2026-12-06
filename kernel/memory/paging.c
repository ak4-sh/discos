#include "paging.h"
#include <stdint.h>

static const uint32_t PRESENT_AND_WRITEABLE = 0x3u;
static const uint32_t OS_PAGE = 0x103u;

/*
 *
 * For reference:
 * Bits 0 - 11 are flag and OS bits
 *
 * Bit 0: Present bit. 1 if page is present in physical memory,
 * 0 if not present (will trigger page fault)
 *
 * Bit 1: (R/W) bit, 1 allows writes, and 0 makes page read only
 *
 * Bit 2: (U / S): 1 allows ring 3 access, 0 allows only supervisor / kernel
 * mode
 *
 * Bit 3: PWT : page write through caching behaviour
 *
 * Bit 4: PCD: Page cache disabling
 *
 * Bit 5: Accessed. Set by hardware when page is read or written
 *
 * Bit 6: Dirty. Set when a write occurs in a page
 *
 * Bit 7: PAT: page attribute table index bit
 *
 * Bit 8: Global bit. Prevents TLB invalidation on reloading CR3.
 * I can use this to make sure kernel is always in TLB. So since our kernel
 * occupies 2 pages, we can ensure that we set bit 8 to 1 for both those
 * identity mapped pages
 *
 * Bits 9 - 11: available for custom logic
 * */

// Bits 0–11(Flags &OS bits
//

extern void loadPageDirectory(uint32_t directory_physical_addr);
extern void enablePaging();

/* @brief Bootstrap the page directory and identity map the first 8 MiB of
 * memory
 *
 * We identity map the first 8 MiB of memory, and we reserve the very last page
 * table entry (i.e. table[1][1023]) as a scratch table to be used by our VMM
 *
 * @param[in] directory Array for storing 1024 page directory entries
 * @param[in] tables Array for storing initial bootstrapped page tables
 *
 * */
void init_paging(PageDirectoryEntry directory[1024],
                 PageTableEntry tables[2][1024]) {
  for (uint32_t d = 0; d < 2; ++d) {
    for (uint32_t t = 0; t < 1024; ++t) {
      uint32_t physical_address = (d << 22) | (t << 12);
      uint32_t raw;
      if (physical_address < EIGHT_MEGS) {
        raw = physical_address | OS_PAGE;
      } else {
        raw = physical_address | PRESENT_AND_WRITEABLE;
      }
      tables[d][t] =
          (PageTableEntry){.low = (uint16_t)raw, .high = (uint16_t)(raw >> 16)};
    }

    uint32_t phys_addr_for_pte = (uint32_t)(uintptr_t)tables[d];
    uint32_t raw = phys_addr_for_pte | PRESENT_AND_WRITEABLE;
    directory[d] = (PageDirectoryEntry){.low = (uint16_t)raw,
                                        .high = (uint16_t)(raw >> 16)};
  }

  tables[1][1023] = (PageTableEntry){0};

  loadPageDirectory((uint32_t)(uintptr_t)directory);
  enablePaging();
}
