#include "memory_parsing.h"
#include "priority_queue.h"
#include "utils.h"
#include <stdint.h>

static Thread threads[MAX_THREADS];
static Thread *ready_heap[MAX_THREADS];
static unsigned ready_count;
static uint64_t total = 0;

static void show_mem_page(unsigned first) {
  clear_screen();
  print("***********************MICROS***********************\n", 7);
  print("Welcome *** System Memory is: ", 7);
  print_decimal(total >> 20);
  print(" MiB\n", 7);

  unsigned count = memory_region_count();

  for (unsigned i = first; i < count && i < first + PAGE_SIZE; ++i) {
    const memory_map_entry *region = memory_region_at(i);
    cursor = (8 + i - first) * WIDTH;
    print("Range [", 7);
    print_hex(region->base);
    print(" : ", 7);
    print_hex(range_end(region));
    print("] status: ", 7);
    unsigned type = region_type(region);
    print(types[type].name, types[type].color);
  }
  cursor = 21 * WIDTH;
  screen_copy();
}

void kernel_main(uint32_t magic, uint32_t boot_info_address) {
  total = summarize_map(magic, boot_info_address);
  build_graph();
  unsigned first = 0;
  show_mem_page(first);
}
