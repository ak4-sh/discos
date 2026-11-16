#ifndef SCHEDULING_H
#define SCHEDULING_H
#include "threading.h"

int check_feasibility(int task_count, int period);
Thread *schedule(void);
Thread *get_curr_running_thread(void);

#endif
