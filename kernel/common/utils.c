#include "utils.h"
static uint16_t screen[WIDTH * HEIGHT];
static unsigned cursor;

// match the hardware cursor position
// to our internally tracked cursor
static void update_hardware_cursor(void) {
  outb(0x3D4, 0x0F); // Select cursor low-byte register
  outb(0x3D5, (uint8_t)(cursor & 0xFF));

  outb(0x3D4, 0x0E); // Select cursor high-byte register
  outb(0x3D5, (uint8_t)(cursor >> 8));
}

void enable_cursor(void) {
  // Cursor start scanline, clear disable bit
  outb(0x3D4, 0x0A);
  outb(0x3D5, 14);

  // Cursor end scanline
  outb(0x3D4, 0x0B);
  outb(0x3D5, 15);
}

void screen_copy(void) {
  volatile uint16_t *vga = (volatile uint16_t *)0xB8000;

  for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
    vga[i] = screen[i];
  update_hardware_cursor();
}
void clear_screen(void) {
  for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
    screen[i] = 0x0720;
  cursor = 0;
}

void set_cursor(unsigned position) { cursor = position; }

void put_character(uint8_t character, uint8_t color) {
  if (character == '\n')
    cursor = (cursor / WIDTH + 1) * WIDTH;
  else if (character == '\b') {
    if (cursor > 0 && cursor <= WIDTH * HEIGHT) {
      cursor--;
      screen[cursor] = ((uint16_t)color << 8) | ' ';
    }
  } else if (cursor < WIDTH * HEIGHT)
    screen[cursor++] = ((uint16_t)color << 8) | character;
}

void print(const char *text, unsigned color) {
  while (*text)
    put_character((uint8_t)*text++, color);
}

uint8_t inb(uint16_t port) {
  uint8_t value;
  __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
  return value;
}

void outb(uint16_t port, uint8_t val) {
  __asm__ volatile("outb %b0, %w1" : : "a"(val), "Nd"(port) : "memory");
}

uint16_t inw(uint16_t port) {
  uint16_t value;
  __asm__ volatile("inw %w1, %0" : "=a"(value) : "Nd"(port));
  return value;
}

void outw(uint16_t port, uint16_t val) {
  __asm__ volatile("outw %0, %w1" : : "a"(val), "Nd"(port) : "memory");
}

uint32_t inl(uint16_t port) {
  uint32_t value;
  __asm__ volatile("inl %w1, %0" : "=a"(value) : "Nd"(port));
  return value;
}

void outl(uint16_t port, uint32_t val) {
  __asm__ volatile("outl %0, %w1" : : "a"(val), "Nd"(port) : "memory");
}

unsigned read_key(void) {
  /* Poll set-1 PS/2 scan codes with interrupts disabled. */
  unsigned extended = 0;
  for (;;) {
    uint8_t status = inb(0x64);
    if (!(status & 1))
      continue;
    uint8_t key = inb(0x60);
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

void print_decimal_colored(uint64_t value, uint8_t color) {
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
  print(&digits[end], color);
}

void print_decimal(uint64_t value) {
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

void print_hex(uint64_t value) {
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

void fatal(const char *message) {
  clear_screen();
  print(message, 4);
  screen_copy();
  for (;;)
    __asm__ volatile("cli; hlt");
}
