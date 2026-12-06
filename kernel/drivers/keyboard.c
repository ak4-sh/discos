#include "common/ringbuffer.h"
#include "common/utils.h"
#include "memory/kernel_allocator.h"

uint8_t scancodes[129];
RingBuffer irq1_buf = {};

void keyboard_init(void) {
  rb_init(&irq1_buf, (size_t)128, sizeof(uint8_t), scancodes, UINT8);
}

void keyboard_handle_irq(void) {
  uint8_t status = inb(0x64);

  if (!(status & 0x01))
    return;

  uint8_t scancode = inb(0x60);

  if (!(status & 0xC0))
    (void)push(&irq1_buf, &scancode);
}
