#ifndef SCHEDULING_H
#define SCHEDULING_H
#include "threading.h"

#ifdef RMS_SCHEDULING
Thread *schedule(uint64_t ticks);
int check_feasibility(unsigned task_count, unsigned period);
Thread **get_ready_heap(void);
unsigned *get_ready_count(void);
Thread *get_curr_running_thread(void);
int thread_create_rms(void *stack, void *func, void *args);
#endif

#endif
