#ifndef PAGING_H
#define PAGING_H
#include <stdint.h>

typedef struct {
  uint16_t low;
  uint16_t high;
} __attribute__((packed)) PageTableEntry;
_Static_assert(sizeof(PageTableEntry) == 4, "A PTE must be 4 bytes");

typedef struct {
  uint16_t low;
  uint16_t high;
} __attribute__((packed)) PageDirectoryEntry;
_Static_assert(sizeof(PageDirectoryEntry) == 4, "A PDE must be 4 bytes");
enum { EIGHT_MEGS = 0x800000u };

void init_paging(PageDirectoryEntry directory[1024],
                 PageTableEntry tables[2][1024]);
#endif
