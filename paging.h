#ifndef PAGING_H
#define PAGING_H
#include <stdint.h>
void init_paging(uint32_t directory[1024], uint32_t tables[1024][1024]);

#endif
