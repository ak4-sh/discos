#ifndef SCHEDULING_H
#define SCHEDULING_H
#include "threading.h"

/* Call with interrupts disabled; initialize before creating threads. */
void scheduler_init(void);
Thread *schedule(uint64_t ticks);
Thread *get_curr_running_thread(void);
int thread_create(ThreadFunction func, ThreadArgs_t *args);
void scheduler_tick(void);
void scheduler_thread_exit(void);

#ifdef RR_SCHEDULING
int user_thread_create(ThreadFunction func, ThreadArgs_t *args);
#endif

#endif
