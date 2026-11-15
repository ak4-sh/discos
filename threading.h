#ifndef THREADING_H
#define THREADING_H
#include <stdint.h>

typedef uint32_t StackPointer;
typedef uint8_t ThreadPriority;
typedef uint32_t ThreadID;
typedef enum { FREE, READY, RUNNING, BLOCKED, TERMINATED } ThreadStatus;
typedef uint32_t Period;
typedef uint32_t Cost;
typedef void (*ThreadFunction)(void *arg);

enum { MAX_THREADS = 255 };

typedef struct {
  ThreadPriority priority;
  uint32_t tcb_pointer;
} HeapNode;

typedef struct {
  ThreadID thread_id;
  StackPointer stack_pointer;
  ThreadPriority priority;
  ThreadStatus status;
  Period period;
  Cost cost;
  ThreadFunction function;
} Thread;

/* Returns 1 on success or 0 if the heap is full. */
int heap_insert(Thread **heap, unsigned *count, unsigned capacity,
                Thread *thread);

/* Removes and returns the highest-priority thread, or NULL if empty. */
Thread *heap_remove(Thread **heap, unsigned *count);

/* Builds a max-heap from the first count entries in place. */
void heapify(Thread **heap, unsigned count);
int thread_create(void *stack, void *func, void *args);

#endif
