#include "keyboard.h"
#include "common/ringbuffer.h"
#include "common/utils.h"
#include "memory/vmm.h"
#include "sched/scheduling.h"
#include "sched/threading.h"
#include <stdbool.h>

#define EXTENDED 0xE0
#define L_SHIFT 0x2A
#define R_SHIFT 0x36
#define CAPSLOCK 0x3A

#define EXTENDED 0xE0

typedef struct Keyboard {
  bool l_shift;
  bool r_shift;
  bool caps;
  bool caps_lock;
  bool caps_down;
  bool extended; // Received 0xE0
} Keyboard;

uint8_t scancodes[129];
RingBuffer irq1_buf = {0};

char decoded_buf[129];
RingBuffer rb = {0};
Keyboard kb = {0};

static Thread *wait_storage[MAX_THREADS + 1];
static RingBuffer keyboard_waiters;

static const char lookup_table[128] = {
    [0x01] = '\x1B', [0x02] = '1', [0x03] = '2',  [0x04] = '3',  [0x05] = '4',
    [0x06] = '5',    [0x07] = '6', [0x08] = '7',  [0x09] = '8',  [0x0A] = '9',
    [0x0B] = '0',    [0x0C] = '-', [0x0D] = '=',  [0x0E] = '\b', [0x0F] = '\t',

    [0x10] = 'q',    [0x11] = 'w', [0x12] = 'e',  [0x13] = 'r',  [0x14] = 't',
    [0x15] = 'y',    [0x16] = 'u', [0x17] = 'i',  [0x18] = 'o',  [0x19] = 'p',
    [0x1A] = '[',    [0x1B] = ']', [0x1C] = '\n',

    [0x1E] = 'a',    [0x1F] = 's', [0x20] = 'd',  [0x21] = 'f',  [0x22] = 'g',
    [0x23] = 'h',    [0x24] = 'j', [0x25] = 'k',  [0x26] = 'l',  [0x27] = ';',
    [0x28] = '\'',   [0x29] = '`', [0x2B] = '\\',

    [0x2C] = 'z',    [0x2D] = 'x', [0x2E] = 'c',  [0x2F] = 'v',  [0x30] = 'b',
    [0x31] = 'n',    [0x32] = 'm', [0x33] = ',',  [0x34] = '.',  [0x35] = '/',
    [0x39] = ' ',
};

static const char shifted_symbols[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0A] = '(', [0x0B] = ')',
    [0x0C] = '_', [0x0D] = '+', [0x1A] = '{', [0x1B] = '}', [0x27] = ':',
    [0x28] = '"', [0x29] = '~', [0x2B] = '|', [0x33] = '<', [0x34] = '>',
    [0x35] = '?',
};

bool add_to_waitqueue(Thread *t) { return push(&keyboard_waiters, &t); }

bool pop_from_waitqueue(Thread **res) {
  if (pop(&keyboard_waiters, res))
    return true;

  return false;
}

void keyboard_init(void) {
  rb_init(&irq1_buf, (size_t)128, sizeof(uint8_t), scancodes, UINT8);
  rb_init(&rb, (size_t)128, sizeof(uint8_t), decoded_buf, CHAR);
  rb_init(&keyboard_waiters, MAX_THREADS, sizeof(Thread *), wait_storage,
          THREAD);
}

void keyboard_handle_irq(void) {
  uint8_t status = inb(0x64);

  if (!(status & 0x01))
    return;

  uint8_t scancode = inb(0x60);

  if (!(status & 0xC0))
    (void)push(&irq1_buf, &scancode);

  eat_input_queue(&rb);
}

void eat_input_queue(RingBuffer *b) {
  uint8_t code;
  char c;
  bool shift, extended, released;

  while (!rb_is_empty(&irq1_buf)) {
    if (pop(&irq1_buf, &code))
      return;

    if (code == EXTENDED) {
      kb.extended = true;
      continue;
    }

    extended = kb.extended;
    kb.extended = false;

    released = (code & 0x80u) != 0;
    code &= 0x7Fu;

    if (code == L_SHIFT && !extended) {
      kb.l_shift = !released;
      continue;
    }

    if (code == R_SHIFT && !extended) {
      kb.r_shift = !released;
      continue;
    }

    if (code == CAPSLOCK && !extended) {
      if (released) {
        kb.caps_down = false;
      } else if (!kb.caps_down) {
        kb.caps_lock = !kb.caps_lock;
        kb.caps_down = true;
      }
      continue;
    }

    if (released || extended || code >= sizeof lookup_table)
      continue;

    c = lookup_table[code];
    if (c == '\0')
      continue;

    shift = kb.l_shift || kb.r_shift;

    if (c >= 'a' && c <= 'z') {
      if (shift ^ kb.caps_lock)
        c = (char)(c - 'a' + 'A');
    } else if (shift && shifted_symbols[code] != '\0') {
      c = shifted_symbols[code];
    }
    if (!push(b, &c)) {
      Thread *waiter;

      if (!pop(&keyboard_waiters, &waiter))
        wake(waiter);
    }
  }
}

char keyboard_read_char(void) {
  uint32_t flags = irq_save();
  char c;

  while (pop(&rb, &c)) {
    Thread *current = get_curr_running_thread();

    if (push(&keyboard_waiters, &current))
      fatal("keyboard wait queue full");

    block_curr_thread();
  }

  irq_restore(flags);
  return c;
}
