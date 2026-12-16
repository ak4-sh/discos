#include "vmm.h"
#include "paging.h"
#include "pmm.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static _Alignas(4096) PageDirectoryEntry page_directory[1024];
static _Alignas(4096) PageTableEntry boot_page_tables[2][1024];
static const uint32_t USER_BASE =
    0x40000000u; // our loaded user img also
                 // assumes to be loaded at this (virt)addr
const uintptr_t scratch_virt_addr = 0x007FF000u; // scratch PTE entry
//  1024 is our max pool
#define MAX_NODES (1u << 10)
#define VMM_NIL UINT32_MAX

static VmmNode node_pool[MAX_NODES];
static uint32_t kernel_free_head = VMM_NIL;
static uint32_t user_free_head = VMM_NIL;
static uint32_t spare_head = VMM_NIL;

static AddressSpace boot_space;

#define PAGE_PRESENT (1u << 0)

static inline void mem_zero(void *dst, uint32_t bytes) {
  uint32_t n_dwords = bytes >> 2;
  __asm__ volatile("rep stosl"
                   : "+D"(dst),
                     "+c"(n_dwords) // EDI = dst, ECX = dword count
                   : "a"(0)         // EAX = value to store
                   : "memory");
}

/*
 * @brief acquire a node from the node pool.
 * */
static uint32_t acquire_node(void) {
  uint32_t node_idx = spare_head;
  if (node_idx != VMM_NIL)
    spare_head = node_pool[node_idx].next;
  return node_idx;
}

/*
 * @brief return a node to the node pool
 * */
static void return_node(uint32_t node_idx) {
  node_pool[node_idx].next = spare_head;
  spare_head = node_idx;
}

/*
 * @brief initialise virutal memory ranges
 *
 *
 * We identity map the first 8 MiB of memory.
 *
 *
 * After that, the lower 1 GiB is reserved for the kernel
 * and the upper 3 GiB is reserved for userspace
 * */
static void virt_range_init(void) {
  for (uint32_t node_idx = 0; node_idx < MAX_NODES; node_idx++) {
    if (node_idx + 1 < MAX_NODES)
      node_pool[node_idx].next = node_idx + 1;
    else
      node_pool[node_idx].next = VMM_NIL;
  }
  spare_head = 0;

  // Kernel range: 8 MiB to 1 GiB.
  kernel_free_head = acquire_node();
  node_pool[kernel_free_head] = (VmmNode){
      .start = EIGHT_MEGS >> 12,
      .length = (USER_BASE - EIGHT_MEGS) >> 12,
      .next = VMM_NIL,
  };

  // User range: 1 GiB to 4 GiB.
  const uint64_t user_limit = 0x100000000ULL;

  user_free_head = acquire_node();
  node_pool[user_free_head] = (VmmNode){
      .start = USER_BASE >> 12,
      .length = (user_limit - USER_BASE) >> 12,
      .next = VMM_NIL,
  };
}

void vmm_init(void) {
  boot_space.virtual_addr = page_directory;
  boot_space.physical_addr = (uint32_t)(uintptr_t)page_directory;
  init_paging(page_directory, boot_page_tables);
  virt_range_init();
}

static inline bool is_not_nil(uint32_t idx) { return idx != VMM_NIL; }

/**
 * @brief Allocate n virtual pages
 *
 * @param[in]  n   Number of pages to be allocated
 * @param[out] res Pointer to an integer where the starting page's node index
 * will be returned
 *
 * @return True if an error occurs, False otherwise
 */
// static bool virt_range_alloc(uint32_t *head,
//                              uint32_t n, uint32_t *res);

// static bool virt_range_free(uint32_t *head,
//                             uint32_t starting_page, uint32_t n);
static bool virt_range_alloc(uint32_t *head, uint32_t n, uint32_t *res) {
  if (n == 0)
    return true;

  uint32_t previous = VMM_NIL;
  uint32_t current = *head;

  while (is_not_nil(current) && node_pool[current].length < n) {
    previous = current;
    current = node_pool[current].next;
  }

  // We found no range to satisfy the request
  if (current == VMM_NIL)
    return true;

  *res = node_pool[current].start;
  node_pool[current].start += n;
  node_pool[current].length -= n;

  if (node_pool[current].length == 0) {
    if (previous == VMM_NIL)
      *head = node_pool[current].next; // it was the first node
    else
      node_pool[previous].next = node_pool[current].next;
    return_node(current);
  }

  return false;
}

/*
 * @brief Free a set of virtual pages starting from the passed page index
 *
 * @param[in] starting_page Node index of starting virtual page
 * @param[in] n Number of pages to be freed
 *
 * @return True if an error occurs, False otherwise
 *
 * */
static bool virt_range_free(uint32_t *head, uint32_t starting_page,
                            uint32_t n) {
  if (n == 0)
    return true;

  uint32_t previous = VMM_NIL;
  uint32_t current = *head;

  while (is_not_nil(current) && node_pool[current].start < starting_page) {
    previous = current;
    current = node_pool[current].next;
  }

  // start of the range is already free
  if (is_not_nil(previous) &&
      (node_pool[previous].start + node_pool[previous].length > starting_page))
    return true;

  // end of range is already free
  if (is_not_nil(current) && starting_page + n > node_pool[current].start)
    return true;

  bool previous_merge, next_merge;

  if (is_not_nil(previous) &&
      (node_pool[previous].start + node_pool[previous].length == starting_page))
    previous_merge = true;
  else
    previous_merge = false;

  if (is_not_nil(current) && (starting_page + n == node_pool[current].start))
    next_merge = true;
  else
    next_merge = false;

  // if next_merge is true, then the free range
  // ends exactly where next block starts
  //
  //
  // if previous_merge is true, then previous range ends
  // exactly where freed range starts
  //

  // since both are touching,
  // then we merge and return it to the free list
  if (next_merge && previous_merge) {
    node_pool[previous].length += n + node_pool[current].length;
    node_pool[previous].next = node_pool[current].next;
    return_node(current);
  } else if (next_merge) {
    node_pool[current].start = starting_page;
    node_pool[current].length += n;
  } else if (previous_merge) {
    node_pool[previous].length += n;
  } else {
    uint32_t node = acquire_node();
    if (is_not_nil(node)) {
      node_pool[node] =
          (VmmNode){.length = n, .start = starting_page, .next = current};

      if (is_not_nil(previous))
        node_pool[previous].next = node;
      else
        *head = node;

    } else
      return true;
  }
  return false;
}

AddressSpace *vmm_kernel_space(void) { return &boot_space; }

/**
 * @brief Map a virtual page to a physical frame in the
 * specified address space with the given flags.
 *
 * If the required page table does not exist, acquire a
 * physical frame for it from the PMM.
 *
 * Map the page table's physical frame at our scratch
 * virtual address and invalidate the corresponding TLB
 * entry using invlpg.
 *
 * If the page table is new, zero-initialize its entries
 * and populate the corresponding page directory entry.
 *
 * Finally, populate the target PTE with the supplied
 * physical address and flags, setting the present bit.
 *
 * @warning Interrupts must be disabled by the caller because
 * the scratch mapping is shared.
 *
 * @return false on success, true if frame allocation fails
 * or the requested virtual page is already mapped.
 */
static bool map_page_locked(AddressSpace *space, uint32_t virt_addr,
                            uint32_t physical_addr, uint32_t flags) {
  uint32_t page_dir_idx = virt_addr >> 22;
  uint32_t page_table_idx = ((virt_addr << 10) >> 10) >> 12;

  PageDirectoryEntry *pde = &space->virtual_addr[page_dir_idx];

  bool new_table = (pde->low & PAGE_PRESENT) == 0;
  uint32_t page_table_addr;

  if (new_table) {
    if (acquire_frame(&page_table_addr))
      return true;
  } else {
    page_table_addr = ((uint32_t)pde->high << 16) | ((pde->low >> 12) << 12);
  }

  PageTableEntry *table = (PageTableEntry *)scratch_virt_addr;
  PageTableEntry *pte = &table[page_table_idx];

  // Make the target page table accessible at the scratch virtual address.
  uint32_t raw = page_table_addr | PAGE_PRESENT | PAGE_WRITABLE;
  boot_page_tables[1][1023] = (PageTableEntry){
      .low = (uint16_t)raw,
      .high = (uint16_t)(raw >> 16),
  };
  __asm__ volatile("invlpg (%0)" ::"r"(scratch_virt_addr) : "memory");

  if (new_table) {
    for (unsigned i = 0; i < 1024; ++i)
      table[i] = (PageTableEntry){0};

    uint32_t dir_entry = page_table_addr | PAGE_PRESENT | PAGE_WRITABLE;
    if (virt_addr >= USER_BASE)
      dir_entry |= PAGE_USER;

    *pde = (PageDirectoryEntry){
        .low = (uint16_t)dir_entry,
        .high = (uint16_t)(dir_entry >> 16),
    };
  }

  if ((pte->low & PAGE_PRESENT) != 0)
    return true;

  uint32_t entry = physical_addr | flags | PAGE_PRESENT;
  *pte = (PageTableEntry){
      .low = (uint16_t)entry,
      .high = (uint16_t)(entry >> 16),
  };
  return false;
}

/**
 * @brief Unmap a virtual page in the specified address space
 * and return the physical address of its backing frame.
 *
 *
 * @note The physical frame and page table are not freed.
 * The caller is responsible for releasing the physical
 * frame if required.
 *
 * @pre Interrupts must be disabled by the caller because
 * the scratch mapping is shared.
 *
 * @param[in] space Address space containing the mapping.
 * @param[in] virt_addr Virtual address to be unmapped.
 * @param[out] physical_addr Physical address of the
 * previously mapped frame.
 *
 * @return false on success, true if the corresponding
 * page directory entry or page table entry is not present.
 */
static bool unmap_page_locked(AddressSpace *space, uint32_t virt_addr,
                              uint32_t *physical_addr) {
  uint32_t dir_idx = virt_addr >> 22;
  uint32_t table_idx = ((virt_addr << 10) >> 10) >> 12;

  PageDirectoryEntry pde = space->virtual_addr[dir_idx];
  if ((pde.low & PAGE_PRESENT) == 0)
    return true;

  // Point the scratch slot at the existing page table.
  uint32_t table_phys = ((uint32_t)pde.high << 16) | (pde.low & 0xF000u);
  uint32_t raw = table_phys | PAGE_PRESENT | PAGE_WRITABLE;
  boot_page_tables[1][1023] = (PageTableEntry){
      .low = (uint16_t)raw,
      .high = (uint16_t)(raw >> 16),
  };
  __asm__ volatile("invlpg (%0)" ::"r"(scratch_virt_addr) : "memory");

  PageTableEntry *table = (PageTableEntry *)scratch_virt_addr;
  PageTableEntry *pte = &table[table_idx];
  if ((pte->low & PAGE_PRESENT) == 0)
    return true;

  *physical_addr = ((uint32_t)pte->high << 16) | (pte->low & 0xF000u);
  *pte = (PageTableEntry){0};
  __asm__ volatile("invlpg (%0)" ::"r"(virt_addr) : "memory");
  return false;
}

bool vmm_map_page(AddressSpace *space, uint32_t virt_addr,
                  uint32_t physical_addr, uint32_t flags) {

  if (!space)
    return true;

  if (virt_addr < EIGHT_MEGS)
    return true;

  // 4 kb alignment check
  if ((virt_addr & 0xFFFu) != 0 || (physical_addr & 0xFFFu) != 0)
    return true;

  if (virt_addr == scratch_virt_addr)
    return true;

  if ((flags & ~(PAGE_WRITABLE | PAGE_USER)) != 0)
    return true;

  if ((flags & PAGE_USER) && virt_addr < USER_BASE)
    return true;

  uint32_t f = irq_save();
  bool err = map_page_locked(space, virt_addr, physical_addr, flags);
  irq_restore(f);
  return err;
}

bool vmm_unmap_page(AddressSpace *space, uint32_t virt_addr,
                    uint32_t *physical_addr) {

  if (!space || !physical_addr)
    return true;

  // alignment check
  // and check if virt addr is pointing to our reserved
  // 8 megs
  if (virt_addr < EIGHT_MEGS || (virt_addr & 0xFFFu) != 0)
    return true;

  uint32_t f = irq_save();
  bool err = unmap_page_locked(space, virt_addr, physical_addr);
  irq_restore(f);

  return err;
}

bool vmm_alloc(uint32_t n, uint32_t flags, uint32_t *virt_addr) {
  uint32_t f = irq_save();
  uint32_t page;
  uint32_t mapped_pages = 0;

  uint32_t *head;

  if (flags & PAGE_USER)
    head = &user_free_head;
  else
    head = &kernel_free_head;

  if (virt_range_alloc(head, n, &page)) {
    irq_restore(f);
    return true;
  }

  for (; mapped_pages < n; mapped_pages++) {
    uint32_t physical_addr;
    bool err = acquire_frame(&physical_addr);
    if (err == true) {
      goto rollback;
    }

    err = vmm_map_page(&boot_space, (page + mapped_pages) << 12, physical_addr,
                       flags);
    if (err) {
      free_frame(physical_addr);
      goto rollback;
    }
  }

  *virt_addr = page << 12;
  mem_zero((void *)(uintptr_t)*virt_addr, n << 12);
  irq_restore(f);
  return false;

rollback:
  while (mapped_pages--) { // undo pages 0 .. mapped_pages-1
    uint32_t physical_addr;
    if (!vmm_unmap_page(&boot_space, (page + mapped_pages) << 12,
                        &physical_addr))
      free_frame(physical_addr);
  }
  virt_range_free(head, page, n);
  irq_restore(f);
  return true;
}

bool vmm_free(uint32_t virt_addr, uint32_t n) {
  if ((virt_addr & 0xFFFu) || n == 0)
    return true; // address not aligned to page

  uint32_t page = virt_addr >> 12;
  uint32_t *head;
  uint32_t limit_page;

  if (virt_addr < USER_BASE) {
    if (virt_addr < EIGHT_MEGS)
      return true;

    head = &kernel_free_head;
    limit_page = USER_BASE >> 12;
  } else {
    head = &user_free_head;
    limit_page = 1u << 20; // 4 GiB / 4096
  }

  if (n > limit_page - page)
    return true;

  uint32_t f = irq_save();

  if (virt_range_free(head, page, n)) {
    irq_restore(f);
    return true;
  }

  for (uint32_t i = 0; i < n; i++) {
    uint32_t physical_addr;
    if (!vmm_unmap_page(&boot_space, (page + i) << 12, &physical_addr))
      free_frame(physical_addr);
  }

  irq_restore(f);
  return false;
}

/* Reserve an exact virtual range. Interrupts must be disabled.
 * Returns true on failure.
 */
static bool virt_range_alloc_at(uint32_t *head, uint32_t start,
                                uint32_t pages) {
  uint32_t previous = VMM_NIL;

  for (uint32_t current = *head; current != VMM_NIL;
       previous = current, current = node_pool[current].next) {
    VmmNode *node = &node_pool[current];

    if (start < node->start)
      return true;

    uint32_t before = start - node->start;

    if (before >= node->length)
      continue;

    if (pages > node->length - before)
      return true;

    uint32_t after = node->length - before - pages;

    if (before == 0 && after == 0) {
      /* Consume the whole node. */
      if (previous == VMM_NIL)
        *head = node->next;
      else
        node_pool[previous].next = node->next;

      return_node(current);
    } else if (before == 0) {
      /* Consume the beginning. */
      node->start += pages;
      node->length = after;
    } else if (after == 0) {
      /* Consume the end. */
      node->length = before;
    } else {
      /* Split around the allocated range. */
      uint32_t right = acquire_node();
      if (right == VMM_NIL)
        return true;

      node_pool[right] = (VmmNode){
          .start = start + pages,
          .length = after,
          .next = node->next,
      };

      node->length = before;
      node->next = right;
    }

    return false;
  }

  return true;
}

bool vmm_alloc_at(uint32_t address, uint32_t pages, uint32_t flags) {
  if ((address & 0xFFFu) != 0 || pages == 0)
    return true;

  if (flags & ~(PAGE_WRITABLE | PAGE_USER))
    return true;

  uint32_t start = address >> 12;
  uint32_t limit;
  uint32_t *head;

  if (flags & PAGE_USER) {
    if (address < USER_BASE)
      return true;

    head = &user_free_head;
    limit = 1u << 20;
  } else {
    if (address < EIGHT_MEGS || address >= USER_BASE)
      return true;

    head = &kernel_free_head;
    limit = USER_BASE >> 12;
  }

  /* Check bounds without overflowing address + pages * 4096. */
  if (pages > limit - start)
    return true;

  uint32_t saved_flags = irq_save();

  if (virt_range_alloc_at(head, start, pages)) {
    irq_restore(saved_flags);
    return true;
  }

  uint32_t mapped = 0;

  while (mapped < pages) {
    uint32_t physical;

    if (acquire_frame(&physical))
      goto rollback;

    uint32_t raw = physical | PAGE_PRESENT | PAGE_WRITABLE;
    boot_page_tables[1][1023] = (PageTableEntry){
        .low = (uint16_t)raw,
        .high = (uint16_t)(raw >> 16),
    };

    __asm__ volatile("invlpg (%0)" : : "r"(scratch_virt_addr) : "memory");

    mem_zero((void *)scratch_virt_addr, 4096);

    uint32_t virtual_address = (start + mapped) << 12;

    if (map_page_locked(&boot_space, virtual_address, physical, flags)) {
      free_frame(physical);
      goto rollback;
    }

    __asm__ volatile("invlpg (%0)" : : "r"(virtual_address) : "memory");
    mapped++;
  }

  irq_restore(saved_flags);
  return false;

rollback:
  while (mapped > 0) {
    mapped--;
    uint32_t physical;

    if (!unmap_page_locked(&boot_space, (start + mapped) << 12, &physical))
      free_frame(physical);
  }

  (void)virt_range_free(head, start, pages);

  irq_restore(saved_flags);
  return true;
}
