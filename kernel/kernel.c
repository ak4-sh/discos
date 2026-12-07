#include "arch/x86/interrupts.h"
#include "common/utils.h"
#include "drivers/keyboard.h"
#include "fs/filesystem.h"
#include "memory/kernel_allocator.h"
#include "memory/mem_utils.h"
#include "memory/pmm.h"
#include "memory/vmm.h"
#include "sched/scheduling.h"
#include "sched/threading.h"
#ifdef RAMDISK_TEST
#include "test_file.h"
#endif
#include "user_img_metadata.h"
#include <stddef.h>
#include <stdint.h>

extern char stack_top[];

static GdtEntry gdt_table[6];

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
  pmm_init();
  build_graph();
  unsigned first = 0;
}

void setup_gdt() {
  init_gdt(gdt_table, (uint32_t)(uintptr_t)stack_top);

  const Gdtr gdtr = {
      .limit = sizeof(gdt_table) - 1,
      .base = (uint32_t)(uintptr_t)gdt_table,
  };
  _setup_gdt(&gdtr);

  uint16_t selector = 0x28;
  __asm__ volatile("ltr %0" : : "r"(selector) : "memory");
}

void start_interrupts() {
  _setup_pic();
  init_pit();
}

void thread_oneshot_func(void *arg) {
  // some dummy work
  const Thread *thread = get_curr_running_thread();
  const ThreadMetadata_t *metadata = &thread->args->metadata;
  uint8_t color = 10 + (uint8_t)thread->thread_id;
  __asm__ volatile("cli" ::: "memory");
  const uint64_t tick = get_ticks();
  set_cursor(*(unsigned *)arg * WIDTH);
  print("<", 7);
  print("tick: ", 7);
  print_decimal_colored(tick, color);
  print(", TID: ", 7);
  print_decimal_colored(thread->thread_id, color);
  print(", Type:  Small worker, run and exit immediately", 7);
  print(", Priority: ", 7);
  print_decimal_colored(thread->rr_priority, color);
  print(">", 7);
  set_cursor(2 * WIDTH);
  print("Active thread: ", 7);
  print_decimal_colored(thread->thread_id, color);
  screen_copy();
  __asm__ volatile("sti" ::: "memory");
}

void thread_printer(void *arg) {
  const Thread *thread = get_curr_running_thread();
  const ThreadMetadata_t *metadata = &thread->args->metadata;
  uint8_t color = 10 + (uint8_t)thread->thread_id;

  // we wnat to avoid a race for control
  // of the cursor

  for (;;) {

    __asm__ volatile("cli" ::: "memory");
    const uint64_t tick = get_ticks();
    set_cursor(*(unsigned *)arg * WIDTH);
    print("<", 7);
    print("tick: ", 7);
    print_decimal_colored(tick, color);
    print(", TID: ", 7);
    print_decimal_colored(thread->thread_id, color);
    print(", Priority: ", 7);
    print_decimal_colored(thread->rr_priority, color);
    print(">", 7);
    set_cursor(2 * WIDTH);
    print("Active thread: ", 7);
    print_decimal_colored(thread->thread_id, color);
    screen_copy();
    __asm__ volatile("sti" ::: "memory");
    __asm__ volatile("pause");
  }
}

void launch_demo(void) {
  clear_screen();
  print("Scheduler demo", 7);
  screen_copy();

  static int rows[] = {4, 6, 8, 10, 12, 14};

  static ThreadArgs_t args[] = {
      {.args = &rows[0],
       .priority = LOW,
       .metadata = {.cost = 10, .period = 0}},
      {.args = &rows[1],
       .priority = LOW,
       .metadata = {.cost = 10, .period = 200}},
      {.args = &rows[2],
       .priority = MEDIUM,
       .metadata = {.cost = 20, .period = 600}},
      {.args = &rows[3],
       .priority = MEDIUM,
       .metadata = {.cost = 20, .period = 600}},
      {.args = &rows[4],
       .priority = HIGH,
       .metadata = {.cost = 60, .period = 2000}},
      {.args = &rows[5],
       .priority = HIGH,
       .metadata = {.cost = 80, .period = 1800}},
  };
  if (thread_create(thread_oneshot_func, &args[0]) < 0)
    fatal("failed to create first thread");
  if (thread_create(thread_printer, &args[1]) < 0)
    fatal("failed to create second thread");
  if (thread_create(thread_printer, &args[2]) < 0)
    fatal("failed to create third thread");
  if (thread_create(thread_printer, &args[3]) < 0)
    fatal("failed to create fourth thread");
  if (thread_create(thread_printer, &args[4]) < 0)
    fatal("failed to create fourth thread");
  if (thread_create(thread_printer, &args[5]) < 0)
    fatal("failed to create fourth thread");
}

#ifndef RAMDISK_TEST
static void unused_user_func(void *arg) { (void)arg; }
#endif

void kernel_main(uint32_t magic, uint32_t boot_info_address) {
  init(magic, boot_info_address);
  setup_gdt();
  idt_init();
  vmm_init();
  if (kmalloc_init())
    fatal("kmalloc setup failed");

  start_interrupts();

  if (_check_fpu() != 0) {
    fatal("no fpu found");
  }

  scheduler_init();
  OpenFileTable *t = NULL;
  if (openfile_table_init(&t, 128))
    fatal("failed to initialise open file table");

  if (t == NULL)
    fatal("error in setting up open file table");

  filesystem_init(t);
  set_cursor((2) * WIDTH);
  print("File system initialised successfully\n", 7);
  screen_copy();
  static ThreadArgs_t user_args = {
      .priority = MEDIUM,
      .metadata = {.cost = 100, .period = 1000},
  };

  if (vmm_alloc_at(USER_IMAGE_BASE, USER_IMAGE_PAGES,
                   PAGE_USER | PAGE_WRITABLE))
    fatal("failed to allocate user image");

  extern const unsigned char user_image_blob_start[];
  extern const unsigned char user_image_blob_end[];

  size_t bytes =
      (uintptr_t)user_image_blob_end - (uintptr_t)user_image_blob_start;

  if (bytes > USER_IMAGE_SIZE)
    fatal("user binary exceeds image allocation");

  unsigned char *destination = (unsigned char *)(uintptr_t)USER_IMAGE_BASE;

  for (size_t i = 0; i < bytes; ++i)
    destination[i] = user_image_blob_start[i];

  if (user_thread_create((ThreadFunction)(uintptr_t)USER_ENTRY, &user_args,
                         USER_THREAD_RETURN) < 0)
    fatal("failed to create user thread");
}
