#include "paging.h"
#include <stdint.h>

extern void loadPageDirectory(uint32_t *);
extern void enablePaging();

void init_paging(uint32_t directory[1024], uint32_t tables[1024][1024]) {
  for (uint32_t d = 0; d < 1024; ++d) {
    for (uint32_t t = 0; t < 1024; ++t) {
      uint32_t physical_address = (d << 22) | (t << 12);
      tables[d][t] = physical_address | 0x3;
    }

    directory[d] = (uint32_t)(uintptr_t)tables[d] | 0x3;
  }

  loadPageDirectory(directory);
  enablePaging();
}
