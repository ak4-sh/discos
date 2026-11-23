#include "ringbuffer.h"
#include <stdbool.h>
#include <stddef.h>

bool rb_init(RingBuffer *rb, size_t capacity, size_t element_size, void *buffer,
             RingbufferElementType type) {
  rb->buffer = buffer;

  rb->capacity = capacity + 1;
  rb->element_size = element_size;
  rb->head = 0;
  rb->tail = 0;
  rb->type = THREAD;
  return true;
}

int bool_copy(const void *item, void *buffer, size_t item_size, size_t offset) {
  const uint8_t *s = (const uint8_t *)item;
  uint8_t *d = (uint8_t *)buffer + offset;

  for (size_t i = 0; i < item_size; i++) {
    d[i] = s[i];
  }
  return 0;
}

bool rb_is_full(const RingBuffer *rb) {
  return ((rb->head + 1) % rb->capacity) == rb->tail;
}

/*
 * Check if ringbuffer is empty
 * */
bool rb_is_empty(const RingBuffer *rb) { return rb->head == rb->tail; }

/*
 * Push value to generic ringbuffer
 * */
bool push(RingBuffer *rb, const void *item) {
  if (rb_is_full(rb))
    return true;

  size_t offset = rb->head * rb->element_size;
  bool_copy(item, rb->buffer, rb->element_size, offset);

  rb->head = ((rb->head + 1) % rb->capacity);
  return false;
}

bool peek(RingBuffer *rb, void *res) {
  if (rb_is_empty(rb)) {
    return true;
  }

  size_t offset = rb->tail * rb->element_size;
  const uint8_t *source_element = (const uint8_t *)rb->buffer + offset;
  bool_copy(source_element, res, rb->element_size, 0);

  return false;
}
/*
 * Pop value from ringbuffer into specified pointer
 * */
bool pop(RingBuffer *rb, void *res) {
  bool err = peek(rb, res);
  if (err != true) {
    rb->tail = (rb->tail + 1) % rb->capacity;
    return false;
  } else
    return true;
}
