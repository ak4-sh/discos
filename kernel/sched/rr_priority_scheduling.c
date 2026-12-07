#include "common/utils.h"
#include "drivers/keyboard.h"
#ifdef RR_SCHEDULING
#include "common/ringbuffer.h"
#include "memory/vmm.h"
#include "rr_priority_scheduling.h"
#include "scheduling.h"
#include "threading.h"
#include <stdbool.h>
#include <stddef.h>

static Thread low_priority_threads[MAX_THREADS + 1];
static Thread medium_priority_threads[MAX_THREADS + 1];
static Thread high_priority_threads[MAX_THREADS + 1];

static RingBuffer low_rb = {0};
static RingBuffer medium_rb = {0};
static RingBuffer high_rb = {0};

static Thread *current_thread;
enum { RR_TICKS = 500 };

/* Queue weights are 4:2:1; each queue rotates its own threads FIFO. */
static const RrPriority queue_cycle[] = {HIGH,   HIGH,   HIGH, HIGH,
                                         MEDIUM, MEDIUM, LOW};
enum { CYCLE_LENGTH = sizeof(queue_cycle) / sizeof(queue_cycle[0]) };
static unsigned cycle_index;

Thread *get_curr_running_thread(void) { return current_thread; }

void scheduler_init(void) {
  static Thread *low_queue[MAX_THREADS + 1];
  static Thread *medium_queue[MAX_THREADS + 1];
  static Thread *high_queue[MAX_THREADS + 1];
  rb_init(&low_rb, MAX_THREADS, sizeof(Thread *), low_queue, THREAD);
  rb_init(&high_rb, MAX_THREADS, sizeof(Thread *), high_queue, THREAD);
  rb_init(&medium_rb, MAX_THREADS, sizeof(Thread *), medium_queue, THREAD);

  for (int i = 0; i < MAX_THREADS; ++i) {
    low_priority_threads[i] = (Thread){0};
    medium_priority_threads[i] = (Thread){0};
    high_priority_threads[i] = (Thread){0};
  }
  current_thread = NULL;
  cycle_index = 0;
}

static bool pop_and_return_thread(RrPriority priority, Thread **res) {
  RingBuffer *rb;

  switch (priority) {
  case LOW:
    rb = &low_rb;
    break;
  case MEDIUM:
    rb = &medium_rb;
    break;
  case HIGH:
    rb = &high_rb;
    break;
  default:
    return true;
  }

  return pop(rb, res);
}

void scheduler_tick(void) {
  if (current_thread != NULL && current_thread->status == RUNNING &&
      current_thread->remaining_budget > 0)
    --current_thread->remaining_budget;
}

void scheduler_thread_exit(void) {
  if (current_thread != NULL) {
    current_thread->status = TERMINATED;
    current_thread->remaining_budget = 0;
  }
}

Thread *schedule(uint64_t ticks) {
  (void)ticks;
  Thread *previous = current_thread;
  Thread *candidate = NULL;
  bool previous_can_run = previous != NULL && previous->status == RUNNING;

  if (previous_can_run) {
    /* Preserve the selected queue's turn, even if higher work arrives. */
    if (previous->remaining_budget > 0)
      return previous;

    RingBuffer *queue;
    switch (previous->rr_priority) {
    case HIGH:
      queue = &high_rb;
      break;
    case MEDIUM:
      queue = &medium_rb;
      break;
    case LOW:
      queue = &low_rb;
      break;
    default:
      return previous;
    }

    if (push(queue, &previous)) {
      if (previous->remaining_budget == 0)
        previous->remaining_budget = RR_TICKS;
      return previous;
    }
    previous->status = READY;
  }

  /* Empty queues surrender their turns; inspect at most one full cycle. */
  for (unsigned i = 0; i < CYCLE_LENGTH; ++i) {
    RrPriority priority = queue_cycle[cycle_index];
    cycle_index = (cycle_index + 1) % CYCLE_LENGTH;
    if (!pop_and_return_thread(priority, &candidate))
      break;
  }

  if (candidate != NULL) {
    candidate->status = RUNNING;
    candidate->remaining_budget = RR_TICKS;
  }

  current_thread = candidate;
  return current_thread;
}

static int get_free_index(RrPriority priority) {
  Thread *threads;

  switch (priority) {
  case HIGH:
    threads = high_priority_threads;
    break;
  case MEDIUM:
    threads = medium_priority_threads;
    break;
  case LOW:
    threads = low_priority_threads;
    break;
  default:
    return -1;
  }

  for (int i = 0; i < MAX_THREADS; i++) {
    if (threads[i].status == FREE) {
      return i;
    }
  }
  return -1;
}

int user_thread_create(ThreadFunction entry, ThreadArgs_t *args,
                       uintptr_t exit_addr) {
  if (entry == NULL || args == NULL)
    return -1;

  int idx = get_free_index(args->priority);
  if (idx < 0)
    return -1;

  Thread *threads;
  RingBuffer *queue;

  switch (args->priority) {
  case HIGH:
    threads = high_priority_threads;
    queue = &high_rb;
    break;
  case MEDIUM:
    threads = medium_priority_threads;
    queue = &medium_rb;
    break;
  case LOW:
    threads = low_priority_threads;
    queue = &low_rb;
    break;
  default:
    return -1;
  }

  Thread *thread = &threads[idx];

  if (init_user_thread(thread, entry, args, exit_addr))
    return -1;

  thread->rr_priority = args->priority;

  if (push(queue, &thread)) {
    destroy_thread(thread);
    return -1;
  }

  return thread->thread_id;
}

int thread_create(ThreadFunction func, ThreadArgs_t *args) {
  if (func == NULL || args == NULL)
    return -1;
  ThreadArgs_t *t_args = args;
  int idx;

  idx = get_free_index(t_args->priority);
  if (idx == -1)
    return idx;

  Thread thread;
  bool err = init_thread(&thread, func, args);
  if (err)
    return -1;
  thread.rr_priority = t_args->priority;

  Thread *threads;
  RingBuffer *rb;
  switch (thread.rr_priority) {
  case HIGH:
    threads = high_priority_threads;
    rb = &high_rb;
    break;

  case MEDIUM:
    threads = medium_priority_threads;
    rb = &medium_rb;
    break;
  case LOW:
    threads = low_priority_threads;
    rb = &low_rb;
    break;
  default:
    return -1;
  }

  threads[idx] = thread;
  Thread *thread_addr = &threads[idx];

  err = push(rb, &thread_addr);
  if (err) {
    destroy_thread(thread_addr);
    return -1;
  }

  return thread.thread_id;
}

void block_curr_thread(void) {
  Thread *t = current_thread;
  if (t == NULL)
    return;

  if (t->status != RUNNING)
    fatal("Cannot block without a running thread");

  t->status = BLOCKED;
  __asm__ volatile("int $0x32" ::: "memory", "cc");
}

void wake(Thread *t) {
  if (t == NULL)
    return;

  if (t->status != BLOCKED)
    fatal("Can't unblock a thread that's not blocked");

  RingBuffer *queue;

  switch (t->rr_priority) {
  case HIGH:
    queue = &high_rb;
    break;
  case MEDIUM:
    queue = &medium_rb;
    break;
  case LOW:
    queue = &low_rb;
    break;
  default:
    fatal("invalid thread priority");
  }

  if (push(queue, &t))
    fatal("ready queue full during wake");

  t->status = READY;
}
Thread *find_thread_by_id(ThreadID id) {
  for (int i = 0; i < MAX_THREADS; i++) {
    if (low_priority_threads[i].thread_id == id &&
        low_priority_threads[i].status != FREE)
      return &low_priority_threads[i];
  }

  for (int i = 0; i < MAX_THREADS; i++) {
    if (high_priority_threads[i].thread_id == id &&
        high_priority_threads[i].status != FREE)
      return &high_priority_threads[i];
  }

  for (int i = 0; i < MAX_THREADS; i++) {
    if (medium_priority_threads[i].thread_id == id &&
        medium_priority_threads[i].status != FREE)
      return &medium_priority_threads[i];
  }
  return NULL;
}

int thread_wait(ThreadID id) {
  uint32_t flags = irq_save();
  Thread *self = current_thread;
  Thread *target = find_thread_by_id(id);

  if (self == NULL || target == NULL || target == self ||
      target->wait_claimed) {
    irq_restore(flags);
    return -1;
  }

  target->wait_claimed = true;

  while (!target->cleanup_done) {
    target->waiter = self;
    block_curr_thread();
  }

  *target = (Thread){.status = FREE};

  irq_restore(flags);
  return 0;
}
#endif
