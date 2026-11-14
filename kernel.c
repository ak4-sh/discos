#include "interrupts.h"
#include "mem_utils.h"
#include "priority_queue.h"
#include "utils.h"
#include <stdint.h>

static Thread threads[MAX_THREADS];
static Thread *ready_heap[MAX_THREADS];
static unsigned ready_count;
static GdtEntry gdt_table[3];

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
    set_cursor((3 + i - first) * WIDTH);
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
    print("USABLE", 2);
  }
  set_cursor(17 * WIDTH);
  screen_copy();
}

static int check_intr_enabled(void) {
  uint32_t flags;
  __asm__ volatile("pushfl; popl %0" : "=r"(flags));
  return (flags & (1u << 9)) != 0;
}

void init(uint32_t magic, uint32_t boot_info_address) {
  summarize_map(magic, boot_info_address);
  build_graph();
  unsigned first = 0;
  show_mem_page(first);
}

void setup_gdt() {
  init_gdt(gdt_table);

  const Gdtr gdtr = {
      .limit = sizeof(gdt_table) - 1,
      .base = (uint32_t)(uintptr_t)gdt_table,
  };
  _setup_gdt(&gdtr);
}

void start_interrupts() {
  if (check_intr_enabled()) {
    print("IDT loaded, and maskable interrupts are enabled\n", 7);
  } else
    print("IDT loaded and maskable interrupts are disabled\n", 7);

  screen_copy();

  _setup_pic();
  print("PIC setup complete\n", 7);
  screen_copy();
  init_pit();
  print("PIT enabled and setup\n", 7);
  screen_copy();
}

void kernel_main(uint32_t magic, uint32_t boot_info_address) {
  init(magic, boot_info_address);
  idt_init();
  setup_gdt();
  start_interrupts();

  if (_check_fpu() == 0) {
    print("FPU detected\n", 7);
  }
  screen_copy();
}
