#ifndef MEMORY_PARSING_H
#define MEMORY_PARSING_H

#include "utils.h"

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

#endif
