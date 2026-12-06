#include "ringbuffer.h"
#include <stdbool.h>
#include <stddef.h>

/*
 * @brief Initialise a newly created ringbuffer
 *
 *
 * @param[in] rb Pointer to the ringbuffer
 * @param[in] capacity Allocated capacity for the ringbuffer
 * @param[in] element_size Specify size of each ringbuffer element
 * @param[in] buffer Backing generic buffer for the ringbuffer
 * @param[in] type Enum choice for ringbuffer element type
 * */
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

/*
 * @brief Copy a passed value into a buffer byte-by-byte
 *
 * @params[in] item Item to be copied into array
 * @params[in] buffer Destination array
 * @params[in] item_size Size of item to be copied
 * @params[in] offset Buffer offset to write the item
 *
 * @return 0 if copied successfully
 * */
int bool_copy(const void *item, void *buffer, size_t item_size, size_t offset) {
  const uint8_t *s = (const uint8_t *)item;
  uint8_t *d = (uint8_t *)buffer + offset;

  for (size_t i = 0; i < item_size; i++) {
    d[i] = s[i];
  }
  return 0;
}

/*
 * @brief helper to check if a ringbuffer is full
 *
 * @params[in] rb Pointer to ringbuffer
 *
 * @return True if full, false otherwise
 * */
bool rb_is_full(const RingBuffer *rb) {
  return ((rb->head + 1) % rb->capacity) == rb->tail;
}

/*
 * @brief helper to check if ringbuffer is empty
 *
 * @params[in] rb Pointer to ringbuffer
 *
 * @return True if empty, false otherwise
 * */
bool rb_is_empty(const RingBuffer *rb) { return rb->head == rb->tail; }

/*
 * @brief Push element to ringbuffer
 *
 * @params[in] rb Ringbuffer to be updated
 * @params[in] item Element to be pushed
 *
 * @return True if failed, false otherwise
 * */
bool push(RingBuffer *rb, const void *item) {
  if (rb_is_full(rb))
    return true;

  size_t offset = rb->head * rb->element_size;
  bool_copy(item, rb->buffer, rb->element_size, offset);

  rb->head = ((rb->head + 1) % rb->capacity);
  return false;
}

/*
 * @brief Peek in a ringbuffer and return
 * a deep copy of the element
 *
 * Callers can safely modify the returned value,
 * since we return a deep copy
 *
 * @params[in] rb Ringbuffer to be peeked
 * @params[out] res Pointer to store result
 *
 * @return True if ringbuffer is empty or an error happens, False otherwise
 * */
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
 * @brief Pop element from ringbuffer into given pointer
 *
 * @params[in] rb Ringbuffer to be popped
 * @params[out] res Pointer to store result
 *
 * @return True if failed, false otherwise.
 * */
bool pop(RingBuffer *rb, void *res) {
  bool err = peek(rb, res);
  if (err != true) {
    rb->tail = (rb->tail + 1) % rb->capacity;
    return false;
  } else
    return true;
}
