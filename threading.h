#ifndef THREADING_H
#define THREADING_H
#include <stdint.h>

typedef uint32_t StackPointer;
typedef uint8_t ThreadPriority;
typedef uint32_t ThreadID;
typedef enum {
  FREE,
  READY,
  RUNNING,
  BLOCKED,
  TERMINATED,
  WAITING,
  EXPIRED,
} ThreadStatus;

typedef uint32_t Period;
typedef uint32_t Cost;
typedef void (*ThreadFunction)(void *arg);
typedef struct ThreadMetadata {
  Period period;
  Cost cost;
  ThreadPriority priority;
} ThreadMetadata_t;

typedef struct ThreadArgs {
  void *args;
  ThreadMetadata_t metadata;

} ThreadArgs_t;

enum { MAX_THREADS = 255 };

typedef struct {
  ThreadPriority priority;
  uint32_t tcb_pointer;
} HeapNode;

typedef struct {
  ThreadID thread_id;
  StackPointer stack_pointer;
  ThreadStatus status;
  ThreadFunction function;
  ThreadArgs_t *args;
  uint64_t next_release_tick;
  StackPointer original_stack_top;
  uint64_t remaining_budget;
} Thread;

/* Returns 1 on success or 0 if the heap is full. */
int heap_insert(Thread **heap, unsigned *count, unsigned capacity,
                Thread *thread);

/* Removes and returns the highest-priority thread, or NULL if empty. */
Thread *heap_remove(Thread **heap, unsigned *count);

/* Builds a max-heap from the first count entries in place. */
void heapify(Thread **heap, unsigned count);
Thread init_thread(void *stack, ThreadFunction func, void *args);

void reset_thread_context(Thread *thread);
int thread_precedes(const Thread *left, const Thread *right);
#endif
