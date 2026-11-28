#include "kernel_allocator.h"
#include "pmm.h"
#include "vmm.h"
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

struct SlabList {
  Slab *buf;
  unsigned count;
};

struct SlabCache {
  SlabList free_buffer;           // all objects free
  SlabList partially_full_buffer; // some objects free, prefer to allocate
                                  // from here initially
  SlabList full_buffer;           // no free objects
  unsigned obj_size;
  SlabCache *next_larger; // pointer to next largest slab cache
  unsigned min_slabs;     // never shrink below this many slabs
  unsigned num_slabs;     // slabs currently owned (all three lists)
};

struct FreeObject {
  FreeObject *next; // lives in the first 4 bytes of a free object
};

static const struct {
  unsigned size, min_slabs;
} cache_config[] = {
    {64, 2}, {128, 2}, {256, 1}, {512, 1}, {1024, 4},
};

#define NUM_CACHES sizeof(cache_config) / sizeof(cache_config[0])

struct Slab {
  struct Slab *next, *prev; // links in the cache's free/partial/full list
  struct SlabCache *cache;  // owner, so kfree can find the object size
  FreeObject *free_list;    // first free object in this slab (intrusive)
  unsigned active_objects;  // objects currently allocated
  unsigned total_objects;   // objects this slab holds
};

static SlabCache caches[NUM_CACHES];
/*
 * @brief Grow a cache by a page when called
 *
 * @params[in] SlabCache to be grown by a page
 *
 * @returns False when succeeded, True otherwise
 * */
static bool grow_cache(SlabCache *cache) {
  if (cache == NULL)
    return true;

  uint32_t virtual_addr;
  bool err = vmm_alloc(1, PAGE_WRITABLE, &virtual_addr);
  if (err)
    return true;

  Slab *slab = (Slab *)virtual_addr;
  uint8_t *first = (uint8_t *)virtual_addr + sizeof(struct Slab);
  unsigned count = (4096 - sizeof(struct Slab)) / cache->obj_size;

  slab->cache = cache;
  slab->active_objects = 0;
  slab->total_objects = count;

  slab->free_list = NULL;

  for (unsigned k = 0; k < count; k++) {
    FreeObject *free_obj = (FreeObject *)(first + k * cache->obj_size);
    free_obj->next = slab->free_list;
    slab->free_list = free_obj;
  }

  slab->prev = NULL;
  slab->next = cache->free_buffer.buf;
  if (cache->free_buffer.buf)
    cache->free_buffer.buf->prev = slab;
  cache->free_buffer.buf = slab;
  cache->free_buffer.count++;
  cache->num_slabs++;
  return false;
}

/*
 * Go through the free list,
 * and free them until we reach max count
 * */
static bool shrink_cache(SlabCache *cache) {
  bool err;
  Slab *slab;
  if (cache == NULL)
    return true;

  while (cache->free_buffer.count > cache->min_slabs &&
         cache->free_buffer.buf) {
    slab = cache->free_buffer.buf;

    cache->free_buffer.buf = slab->next;
    if (slab->next)
      slab->next->prev = NULL;

    cache->free_buffer.count--;
    cache->num_slabs--;

    err = vmm_free((uint32_t)(uintptr_t)slab, 1);
    if (err)
      return true;
  }

  return false;
}

bool kmalloc_init(void) {
  for (int i = 0; i < NUM_CACHES; i++) {
    caches[i] = (SlabCache){.obj_size = cache_config[i].size,
                            .min_slabs = cache_config[i].min_slabs};

    for (int j = 0; j < caches[i].min_slabs; j++) {
      if (grow_cache(&caches[i]))
        return true;
    }
  }
  return false;
}
