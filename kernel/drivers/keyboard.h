#ifndef KEYBOARD_H
#define KEYBOARD_H
#include "common/ringbuffer.h"
#include "sched/threading.h"

void keyboard_handle_irq(void);
void keyboard_init(void);
void eat_input_queue(RingBuffer *b);
char keyboard_read_char(void);

typedef struct Keyboard Keyboard;

#endif
