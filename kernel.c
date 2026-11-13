#include "memory_parsing.h"
#include "priority_queue.h"
#include "utils.h"
#include <stdint.h>

static Thread threads[MAX_THREADS];
static Thread *ready_heap[MAX_THREADS];
static unsigned ready_count;

static void show_mem_page(unsigned first) {
  clear_screen();
  print("***********************MICROS***********************\n", 7);
  print("Usable memory after accounting for kernel reservation:\n", 7);

  unsigned count = memory_region_count();

  for (unsigned i = first; i < count && i < first + PAGE_SIZE; ++i) {
    const MemoryRange *region = memory_region_at(i);
    if (region == 0) {
      continue;
    }
    cursor = (3 + i - first) * WIDTH;
    print("Range [", 7);
    print_hex(region->start);
    print(" : ", 7);
    print_hex(region->end - 1);
    print("]: size: (", 7);
    if ((region->end - region->start) >> 20 < 1) {

      print_decimal((region->end - region->start) >> 10);
      print(") KiB, ", 7);

    } else {

      print_decimal((region->end - region->start) >> 20);
      print(") MiB, ", 7);
    }
    print("status: ", 7);
    print(types[0].name, types[0].color);
  }
  cursor = 21 * WIDTH;
  screen_copy();
}

void kernel_main(uint32_t magic, uint32_t boot_info_address) {
  summarize_map(magic, boot_info_address);
  build_graph();
  unsigned first = 0;
  show_mem_page(first);
}
