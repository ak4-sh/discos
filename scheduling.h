#ifndef SCHEDULING_H
#define SCHEDULING_H
#include "threading.h"

int check_feasibility(unsigned task_count, unsigned period);
Thread *schedule(uint64_t ticks);
Thread *get_curr_running_thread(void);
Thread **get_ready_heap(void);
unsigned *get_ready_count(void);
int thread_create_rms(void *stack, void *func, void *args);

#endif
