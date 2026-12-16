#include "mem_utils.h"

static uint16_t graph[WIDTH];
static const struct {
  uint8_t color, priority;
} types[] = {
    {2, 1},  /* Usable */
    {4, 4},  /* Reserved */
    {1, 2},  /* ACPI reclaimable */
    {5, 3},  /* ACPI NVS */
    {15, 5}, /* Bad/other */
};

static memory_map_entry regions[MAX_REGIONS];
static unsigned region_count;
static MemoryRange usable_regions[2 * MAX_REGIONS];
static unsigned usable_count;
static uint64_t total, ram_last;
static unsigned scale;

static Tss tss;

// linker bookmarks for the starting and ending
// addresses of the kernel_start and kernel_end bookmarks
// in the ELF files
extern char kernel_start[], kernel_end[];

static void add_usable_range(uint64_t start, uint64_t end) {
  if (start >= end)
    return;

  usable_regions[usable_count++] = (MemoryRange){start, end};
  total += end - start;
}

unsigned region_type(const memory_map_entry *region) {
  return region->type >= 1 && region->type <= 4 ? region->type - 1 : 4;
}

/* Only call for nonempty, validated entries. Ends are inclusive. */
uint64_t range_end(const memory_map_entry *region) {
  return region->base + (region->length - 1);
}

void summarize_map(uint32_t magic, uint32_t boot_info_address) {
  region_count = 0;
  usable_count = 0;
  total = ram_last = 0;
  if (magic != 0x2BADB002u || !boot_info_address ||
      boot_info_address > UINT32_MAX - sizeof(multiboot_info))
    fatal("Invalid Multiboot boot information.");
  const multiboot_info *info =
      (const multiboot_info *)(uintptr_t)boot_info_address;
  if (!(info->flags & (1u << 6)) || !info->mmap_length)
    fatal("No detailed memory map supplied by GRUB.");

  uint64_t address = info->mmap_addr;
  uint64_t end = address + info->mmap_length;
  if (!address || end > 0x100000000ULL)
    fatal("Invalid memory map address.");
  while (address < end) {
    if (end - address < sizeof(memory_map_entry))
      fatal("Truncated memory map.");
    const memory_map_entry *entry =
        (const memory_map_entry *)(uintptr_t)address;
    uint64_t step = (uint64_t)entry->size + sizeof(entry->size);
    if (entry->size < 20 || step > end - address ||
        (entry->length && entry->length - 1 > UINT64_MAX - entry->base))
      fatal("Invalid memory map entry.");
    /* Empty records have no inclusive endpoint and do not occupy a page. */
    if (entry->length) {
      if (region_count == MAX_REGIONS)
        fatal("GRUB memory map exceeds the 128-region capacity.");
      regions[region_count++] = *entry;

      // we want to exlude the memory occupied by the actual kernel
      if (entry->type == 1) {
        uint64_t start = entry->base;
        uint64_t last = range_end(entry);
        uint64_t limit = 0;

        if (last >= UINT32_MAX) {
          limit = 0x100000000ULL;
        } else {
          limit = last + 1;
        }

        // Skipping the first meg of memory
        if (start < 0x100000)
          start = 0x100000;

        uint64_t cut_start = (uintptr_t)kernel_start;
        uint64_t cut_end = (uintptr_t)kernel_end;

        if (limit >= cut_start) {
          add_usable_range(start, cut_start);
        } else {
          add_usable_range(start, limit);
        }

        if (start > cut_end) {
          add_usable_range(start, limit);
        } else {
          add_usable_range(cut_end, limit);
        }

        if (start < limit && limit - 1 > ram_last)
          ram_last = limit - 1;
      }
    }
    address += step;
  }
  if (!total)
    fatal("No usable memory remains after reserving the kernel.");
}

void build_graph(void) {
  /* Volatile initialization avoids a compiler-generated libc memset call. */
  volatile uint8_t priorities[WIDTH];
  scale = 0;
  while ((ram_last >> scale) >= WIDTH)
    ++scale;
  for (unsigned col = 0; col < WIDTH; ++col) {
    priorities[col] = 0;
    graph[col] = 0x0720;
  }
  for (unsigned i = 0; i < region_count; ++i) {
    const memory_map_entry *region = &regions[i];
    if (region->base > ram_last)
      continue;
    uint64_t end = range_end(region);
    if (end > ram_last)
      end = ram_last;
    unsigned type = region_type(region);
    for (unsigned col = (unsigned)(region->base >> scale);
         col <= (unsigned)(end >> scale); ++col) {
      if (types[type].priority > priorities[col]) {
        priorities[col] = types[type].priority;
        graph[col] = ((uint16_t)types[type].color << 8) | 0xDB;
      }
    }
  }
}

unsigned memory_region_count(void) { return usable_count; }

const MemoryRange *memory_region_at(unsigned index) {
  if (index < usable_count) {
    return &usable_regions[index];
  } else
    return 0;
}

/*
 * Populate GDT with 3 entries:
 * - reserved null entry
 * - kernel code segment, selector 0x08
 * - kernel data and stack: selector 0x10
 * */
void init_gdt(GdtEntry entries[6], uint32_t stack_top) {
  GdtEntry first_entry = {0};
  entries[0] = first_entry;

  GdtEntry kernel_code = {
      .limit_low = 0xFFFF,
      .base_low = 0,
      .base_middle = 0,
      .access = 0x9A,
      .limit_high_and_flags = 0xCF,
      .base_high = 0,

  };

  GdtEntry kernel_data_and_stack = {
      .limit_low = 0xFFFF,
      .base_low = 0,
      .base_middle = 0,
      .access = 0x92,
      .limit_high_and_flags = 0xCF,
      .base_high = 0,

  };

  entries[1] = kernel_code;
  entries[2] = kernel_data_and_stack;

  // user code
  entries[3] = (GdtEntry){
      .limit_low = 0xFFFF,
      .base_low = 0,
      .base_middle = 0,
      .access = 0xFA,
      .limit_high_and_flags = 0xCF,
      .base_high = 0,
  };

  // user data
  entries[4] = (GdtEntry){
      .limit_low = 0xFFFF,
      .base_low = 0,
      .base_middle = 0,
      .access = 0xF2,
      .limit_high_and_flags = 0xCF,
      .base_high = 0,
  };

  tss = (Tss){0};
  tss.ss0 = 0x10;
  tss.esp0 = stack_top;
  tss.iomap_base = sizeof(Tss);

  uint32_t base = (uint32_t)(uintptr_t)&tss;
  uint32_t limit = sizeof(tss) - 1;

  // tss
  entries[5] = (GdtEntry){
      .limit_low = (uint16_t)limit,
      .base_low = (uint16_t)base,
      .base_middle = (uint8_t)(base >> 16),
      .access = 0x89,
      .limit_high_and_flags = (uint8_t)((limit >> 16) & 0x0F),
      .base_high = (uint8_t)(base >> 24),
  };
}

/*
 * @brief set TSS esp0 field to given stack top during
 * privilege transitions
 * */
void tss_set_kernel_stack(uint32_t stack_top) { tss.esp0 = stack_top; }
