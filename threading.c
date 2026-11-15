#include "threading.h"
#include "utils.h"
#include <stddef.h>
int thread_count = 0;

static void sift_down(Thread **heap, unsigned count, unsigned index) {
  while (index < count / 2) {
    unsigned child = 2 * index + 1;
    unsigned right = child + 1;

    if (right < count && heap[right]->priority > heap[child]->priority)
      child = right;

    if (heap[index]->priority >= heap[child]->priority)
      break;

    Thread *thread = heap[index];
    heap[index] = heap[child];
    heap[child] = thread;
    index = child;
  }
}

int heap_insert(Thread **heap, unsigned *count, unsigned capacity,
                Thread *thread) {
  if (*count >= capacity)
    return 0;

  unsigned index = (*count)++;
  while (index > 0) {
    unsigned parent = (index - 1) / 2;
    if (heap[parent]->priority >= thread->priority)
      break;

    heap[index] = heap[parent];
    index = parent;
  }
  heap[index] = thread;
  return 1;
}

Thread *heap_remove(Thread **heap, unsigned *count) {
  if (*count == 0)
    return NULL;

  Thread *top = heap[0];
  --*count;
  if (*count > 0) {
    heap[0] = heap[*count];
    sift_down(heap, *count, 0);
  }
  heap[*count] = NULL;
  return top;
}

void heapify(Thread **heap, unsigned count) {
  for (unsigned index = count / 2; index > 0; --index)
    sift_down(heap, count, index - 1);
}

int thread_create(void *stack, void *func, void *args) {
  uint64_t timestamp = 0;

  timestamp = _check_tst();
  print("timestamp is: ", 7);
  print_decimal(timestamp);
  screen_copy();
  return 0;
}
