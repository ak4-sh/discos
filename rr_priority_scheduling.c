#include "rr_priority_scheduling.h"
#include "ringbuffer.h"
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
static RrPriority priorities[] = {LOW, MEDIUM, HIGH};
const int RR_TICKS = 10;

/*
 * My thoughts on the basic design
 *
 * We maintain 3 seperate queues for tasks,
 * with dedicated queues for each priority.
 *
 *
 * If a high priority task is waiting, and
 * it supercedes the priority of the current task,
 * or if its thread id is smaller than the current task
 * then we  pre empt the currently rnning task,
 * update statuses etc and return
 * */

void init() {
  static Thread *low_queue[MAX_THREADS + 1];
  static Thread *medium_queue[MAX_THREADS + 1];
  static Thread *high_queue[MAX_THREADS + 1];
  rb_init(&low_rb, MAX_THREADS, sizeof(Thread *), low_queue, THREAD);
  rb_init(&high_rb, MAX_THREADS, sizeof(Thread *), high_queue, THREAD);
  rb_init(&medium_rb, MAX_THREADS, sizeof(Thread *), medium_queue, THREAD);

  current_thread = NULL;
}

bool pop_and_return_thread(RrPriority priority, Thread **res) {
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

bool get_higher_priority_task(RrPriority previous_priority, Thread **res) {
  switch (previous_priority) {
  case HIGH:
    return true;

  case MEDIUM:
    if (!rb_is_empty(&high_rb)) {
      if (!pop(&high_rb, res)) {
        return false;
      } else
        return true;
    } else
      return true;

  case LOW:
    if (!rb_is_empty(&high_rb)) {
      if (!pop(&high_rb, res)) {
        return false;
      } else
        return true;
    }
    if (!rb_is_empty(&medium_rb)) {
      if (!pop(&medium_rb, res)) {
        return false;
      } else
        return true;
    }
    break;
  }
  return true;
}

void enqueue_current_thread(void) {
  if (current_thread == NULL) {
    return;
  }

  RrPriority priority = current_thread->rr_priority;
  switch (priority) {
  case HIGH:
    push(&high_rb, &current_thread);
    break;
  case MEDIUM:
    push(&medium_rb, &current_thread);
    break;
  case LOW:
    push(&low_rb, &current_thread);
    break;
  }
}

Thread *schedule_rr(void) {
  Thread *previous = current_thread;
  Thread *candidate = NULL;
  bool previous_can_run = previous != NULL && previous->status == RUNNING;

  if (previous_can_run) {
    bool higher_ready =
        (previous->rr_priority < HIGH && !rb_is_empty(&high_rb)) ||
        (previous->rr_priority < MEDIUM && !rb_is_empty(&medium_rb));

    if (previous->remaining_budget > 0 && !higher_ready)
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

  if (!pop_and_return_thread(HIGH, &candidate) ||
      !pop_and_return_thread(MEDIUM, &candidate) ||
      !pop_and_return_thread(LOW, &candidate)) {
    candidate->status = RUNNING;
    candidate->remaining_budget = RR_TICKS;
  }

  current_thread = candidate;
  return current_thread;
}
