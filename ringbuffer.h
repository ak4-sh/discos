#ifndef RINGBUFFER_H
#define RINGBUFFER_H
#include <stddef.h>
#include <stdint.h>

typedef enum {
  UINT8,
  CHAR,
} RingbufferElementType;

typedef struct {
  void *buffer;
  size_t head;
  size_t tail;
  size_t capacity;
  size_t element_size;
  char *id;
  RingbufferElementType type;
} RingBuffer;

uint8_t rb_init(RingBuffer *rb, size_t capacity, size_t element_size,
                void *buffer);
uint8_t rb_is_full(const RingBuffer *rb);
uint8_t rb_is_empty(const RingBuffer *rb);
int push(RingBuffer *rb, const void *item);
int pop(RingBuffer *rb, void *res);

#endif
