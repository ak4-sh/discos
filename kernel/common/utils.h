#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>

#define WIDTH 80
#define HEIGHT 25
#define PAGE_SIZE 12
#define MAX_REGIONS 128

typedef struct __attribute__((packed)) {
  uint32_t flags, mem_lower, mem_upper, boot_device, cmdline;
  uint32_t mods_count, mods_addr;
  uint32_t symbols[4];
  uint32_t mmap_length, mmap_addr;
} multiboot_info;

typedef struct __attribute__((packed)) {
  uint32_t size; /* Record length excluding this size field. */
  uint64_t base, length;
  uint32_t type;
} memory_map_entry;

void screen_copy(void);

void clear_screen(void);

void set_cursor(unsigned position);

void put_character(uint8_t character, uint8_t color);

void print(const char *text, unsigned color);

uint8_t inb(uint16_t port);

unsigned read_key(void);

void print_decimal(uint64_t value);

void print_hex(uint64_t value);

_Noreturn void fatal(const char *message);

void outb(uint16_t port, uint8_t val);

extern int _check_fpu(void);

extern uint64_t _check_tst(void);
void print_decimal_colored(uint64_t value, uint8_t color);

void enable_cursor(void);

#endif
