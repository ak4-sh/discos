#ifndef MEM_UTILS_H
#define MEM_UTILS_H

#include "utils.h"

typedef uint32_t GdtBase;

typedef struct {
  uint16_t limit_low;
  uint16_t base_low;
  uint8_t base_middle;
  uint8_t access;
  uint8_t limit_high_and_flags;
  uint8_t base_high;
} __attribute__((packed)) GdtEntry;

typedef struct {
  uint16_t limit;
  uint32_t base;
} __attribute__((packed)) Gdtr;

void _setup_gdt(const Gdtr *gdtr);

typedef struct {
  uint64_t start;
  uint64_t end; /* Exclusive. */
} MemoryRange;

unsigned region_type(const memory_map_entry *region);
uint64_t range_end(const memory_map_entry *region);
void summarize_map(uint32_t magic, uint32_t boot_info_address);
void build_graph(void);

unsigned memory_region_count(void);

/*Returns memory map accounting for space occupied by
 * the kernel*/
const MemoryRange *memory_region_at(unsigned index);

void init_gdt(GdtEntry entries[3]);

#endif
