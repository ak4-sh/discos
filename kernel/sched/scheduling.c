#ifdef RMS_SCHEDULING
#include "scheduling.h"
#include "common/utils.h"
#include "lookup_table.h"
#include "memory/vmm.h"
#include "threading.h"
#include <stdbool.h>
#include <stddef.h>
static Thread threads[MAX_THREADS];
static Thread *ready_heap[MAX_THREADS];
static unsigned ready_count;

static Thread *current_thread;

static void release_periodic_threads(uint64_t ticks);

void scheduler_init(void) {
  for (int i = 0; i < MAX_THREADS; ++i) {
    threads[i] = (Thread){0};
    ready_heap[i] = NULL;
  }
  ready_count = 0;
  current_thread = NULL;
}

void scheduler_tick(void) {
  if (current_thread == NULL || current_thread->status != RUNNING)
    return;
  if (current_thread->remaining_budget > 0)
    --current_thread->remaining_budget;
  if (current_thread->remaining_budget == 0)
    current_thread->status =
        current_thread->args->metadata.period == 0 ? TERMINATED : EXPIRED;
}

void scheduler_thread_exit(void) {
  if (current_thread != NULL) {
    current_thread->status =
        current_thread->args->metadata.period == 0 ? TERMINATED : WAITING;
    current_thread->remaining_budget = 0;
  }
}

/*
 * Check if a new task with given cost and period
 * can be added to our workload.
 *
 * Calculate liu leyland bounds with the new task
 * and check feasibility with the pre calculated
 * max bounds table.
 *
 * Ignore Terminated and Free tasks in calculation
 * */
static int check_feasibility(unsigned task_cost, unsigned period) {
  if (period <= 0)
    return -1;

  if (task_cost <= 0)
    return -1;

  if (task_cost > period)
    return -1;

  double utilisation = 0.0;
  int count = 0;
  for (int i = 0; i < MAX_THREADS; i++) {
    ThreadStatus thread_status = threads[i].status;

    if (thread_status == TERMINATED || thread_status == FREE)
      continue;

    Period period = threads[i].args->metadata.period;

    if (period == 0)
      continue;

    if (thread_status == READY || thread_status == RUNNING ||
        thread_status == BLOCKED || thread_status == WAITING ||
        thread_status == EXPIRED) {
      count++;
      utilisation += (double)threads[i].args->metadata.cost /
                     (double)threads[i].args->metadata.period;
    }
  }

  if (count >= MAX_THREADS)
    return -1;

  utilisation += (double)task_cost / (double)period;
  if (utilisation <= scheduling_bounds[count + 1]) {
    return 0;
  }

  return -1;
}

// Getter for private var current running thread
Thread *get_curr_running_thread(void) { return current_thread; }

// Get first index in our backing array
static int get_free_index(void) {
  for (int i = 0; i < MAX_THREADS; i++) {
    if (threads[i].status == FREE) {
      return i;
    }
  }

  return -1;
}

/*
 * Called to schedule the next thread
 * to be run.
 *
 * First we release periodic threads
 * if any are waiting.
 *
 * If any thread in the priority queue
 * has a higher priority (i.e.) they
 * have a shorter cost, then those
 * get priority to run.
 *
 * Lower priority tasks are pre-empted
 * */
Thread *schedule(uint64_t ticks) {
  release_periodic_threads(ticks);
  Thread *previous = current_thread;
  int previous_can_run = previous != NULL && previous->status == RUNNING;

  if (ready_count == 0) {
    if (previous_can_run) {
      return previous;
    } else {

      current_thread = NULL;
      return NULL;
    }
  }

  Thread *candidate = ready_heap[0];
  if (previous_can_run && !thread_precedes(candidate, previous))
    return previous;
  Thread *next = heap_remove(ready_heap, &ready_count);

  Period period = next->args->metadata.period;

  if (period != 0 && next->next_release_tick == 0) {
    next->next_release_tick = ticks + period;
  }

  if (previous_can_run) {
    previous->status = READY;
    heap_insert(ready_heap, &ready_count, MAX_THREADS, previous);
  }

  next->status = RUNNING;
  current_thread = next;
  return next;
}

/*
 * Check if any periodic tasks
 * have reached their scheduled launch time.
 *
 * If yes, then insert into ready queue.
 *
 * If the tasks were WAITING, i.e. they finished
 * execution before their earlier run's deadline,
 * then we reset
 * the TCB to the initial fake context
 * */
static void release_periodic_threads(uint64_t ticks) {
  for (int i = 0; i < MAX_THREADS; ++i) {
    Thread *thread = &threads[i];

    if (thread->status == FREE || thread->status == TERMINATED ||
        thread->next_release_tick == 0 || ticks < thread->next_release_tick)
      continue;

    if (thread->status == EXPIRED && thread == current_thread)
      continue;

    Period period = thread->args->metadata.period;
    do {
      thread->next_release_tick += period;
    } while (thread->next_release_tick <= ticks);

    if (thread->status == WAITING || thread->status == EXPIRED) {
      if (thread->status == EXPIRED)
        reset_thread_context(thread);

      thread->remaining_budget = thread->args->metadata.cost;
      thread->status = READY;
      heap_insert(ready_heap, &ready_count, MAX_THREADS, thread);
    }
  }
}

int user_thread_create(ThreadFunction func, ThreadArgs_t *args) {
  if (func == NULL || args == NULL)
    return -1;

  int idx = get_free_index();
  if (idx == -1)
    return idx;

  ThreadArgs_t *t_args = args;

  if (t_args->metadata.period != 0) {
    if (check_feasibility((unsigned)t_args->metadata.cost,
                          (unsigned)t_args->metadata.period) < 0) {
      return -1;
    }
  }

  Thread thread;

  bool err = init_user_thread(&thread, func, args);
  if (err) {
    return -1;
  }

  thread.remaining_budget = t_args->metadata.cost;
  threads[idx] = thread;
  Thread *thread_addr = &threads[idx];

  if (heap_insert(ready_heap, &ready_count, MAX_THREADS, thread_addr) == 0) {
    destroy_thread(thread_addr);
    return -1;
  }
  return thread.thread_id;
}

/*
 * Constructor for a new thread.
 *
 * Acquire a free index, check if the
 * task is under our max utilisation bounds.
 *
 * If it's feasible to schedule thi stask,
 * then we initialise a new thread
 * with the initial fake context and add
 * to the ready queue
 * */
int thread_create(ThreadFunction func, ThreadArgs_t *args) {
  if (func == NULL || args == NULL)
    return -1;
  int idx = get_free_index();
  if (idx == -1) {
    return -1;
  }

  ThreadArgs_t *t_args = args;

  if (t_args->metadata.period != 0) {
    if (check_feasibility((unsigned)t_args->metadata.cost,
                          (unsigned)t_args->metadata.period) < 0) {
      return -1;
    }
  }

  Thread thread;
  bool err = init_thread(&thread, func, args);
  if (err) {
    return -1;
  }

  thread.remaining_budget = t_args->metadata.cost;
  threads[idx] = thread;
  Thread *thread_addr = &threads[idx];

  if (heap_insert(ready_heap, &ready_count, MAX_THREADS, thread_addr) == 0) {
    destroy_thread(thread_addr);
    return -1;
  }
  return thread.thread_id;
}

#endif
