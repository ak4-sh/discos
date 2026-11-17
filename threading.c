#include "threading.h"
#include "scheduling.h"
#include "utils.h"
#include <stddef.h>
static ThreadID next_thread_id = {0};

uint64_t last_timestamp = 0;

extern uintptr_t fake_initial_context(void *stack_top, void (*entry)(void));
static _Noreturn void thread_entry(void);

int thread_precedes(const Thread *left, const Thread *right) {
  Period left_period = left->args->metadata.period;
  Period right_period = right->args->metadata.period;

  if (left_period == right_period)
    return left->thread_id < right->thread_id;

  if (right_period == 0 || (left_period != 0 && left_period < right_period))
    return 1;

  else
    return 0;
}

static void sift_down(Thread **heap, unsigned count, unsigned index) {
  while (index < count / 2) {
    unsigned child = 2 * index + 1;
    unsigned right = child + 1;

    if (right < count && thread_precedes(heap[right], heap[child]))
      child = right;

    if (!thread_precedes(heap[child], heap[index]))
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
    if (!thread_precedes(thread, heap[parent]))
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

  for (;;) {
    __asm__ volatile("cli;" ::: "memory", "cc");
    set_cursor(2 * WIDTH);
    uint8_t color = 10 + (uint8_t)thread->thread_id;
    print("Active thread: ", 7);
    print_decimal_colored(thread->thread_id, color);
    screen_copy();
    __asm__ volatile("sti;" ::: "memory", "cc");

    thread->function(thread->args->args);
    __asm__ volatile("cli; int $0x30; sti" ::: "memory", "cc");
  }
}

void reset_thread_context(Thread *thread) {
  thread->stack_pointer = fake_initial_context(
      (void *)(uintptr_t)thread->original_stack_top, thread_entry);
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

  thread.remaining_budget = thread.args->metadata.cost;
  thread.original_stack_top = (StackPointer)stack;

  return thread;
}
