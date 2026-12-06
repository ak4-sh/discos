#include "threading.h"
#include "common/utils.h"
#include "fs/filesystem.h"
#include "memory/kernel_allocator.h"
#include "memory/vmm.h"
#include "scheduling.h"
#include <stddef.h>
static ThreadID next_thread_id = {0};

uint64_t last_timestamp = 0;

extern uintptr_t fake_initial_context(void *stack_top, void (*entry)(void));
static _Noreturn void thread_entry(void);
extern const unsigned char user_entry[];
extern const unsigned char user_entry_end[];
extern uintptr_t fake_initial_userspace_context(void *kernel_stack_top,
                                                void (*user_entry)(void),
                                                void *user_stack_pointer);

/*
 * Check if left thread
 * preceeds the right thread.
 *
 * return 0 if no, else 1
 * */
#ifdef RMS_SCHEDULING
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

/*
 * Go through priority queue
 * and rearraange according to
 * priority order
 * */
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

// Insert given taks into ready queue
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

// Pop task from ready queue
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

// rearrange heap after new element has been
// inserted
void heapify(Thread **heap, unsigned count) {
  for (unsigned index = count / 2; index > 0; --index)
    sift_down(heap, count, index - 1);
}

#endif

// Use the TSC register to create
// monotonically increasing thread IDs
//
// If we're still behind previously used timestamp,
// then busy wait until we arrive at a new timestamp
uint32_t generate_thread_id(uint64_t timestamp) {
  uint64_t creation_timestamp = timestamp;
  while (creation_timestamp <= last_timestamp) {
    creation_timestamp = _check_tst();
  }

  last_timestamp = creation_timestamp;
  return next_thread_id++;
}

/*
 * Pause maskable inserts and
 * execute a thread's assigned function.
 *
 * If the worker returns before the assigned
 * timeout, then we trigger int 30h, i.e. interrupt
 * 48.
 * */
static _Noreturn void thread_entry(void) {
  Thread *thread = get_curr_running_thread();

  for (;;) {
    thread->function(thread->args->args);
    __asm__ volatile("cli; int $0x30; sti" ::: "memory", "cc");
  }
}

/*
 * Reset thread context to initial
 * fake context
 * */
void reset_thread_context(Thread *thread) {
  void *kernel_top = (void *)(uintptr_t)thread->original_stack_top;

  if (thread->is_user) {
    uintptr_t user_top = (uintptr_t)thread->user_stack_base +
                         ((uintptr_t)thread->user_stack_pages << PAGE_SIZE);

    thread->stack_pointer = fake_initial_userspace_context(
        kernel_top, (void (*)(void))(uintptr_t)thread->user_code_base,
        (void *)user_top);
  } else {
    thread->stack_pointer = fake_initial_context(kernel_top, thread_entry);
  }
}

bool init_user_thread(Thread *out, ThreadFunction func, ThreadArgs_t *args) {
  uint64_t timestamp = 0;
  timestamp = _check_tst();
  ThreadID tid = generate_thread_id(timestamp);
  uint32_t kernel_base;
  uint32_t user_base;
  uint32_t user_code;
  if (vmm_alloc(1, PAGE_WRITABLE, &kernel_base))
    return true;
  if (vmm_alloc(1, PAGE_WRITABLE | PAGE_USER, &user_base)) {
    if (vmm_free(kernel_base, 1))
      fatal("failed to free user thread kernel page");
    return true;
  }

  if (vmm_alloc(1, PAGE_WRITABLE | PAGE_USER, &user_code)) {
    if (vmm_free(kernel_base, 1))
      fatal("failed to free user thread kernel page");
    if (vmm_free(user_base, 1))
      fatal("failed to free user base page");
    return true;
  }

  uintptr_t code_size = (uintptr_t)user_entry_end - (uintptr_t)user_entry;

  if (code_size == 0 || code_size > 4096) {
    if (vmm_free(kernel_base, 1))
      fatal("failed to free user thread kernel page");
    if (vmm_free(user_base, 1))
      fatal("failed to free user base page");
    if (vmm_free(user_code, 1))
      fatal("failed to free user code page");
    return true;
  }

  unsigned char *dst = (unsigned char *)(uintptr_t)user_code;
  for (uintptr_t i = 0; i < code_size; ++i)
    dst[i] = user_entry[i];

  uintptr_t kernel_top = (uintptr_t)kernel_base + (1u << PAGE_SIZE);
  uintptr_t user_top = (uintptr_t)user_base + (1u << PAGE_SIZE);

  uintptr_t saved_context = fake_initial_userspace_context(
      (void *)kernel_top, (void (*)(void))(uintptr_t)user_code,
      (void *)user_top);

  Thread thread = {
      .thread_id = tid,
      .status = READY,
      .stack_base = kernel_base,
      .original_stack_top = kernel_top,
      .is_user = true,
      .user_stack_base = user_base,
      .user_stack_pages = 1,
      .stack_pointer = saved_context,
      .args = args,
      .function = func,
      .user_code_base = user_code,
  };

  if (fd_table_init(&thread.fdt, 16)) {
    if (vmm_free(kernel_base, 1))
      fatal("Failed to free thread page");

    if (vmm_free(user_base, 1))
      fatal("Failed to free thread page");

    if (vmm_free(user_code, 1))
      fatal("Failed to free user thread code page");

    return true;
  }

  *out = thread;
  return false;
}

// Constructor for creating a new
// instance of a thread struct
bool init_thread(Thread *out, ThreadFunction func, ThreadArgs_t *args) {
  uint64_t timestamp = 0;
  timestamp = _check_tst();
  ThreadID tid = generate_thread_id(timestamp);
  uint32_t base;
  if (vmm_alloc(1, PAGE_WRITABLE, &base))
    return true;

  uintptr_t top = (uintptr_t)base + (1u << PAGE_SIZE);
  ThreadArgs_t *t_args = args;
  Thread thread = {
      .thread_id = tid,
      .stack_pointer = fake_initial_context((void *)top, thread_entry),
      .args = t_args,
      .status = READY,
      .function = (ThreadFunction)func,
      .stack_base = base,
  };

  if (fd_table_init(&thread.fdt, 16)) {
    if (vmm_free(base, 1))
      fatal("Failed to free thread page");

    return true;
  }

  thread.original_stack_top = (StackPointer)top;

  *out = thread;
  return false;
}

void destroy_thread(Thread *t) {
  if (close_all_fds(t->fdt))
    fatal("failed to close thread's open file descriptors");

  kfree(t->fdt->fds);
  kfree(t->fdt);

  if (vmm_free(t->stack_base, 1))
    fatal("failed to free thread stack");

  if (t->is_user && vmm_free(t->user_stack_base, t->user_stack_pages))
    fatal("failed to free user stack");

  if (t->is_user && vmm_free(t->user_code_base, 1))
    fatal("failed to free user code");

  *t = (Thread){.status = FREE};
}
