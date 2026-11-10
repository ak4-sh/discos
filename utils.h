#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>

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

#define WIDTH 80
#define HEIGHT 25
#define PAGE_SIZE 12
#define MAX_REGIONS 128

static const struct {
  const char *name;
  uint8_t color, priority;
} types[] = {
    {"USABLE", 2, 1},   {"RESERVED", 4, 4},   {"ACPI RECLAIMABLE", 1, 2},
    {"ACPI NVS", 5, 3}, {"BAD/OTHER", 15, 5},
};

/* Multiboot 1 fields through mmap_addr, which is at byte offset 48. */
/* Keep pointers into GRUB's variable-length map; never modify its records. */
static uint16_t screen[WIDTH * HEIGHT], graph[WIDTH];
static unsigned cursor;

static void screen_copy(void) {
  volatile uint16_t *vga = (volatile uint16_t *)0xB8000;
  for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
    vga[i] = screen[i];
}

static void clear_screen(void) {
  for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
    screen[i] = 0x0720;
  cursor = 0;
}

static void put_character(uint8_t character, uint8_t color) {
  if (character == '\n')
    cursor = (cursor / WIDTH + 1) * WIDTH;
  else if (cursor < WIDTH * HEIGHT)
    screen[cursor++] = ((uint16_t)color << 8) | character;
}

static void print(const char *text, unsigned color) {
  while (*text)
    put_character((uint8_t)*text++, color);
}

static uint8_t in_byte(uint16_t port) {
  uint8_t value;
  __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
  return value;
}

static unsigned read_key(void) {
  /* Poll set-1 PS/2 scan codes with interrupts disabled. */
  unsigned extended = 0;
  for (;;) {
    uint8_t status = in_byte(0x64);
    if (!(status & 1))
      continue;
    uint8_t key = in_byte(0x60);
    if (status & 0xE0) /* Mouse data, timeout, or parity error. */
      continue;
    if (key == 0xE0 || key == 0xE1) {
      extended = 1;
      continue;
    }
    if (extended) {
      extended = 0;
      continue;
    }
    switch (key) {
    case 0x31:
      return 'n';
    case 0x19:
      return 'p';
    case 0x39:
      return ' ';
    default:
      break; /* Includes key-release codes. */
    }
  }
}

static void print_decimal(uint64_t value) {
  char digits[21];
  uint32_t end = 20;
  digits[end] = '\0';
  do {
    uint64_t quotient = 0;
    uint32_t remainder = 0;
    for (int bit = 63; bit >= 0; --bit) {
      remainder = remainder * 2 + (uint32_t)((value >> bit) & 1);
      if (remainder >= 10) {
        remainder -= 10;
        quotient |= 1ULL << bit;
      }
    }
    digits[--end] = (char)('0' + remainder);
    value = quotient;
  } while (value);
  print(&digits[end], 7);
}

static void print_hex(uint64_t value) {
  char text[19] = "0x0000000000000000";
  const char *digits = "0123456789ABCDEF";
  for (int i = 17; i >= 2; --i) {
    text[i] = digits[(uint32_t)value & 15];
    value >>= 4;
  }
  /* Suppress leading zeroes to keep typical ranges on one line. */
  uint32_t first = 2;
  while (first < 17 && text[first] == '0')
    ++first;
  print("0x", 7);
  print(&text[first], 7);
}

static void fatal(const char *message) {
  clear_screen();
  print(message, 4);
  screen_copy();
  for (;;)
    __asm__ volatile("cli; hlt");
}
#endif
