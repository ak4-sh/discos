#include "lookup_table.h"
#include "threading.h"
#include <stddef.h>

static Thread threads[MAX_THREADS];
static Thread *ready_heap[MAX_THREADS];
static unsigned ready_count;

static Thread *current_thread;

int any_thread_running(void) {
  if (current_thread == NULL) {
    return 0;
  } else
    return 1;
}

int check_feasibility(int task_count, int period) {
  double utilisation = 0.0;
  int count = 0;
  for (int i = 0; i < MAX_THREADS; i++) {
    ThreadStatus thread_status = threads[i].status;
    if (thread_status == READY || thread_status == RUNNING ||
        thread_status == BLOCKED) {
      count++;
      utilisation = (double)threads[i].cost / (double)threads[i].period;
    }
  }

  utilisation += (double)task_count / (double)period;
  if (utilisation < scheduling_bounds[count + 1]) {
    return 0;
  }

  return -1;
}

Thread *schedule(void) {
  Thread *previous = current_thread;
  int previous_can_run = previous != NULL && previous->status == RUNNING;

  if (ready_count == 0) {
    if (previous_can_run) {
      return previous;
    } else
      return NULL;
  }

  Thread *candidate = ready_heap[0];
  if (previous_can_run && previous->priority >= candidate->priority) {
    return previous;
  }

  Thread *next = heap_remove(ready_heap, &ready_count);

  if (previous_can_run) {
    previous->status = READY;
    heap_insert(ready_heap, &ready_count, MAX_THREADS, previous);
  }

  next->status = RUNNING;
  current_thread = next;
  return next;
}
