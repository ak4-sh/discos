#include "keyboard.h"
#include "common/ringbuffer.h"
#include "common/utils.h"
#include "memory/vmm.h"
#include "sched/scheduling.h"
#include "sched/threading.h"
#include <stdbool.h>

#define RELEASE 0xF0
#define EXTENDED 0xE0
#define R_SHIFT 0x59
#define CAPSLOCK 0x58
#define L_SHIFT 0x12

typedef struct Keyboard {
  bool l_shift;
  bool r_shift;
  bool caps;
  bool caps_lock;
  bool caps_down;
  bool release_pending; // Received 0xF0
  bool extended;        // Received 0xE0
} Keyboard;

uint8_t scancodes[129];
RingBuffer irq1_buf = {0};

char decoded_buf[129];
RingBuffer rb = {0};
Keyboard kb = {0};

static Thread *wait_storage[MAX_THREADS + 1];
static RingBuffer keyboard_waiters;

static const char lookup_table[128] = {
    [0x0D] = '\t',   [0x0E] = '`',

    [0x15] = 'q',    [0x16] = '1',  [0x1A] = 'z', [0x1B] = 's',
    [0x1C] = 'a',    [0x1D] = 'w',  [0x1E] = '2',

    [0x21] = 'c',    [0x22] = 'x',  [0x23] = 'd', [0x24] = 'e',
    [0x25] = '4',    [0x26] = '3',  [0x29] = ' ', [0x2A] = 'v',
    [0x2B] = 'f',    [0x2C] = 't',  [0x2D] = 'r', [0x2E] = '5',

    [0x31] = 'n',    [0x32] = 'b',  [0x33] = 'h', [0x34] = 'g',
    [0x35] = 'y',    [0x36] = '6',  [0x3A] = 'm', [0x3B] = 'j',
    [0x3C] = 'u',    [0x3D] = '7',  [0x3E] = '8',

    [0x41] = ',',    [0x42] = 'k',  [0x43] = 'i', [0x44] = 'o',
    [0x45] = '0',    [0x46] = '9',  [0x49] = '.', [0x4A] = '/',
    [0x4B] = 'l',    [0x4C] = ';',  [0x4D] = 'p', [0x4E] = '-',

    [0x52] = '\'',   [0x54] = '[',  [0x55] = '=', [0x5A] = '\n',
    [0x5B] = ']',    [0x5D] = '\\',

    [0x66] = '\b',
    [0x76] = '\x1B', // Escape
};

static const char shifted_symbols[128] = {
    [0x0E] = '~', [0x16] = '!', [0x1E] = '@', [0x25] = '$', [0x26] = '#',
    [0x2E] = '%', [0x36] = '^', [0x3D] = '&', [0x3E] = '*', [0x41] = '<',
    [0x45] = ')', [0x46] = '(', [0x49] = '>', [0x4A] = '?', [0x4C] = ':',
    [0x4E] = '_', [0x52] = '"', [0x54] = '{', [0x55] = '+', [0x5B] = '}',
    [0x5D] = '|',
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

    if (code == RELEASE) {
      kb.release_pending = true;
      continue;
    }

    if (code == EXTENDED) {
      kb.extended = true;
      continue;
    }

    released = kb.release_pending;
    extended = kb.extended;
    kb.release_pending = false;
    kb.extended = false;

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
