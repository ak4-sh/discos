#ifndef THREADING_H
#define THREADING_H
#include "fs/filesystem.h"
#include <stdbool.h>
#include <stdint.h>

// Type alias for stack pointer
typedef uint32_t StackPointer;
// Type alias for thread priority
typedef uint8_t ThreadPriority;
// type alias for thread id
typedef uint32_t ThreadID;
// enum to represent all
// possible states of
// our threads
typedef enum {
  FREE,
  READY,
  RUNNING,
  BLOCKED,
  TERMINATED,
  WAITING,
  EXPIRED,
  EXITED,
} ThreadStatus;

// type alias for thread periodicity
typedef uint32_t Period;
// type alias for thread cost
typedef uint32_t Cost;
// type alias for function pointer to represent
// a thread's associated function
typedef void (*ThreadFunction)(void *arg);
// struct to store
// all thread metadata
typedef struct ThreadMetadata {
  Period period;
  Cost cost;
  ThreadPriority priority;
} ThreadMetadata_t;

enum { MAX_THREADS = 255 };
typedef enum { LOW, MEDIUM, HIGH } RrPriority;

// struct for the void pointer
// passed for the thread args
// in thread_create
typedef struct ThreadArgs {
  void *args;
  ThreadMetadata_t metadata; /* RMS period and execution cost. */
  RrPriority priority;       /* RR priority class. */
} ThreadArgs_t;

// struct for representing a TCB
// Contains:
// - `thread_id`: monotonically increasing thread id
// - `stack_pointer`: reference to current stack pointer for TCB
// - `status`: to represent curr status of the thread
// - `function`: function associated with the thread
// - `args`: args including the function args and thread's cost and period
// - `next_release_tick`: used for saving the next tick when a task has to be
// released
// - `original_stack_top`: pointer to original stack's top that the thread was
// constructed with
// - `remaining_budget`: remaining amount of time before the thread has to be
// stopped
//
typedef struct Thread Thread;

typedef struct Thread {
  ThreadID thread_id;
  StackPointer stack_pointer;
  ThreadStatus status;
  ThreadFunction function;
  ThreadArgs_t *args;
  uint64_t next_release_tick;
  StackPointer original_stack_top;
  uint64_t remaining_budget;
  RrPriority rr_priority; ///< assigned priority for RR scheduling
  bool is_background_task;
  uint32_t stack_base; ///< addr of base of the stack
  FdTable *fdt; ///< pointer to file descriptor table associated with thread
  bool is_user;
  uint32_t user_stack_base;  ///< addr of base of user stack
  uint32_t user_stack_pages; ///< num of pages assigned to the user
  uint32_t user_code_base;
  ThreadArgs_t args_storage;
  Thread *waiter;
  bool cleanup_done;
  bool wait_claimed;
} Thread;

/* Returns 1 on success or 0 if the heap is full. */
int heap_insert(Thread **heap, unsigned *count, unsigned capacity,
                Thread *thread);

/* Removes and returns the highest-priority thread, or NULL if empty. */
Thread *heap_remove(Thread **heap, unsigned *count);

/* Builds a max-heap from the first count entries in place. */
void heapify(Thread **heap, unsigned count);
bool init_thread(Thread *out, ThreadFunction func, ThreadArgs_t *args);

void reset_thread_context(Thread *thread);
int thread_precedes(const Thread *left, const Thread *right);
void destroy_thread(Thread *t);
bool init_user_thread(Thread *out, ThreadFunction entry,
                      const ThreadArgs_t *args, uintptr_t user_exit_address);

#endif
