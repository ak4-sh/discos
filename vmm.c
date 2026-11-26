#include "vmm.h"
#include "paging.h"
#include "pmm.h"
#include <stdbool.h>
#include <stdint.h>

static _Alignas(4096) PageDirectoryEntry page_directory[1024];
static _Alignas(4096) PageTableEntry boot_page_tables[2][1024];
static uint32_t USER_BASE = 0x40000000u;
const uintptr_t scratch_virt_addr = 0x007FF000u;

static AddressSpace boot_space;

#define PAGE_PRESENT (1u << 0)
/*
 * Okay, so
 * first 8 MB will be identity mapped,
 * and paging will be enabled using init_paging
 *
 *
 * After this, we still need to go over the rest of the 4 GB address space
 * and make the mappings
 *
 * So what I can maybe do is, have the lower 1 GB of virtual address space
 * reserved for the kernel, and then have the rest of the address space for
 * the userspace. So we get around 4 GB total.
 * */
void vmm_init(void) {
  boot_space.virtual_addr = page_directory;
  boot_space.physical_addr = (uint32_t)(uintptr_t)page_directory;
  init_paging(page_directory, boot_page_tables);
}

AddressSpace *vmm_kernel_space(void) { return &boot_space; }

static bool map_page_locked(AddressSpace *space, uint32_t virt_addr,
                            uint32_t physical_addr, uint32_t flags) {
  uint32_t page_dir_idx = virt_addr >> 22;
  uint32_t page_table_idx = ((virt_addr << 10) >> 10) >> 12;

  PageDirectoryEntry *pde = &space->virtual_addr[page_dir_idx];

  bool new_table = (pde->low & PAGE_PRESENT) == 0;
  uint32_t page_table_addr;

  if (new_table) {
    if (!acquire_frame(&page_table_addr))
      return false;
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
    return false;

  uint32_t entry = physical_addr | flags | PAGE_PRESENT;
  *pte = (PageTableEntry){
      .low = (uint16_t)entry,
      .high = (uint16_t)(entry >> 16),
  };
  return true;
}

static bool unmap_page_locked(AddressSpace *space, uint32_t virt_addr,
                              uint32_t *physical_addr) {
  uint32_t dir_idx = virt_addr >> 22;
  uint32_t table_idx = ((virt_addr << 10) >> 10) >> 12;

  PageDirectoryEntry pde = space->virtual_addr[dir_idx];
  if ((pde.low & PAGE_PRESENT) == 0)
    return false;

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
    return false;

  *physical_addr = ((uint32_t)pte->high << 16) | (pte->low & 0xF000u);
  *pte = (PageTableEntry){0};
  __asm__ volatile("invlpg (%0)" ::"r"(virt_addr) : "memory");
  return true;
}

bool vmm_map_page(AddressSpace *space, uint32_t virt_addr,
                  uint32_t physical_addr, uint32_t flags) {

  if (!space)
    return false;

  if (virt_addr < EIGHT_MEGS)
    return false;

  // 4 kb alignment check
  if ((virt_addr & 0xFFFu) != 0 || (physical_addr & 0xFFFu) != 0)
    return false;

  if (virt_addr == scratch_virt_addr)
    return false;

  if ((flags & ~(PAGE_WRITABLE | PAGE_USER)) != 0)
    return false;

  if ((flags & PAGE_USER) && virt_addr < USER_BASE)
    return false;

  uint32_t saved_flags;
  __asm__ volatile("pushfl; popl %0; cli" : "=r"(saved_flags)::"memory");

  bool mapped = map_page_locked(space, virt_addr, physical_addr, flags);
  if (saved_flags & (1u << 9)) // only start interrupts if they were already
                               // enabled prior
    __asm__ volatile("sti" ::: "memory");

  return mapped;
}

bool vmm_unmap_page(AddressSpace *space, uint32_t virt_addr,
                    uint32_t *physical_addr) {

  if (!space || !physical_addr)
    return false;

  // alignment check
  // and check if virt addr is pointing to our reserved
  // 8 megs
  if (virt_addr < EIGHT_MEGS || (virt_addr & 0xFFFu) != 0)
    return false;

  uint32_t saved_flags;
  __asm__ volatile("pushfl; popl %0; cli" : "=r"(saved_flags)::"memory");

  bool unmapped = unmap_page_locked(space, virt_addr, physical_addr);
  if (saved_flags & (1u << 9)) // only start interrupts if they were already
                               // enabled prior
    __asm__ volatile("sti" ::: "memory");

  return unmapped;
}
