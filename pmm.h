#ifndef PMM_H
#define PMM_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint64_t start;
  uint64_t end;
  bool occupied;
} Page;

void pmm_init(void);
bool acquire_frame(uint32_t *addr);
bool free_frame(uint32_t addr);

#endif
