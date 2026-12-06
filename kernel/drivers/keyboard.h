#ifndef KEYBOARD_H
#define KEYBOARD_H
#include "common/ringbuffer.h"

void keyboard_handle_irq(void);
void keyboard_init(void);
void eat_input_queue(RingBuffer *b);
typedef struct Keyboard Keyboard;

#endif
