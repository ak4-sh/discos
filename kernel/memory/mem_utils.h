#ifndef MEM_UTILS_H
#define MEM_UTILS_H

#include "common/utils.h"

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

typedef struct {
  uint32_t previous;
  uint32_t esp0, ss0;
  uint32_t esp1, ss1;
  uint32_t esp2, ss2;
  uint32_t cr3, eip, eflags;
  uint32_t eax, ecx, edx, ebx;
  uint32_t esp, ebp, esi, edi;
  uint32_t es, cs, ss, ds, fs, gs;
  uint32_t ldt;
  uint16_t trap;
  uint16_t iomap_base;
} __attribute__((packed)) Tss;

void init_gdt(GdtEntry entries[6], uint32_t stack_top);
void tss_set_kernel_stack(uint32_t stack_top);

#endif
