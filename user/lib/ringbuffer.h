#ifndef RINGBUFFER_H
#define RINGBUFFER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { UINT8, CHAR, THREAD } RingbufferElementType;

typedef struct {
  void *buffer;
  size_t head;
  size_t tail;
  size_t capacity;
  size_t element_size;
  char *id;
  RingbufferElementType type;
} RingBuffer;

bool rb_init(RingBuffer *rb, size_t capacity, size_t element_size, void *buffer,
             RingbufferElementType type);
bool rb_is_full(const RingBuffer *rb);
bool rb_is_empty(const RingBuffer *rb);
bool push(RingBuffer *rb, const void *item);
bool pop(RingBuffer *rb, void *res);
bool peek(RingBuffer *rb, void *res);

#endif
