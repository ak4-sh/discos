#include "kernel_allocator.h"
/*
 * Initial thoughts.
 *
 * For the kernel malloc, I'm thinking of going with a
 * slab allocator.
 *
 *
 * What I'm thinking is reserving some pages for various cache sizes.
 * This is my tentative breakdown of the size buckets for each cache:
 *
 * - 64 B
 * - 128 B
 * - 256 B
 * - 512 B
 * - 1 KiB
 *
 * Notes for the DISCOS assignment:
 * Since the blocks there are of 512B each, I think this range would work well
 * in general.
 *
 *
 * As far as I understand, a slab cache is a more powerful and amped up
 * version of a segregated free list allocator.
 *
 *
 * I am thinking of keeping something like the following, inspired by going
 * through the old Linux Kernel archives on their legacy slab allocator.
 *
 *
 * When we have a certain sized cache, we can maintain 3 lists:
 *     - Free slabs list
 *     - Partially used slabs list
 *     - Full slabs list
 *
 * Let's say for ease of use, we can also have the cache
 * store a pointer to the next largest sized cache
 *
 *
 * When we initialise a certain sized cache, apparently Linux also initialises
 * a bunch of objects if it's an object type that has been registered.
 *
 *
 * I don't think there's much point in doing this, however we do need to
 * dynamically request for pages depending on the size of the cache.
 *
 * I am thinking, let's limit a single slab to a page. For larger objects, wwe
 * would simply allocate more pages
 *
 *
 * Now, it seems that for larger slabs, i.e. 1/8 of page size (i.e. 512B or
 * above) Linux stores the occupancy etc data directly in a unique list, outside
 * the blocks. And for smaller slabs, Linux stores the data inside the memory
 * blocks itself.
 *
 *
 *
 *
 * */

struct SlabCache {
  Slab *free_slab;         // all objects free
  Slab *partial_busy_slab; // some objects free, prefer to allocate from here
                           // initially
  Slab *full_slab;         // all objects  full
  unsigned obj_size;
  SlabCache *next_larger; // pointer to next largest slab cache
};

struct FreeObject {
  FreeObject *next; // lives in the first 4 bytes of a free object
};

struct Slab {
  struct Slab *next, *prev; // links in the cache's free/partial/full list
  struct SlabCache *cache;  // owner, so kfree can find the object size
  FreeObject *free_list;    // first free object in this slab (intrusive)
  unsigned active_objects;  // objects currently allocated
  unsigned total_objects;   // objects this slab holds
};
