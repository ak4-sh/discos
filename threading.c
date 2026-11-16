#include "threading.h"
#include "interrupts.h"
#include "scheduling.h"
#include "utils.h"
#include <stddef.h>
static ThreadID next_thread_id = {0};

uint64_t last_timestamp = 0;

extern uintptr_t fake_initial_context(void *stack_top, void (*entry)(void));
static _Noreturn void thread_entry(void);

static void sift_down(Thread **heap, unsigned count, unsigned index) {
  while (index < count / 2) {
    unsigned child = 2 * index + 1;
    unsigned right = child + 1;

    if (right < count && heap[right]->args->metadata.priority >
                             heap[child]->args->metadata.priority)
      child = right;

    if (heap[index]->args->metadata.priority >=
        heap[child]->args->metadata.priority)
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
    if (heap[parent]->args->metadata.priority >=
        thread->args->metadata.priority)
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

uint32_t generate_thread_id(uint64_t timestamp) {
  uint64_t creation_timestamp = timestamp;
  while (creation_timestamp <= last_timestamp) {
    creation_timestamp = _check_tst();
  }

  last_timestamp = creation_timestamp;
  return next_thread_id++;
}

static _Noreturn void thread_exit(void) {
  __asm__ volatile("cli" ::: "memory");
  get_curr_running_thread()->status = TERMINATED;

  for (;;)
    __asm__ volatile("sti; hlt" ::: "memory");
}

static _Noreturn void thread_entry(void) {
  Thread *thread = get_curr_running_thread();
  thread->function(thread->args->args);
  thread_exit();
}

Thread init_thread(void *stack, ThreadFunction func, void *args) {
  uint64_t timestamp = 0;
  timestamp = _check_tst();
  ThreadID tid = generate_thread_id(timestamp);
  ThreadArgs_t *t_args = args;
  Thread thread = {
      .thread_id = tid,
      .stack_pointer = fake_initial_context(stack, thread_entry),
      .args = t_args,
      .status = READY,
      .function = (ThreadFunction)func,
  };
  return thread;
}
