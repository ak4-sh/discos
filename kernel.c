#include <stdint.h>

/* Multiboot 1 fields through mmap_addr, which is at byte offset 48. */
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

/* Keep pointers into GRUB's variable-length map; never modify its records. */
static const memory_map_entry *regions[MAX_REGIONS];
static unsigned region_count;
static uint64_t total, ram_last;
static unsigned scale;
static uint16_t screen[WIDTH * HEIGHT], graph[WIDTH];
static unsigned cursor;

static const struct {
  const char *name;
  uint8_t color, priority;
} types[] = {
    {"USABLE", 2, 1},   {"RESERVED", 4, 4},   {"ACPI RECLAIMABLE", 1, 2},
    {"ACPI NVS", 5, 3}, {"BAD/OTHER", 15, 5},
};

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

static unsigned region_type(const memory_map_entry *region) {
  return region->type >= 1 && region->type <= 4 ? region->type - 1 : 4;
}

/* Only call for nonempty, validated entries. Ends are inclusive. */
static uint64_t range_end(const memory_map_entry *region) {
  return region->base + (region->length - 1);
}

static void summarize_map(uint32_t magic, uint32_t boot_info_address) {
  region_count = 0;
  total = ram_last = 0;
  if (magic != 0x2BADB002u || !boot_info_address ||
      boot_info_address > UINT32_MAX - sizeof(multiboot_info))
    fatal("Invalid Multiboot boot information.");
  const multiboot_info *info =
      (const multiboot_info *)(uintptr_t)boot_info_address;
  if (!(info->flags & (1u << 6)) || !info->mmap_length)
    fatal("No detailed memory map supplied by GRUB.");

  uint64_t address = info->mmap_addr;
  uint64_t end = address + info->mmap_length;
  if (!address || end > 0x100000000ULL)
    fatal("Invalid memory map address.");
  while (address < end) {
    if (end - address < sizeof(memory_map_entry))
      fatal("Truncated memory map.");
    const memory_map_entry *entry =
        (const memory_map_entry *)(uintptr_t)address;
    uint64_t step = (uint64_t)entry->size + sizeof(entry->size);
    if (entry->size < 20 || step > end - address ||
        (entry->length && entry->length - 1 > UINT64_MAX - entry->base))
      fatal("Invalid memory map entry.");
    /* Empty records have no inclusive endpoint and do not occupy a page. */
    if (entry->length) {
      if (region_count == MAX_REGIONS)
        fatal("GRUB memory map exceeds the 128-region capacity.");
      regions[region_count++] = entry;
      if (entry->type == 1) {
        if (entry->length > UINT64_MAX - total)
          fatal("Usable memory total overflow.");
        total += entry->length;
        if (range_end(entry) > ram_last)
          ram_last = range_end(entry);
      }
    }
    address += step;
  }
  if (!total)
    fatal("No usable memory supplied by GRUB.");
}

static void build_graph(void) {
  /* Volatile initialization avoids a compiler-generated libc memset call. */
  volatile uint8_t priorities[WIDTH];
  scale = 0;
  while ((ram_last >> scale) >= WIDTH)
    ++scale;
  for (unsigned col = 0; col < WIDTH; ++col) {
    priorities[col] = 0;
    graph[col] = 0x0720;
  }
  for (unsigned i = 0; i < region_count; ++i) {
    const memory_map_entry *region = regions[i];
    if (region->base > ram_last)
      continue;
    uint64_t end = range_end(region);
    if (end > ram_last)
      end = ram_last;
    unsigned type = region_type(region);
    for (unsigned col = (unsigned)(region->base >> scale);
         col <= (unsigned)(end >> scale); ++col) {
      if (types[type].priority > priorities[col]) {
        priorities[col] = types[type].priority;
        graph[col] = ((uint16_t)types[type].color << 8) | 0xDB;
      }
    }
  }
}

static void show_page(unsigned first) {
  clear_screen();
  print("MemOS: Welcome *** System Memory is: ", 7);
  print_decimal(total >> 20);
  print(" MiB\nLegend: ", 7);
  for (unsigned i = 0; i < 5; ++i) {
    print(types[i].name, types[i].color);
    put_character(' ', 7);
  }
  print("\nRAM-focused map; higher reserved mappings appear in the list below.",
        7);
  for (unsigned col = 0; col < WIDTH; ++col)
    screen[4 * WIDTH + col] = graph[col];
  cursor = 5 * WIDTH;
  print("RAM zone [", 7);
  print_hex(0);
  print(" : ", 7);
  print_hex(ram_last);
  print("]\nScale: 2^", 7);
  print_decimal(scale);
  print(" bytes/column; boundary columns may contain mixed types.", 7);

  for (unsigned i = first; i < region_count && i < first + PAGE_SIZE; ++i) {
    const memory_map_entry *region = regions[i];
    cursor = (8 + i - first) * WIDTH;
    /* Compact labels leave room for two full 64-bit addresses in 80 columns. */
    print("Range [", 7);
    print_hex(region->base);
    print(" : ", 7);
    print_hex(range_end(region));
    print("] status: ", 7);
    unsigned type = region_type(region);
    print(types[type].name, types[type].color);
  }
  cursor = 21 * WIDTH;
  print("Page ", 7);
  print_decimal(first / PAGE_SIZE + 1);
  print(" of ", 7);
  print_decimal((region_count + PAGE_SIZE - 1) / PAGE_SIZE);
  cursor = 22 * WIDTH;
  print("N/Space: next page   P: previous page (range ends inclusive).", 7);
  cursor = 23 * WIDTH;
  print("Blank graph columns: unreported addresses or beyond the RAM zone.", 7);
  screen_copy();
}

void kernel_main(uint32_t magic, uint32_t boot_info_address) {
  summarize_map(magic, boot_info_address);
  build_graph();
  unsigned first = 0;
  show_page(first);
  for (;;) {
    unsigned key = read_key();
    if ((key == 'n' || key == ' ') && first + PAGE_SIZE < region_count)
      first += PAGE_SIZE;
    else if (key == 'p' && first)
      first -= PAGE_SIZE;
    else
      continue;
    show_page(first);
  }
}
