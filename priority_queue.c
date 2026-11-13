#include "priority_queue.h"
#include <stddef.h>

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
