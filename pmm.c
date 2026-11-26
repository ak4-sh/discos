#include "pmm.h"
#include "mem_utils.h"
#include <stdbool.h>
#include <stdint.h>

static const uint64_t page_offset_mask = 0x0000000000000FFF;
static const uint64_t page_frame_mask = 0xFFFFFFFFFFFFF000;
#define MAX_FRAMES (1u << 20)

static uint32_t pages_bitmap[MAX_FRAMES / 32];
static unsigned region_count;

void pmm_init(void) {
  for (uint32_t w = 0; w < MAX_FRAMES / 32; w++)
    pages_bitmap[w] = UINT32_MAX;

  region_count = memory_region_count();
  for (unsigned i = 0; i < region_count; ++i) {
    const MemoryRange *region = memory_region_at(i);
    uint64_t start = (region->start + page_offset_mask) & page_frame_mask;
    uint64_t end = region->end & page_frame_mask;

    for (uint64_t addr = start; addr < end; addr += 4096) {
      uint32_t frame = (uint32_t)(addr >> 12);
      pages_bitmap[frame / 32] &= ~(1u << (frame % 32));
    }
  }
}

bool acquire_frame(uint32_t *addr) {
  for (unsigned i = 0; i < MAX_FRAMES / 32; i++) {
    if (pages_bitmap[i] == UINT32_MAX)
      continue;

    uint32_t word = pages_bitmap[i];

    for (unsigned bit = 0; bit < 32; bit++) {
      uint32_t mask = 1u << bit;

      if ((word & mask) == 0) {
        pages_bitmap[i] |= mask;
        uint32_t frame = (uint32_t)i * 32u + bit;
        *addr = frame << 12;
        return true;
      }
    }
  }
  return false;
}

bool free_frame(uint32_t addr) {
  if ((addr & 0xFFFu) != 0)
    return false;

  bool usable = false;
  uint64_t frame_end = (uint64_t)addr + 4096;

  for (unsigned i = 0; i < region_count; ++i) {
    const MemoryRange *region = memory_region_at(i);
    if (region->start <= addr && frame_end <= region->end) {
      usable = true;
      break;
    }
  }
  if (!usable)
    return false;

  uint32_t frame = addr >> 12;
  uint32_t mask = 1u << (frame % 32);
  uint32_t *word = &pages_bitmap[frame / 32];

  if ((*word & mask) == 0)
    return false;

  *word &= ~mask;
  return true;
}
