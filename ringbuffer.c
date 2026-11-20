#include "ringbuffer.h"
#include <stddef.h>

uint8_t rb_init(RingBuffer *rb, size_t capacity, size_t element_size,
                void *buffer) {
  rb->buffer = buffer;

  rb->capacity = capacity + 1;
  rb->element_size = element_size;
  rb->head = 0;
  rb->tail = 0;
  return 0;
}

int bool_copy(const void *item, void *buffer, size_t item_size, size_t offset) {
  const uint8_t *s = (const uint8_t *)item;
  uint8_t *d = (uint8_t *)buffer + offset;

  for (size_t i = 0; i < item_size; i++) {
    d[i] = s[i];
  }
  return 0;
}

uint8_t rb_is_full(const RingBuffer *rb) {
  return ((rb->head + 1) % rb->capacity) == rb->tail;
}

/*
 * Check if ringbuffer is empty
 * */
uint8_t rb_is_empty(const RingBuffer *rb) { return rb->head == rb->tail; }

/*
 * Push value to generic ringbuffer
 * */
int push(RingBuffer *rb, const void *item) {
  if (rb_is_full(rb))
    return -1;

  size_t offset = rb->head * rb->element_size;
  bool_copy(item, rb->buffer, rb->element_size, offset);

  rb->head = ((rb->head + 1) % rb->capacity);
  return 0;
}

/*
 * Pop value from ringbuffer into specified pointer
 * */
int pop(RingBuffer *rb, void *res) {
  if (rb_is_empty(rb)) {
    return -1;
  }

  size_t offset = rb->tail * rb->element_size;
  const uint8_t *source_element = (const uint8_t *)rb->buffer + offset;
  bool_copy(source_element, res, rb->element_size, 0);
  rb->tail = (rb->tail + 1) % rb->capacity;

  return 0;
}
