#ifdef RR_SCHEDULING

#ifndef RR_PRIORITY_SCHEDULING_H
#define RR_PRIORITY_SCHEDULING_H
#include "threading.h"
#include <stdint.h>
Thread *schedule(uint64_t ticks);
int thread_create_rr(void *stack, void *func, void *args);
void rr_init(void);
Thread *get_curr_running_thread(void);
#endif

#endif
