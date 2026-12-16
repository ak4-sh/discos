/*
 * @file
 * @brief Allocator implementation for generic allocations of any size in the
 * kernel
 * */

#include "kernel_allocator.h"
#include "vmm.h"

// magic number for slab: translates to BEEF SLAB
#define SLAB_MAGIC 0xBEEF51ABu
// magic number for large allocations: BIG BOIS
#define LARGE_MAGIC 0xB16B0155u

/*
 * @brief struct to store the slab buffer associated
 * with each slab cache along with a slab count
 * */
struct SlabList {
  Slab *buf;
  unsigned count;
};

/*
 * @brief struct for representing an individual slab cache
 *
 * Each slab acache contains a free buffer, a full buffer and
 * a partially full buffer.
 *
 * When attempting to allocate an object to a slab cache, we
 * prefer to allocate from the partially full buffer first.
 *
 * If there are no partially full slabs, then we attempt to
 * allocate from the free buffer.
 *
 * If the free buffer is empty then we grow our slab cache by another page to
 * accomodate the new data.
 *
 * @note I haven't implemented any sort of eviction policy for now, since I
 * don't really know if it makes sence to implement eviction for sensitive
 * objects
 * */
struct SlabCache {
  SlabList free_buffer;           ///< all objects free
  SlabList partially_full_buffer; ///< some objects free, prefer to allocate
                                  ///< from here initially
  SlabList full_buffer;           ///< no free objects
  unsigned obj_size;              ///< size of objects being stored in the cache
  unsigned min_slabs;             ///< never shrink below this many slabs
  unsigned num_slabs;             ///< slabs currently owned (all three lists)
};

/*
 * @brief struct to represent the header
 * of a free object
 *
 * Contains a pointer to the next free object
 * */
struct FreeObject {
  FreeObject *next; // lives in the first 4 bytes of a free object
};

static const struct {
  unsigned size, min_slabs;
} cache_config[] = {
    {64, 2}, {128, 2}, {256, 1}, {512, 1}, {1024, 4},
};

#define NUM_CACHES (sizeof(cache_config) / sizeof(cache_config[0]))

/*
 * @brief Struct to store slabs
 *
 * Each slab is identified by a magic number, 0xBEEF51ABu,
 * i.e. BEEFSLAB
 *
 * */
struct Slab {
  uint32_t magic;
  struct Slab *next, *prev; // links in the cache's free/partial/full list
  struct SlabCache *cache;  // owner, so kfree can find the object size
  FreeObject *free_list;    // first free object in this slab (intrusive)
  unsigned active_objects;  // objects currently allocated
  unsigned total_objects;   // objects this slab holds
};

/*
 * @brief struct to store large allocations,
 * i.e. greater than our limit of 1 KiB
 *
 * In these cases we directly request pages via the VMM
 * instead of using the existing slabs
 * */
typedef struct {
  uint32_t magic;
  uint32_t npages;
} LargeHeader;

static SlabCache caches[NUM_CACHES];
static void list_add(SlabList *l, Slab *s);
static void list_remove(SlabList *l, Slab *s);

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
  slab->magic = SLAB_MAGIC;

  slab->free_list = NULL;

  for (unsigned k = 0; k < count; k++) {
    FreeObject *free_obj = (FreeObject *)(first + k * cache->obj_size);
    free_obj->next = slab->free_list;
    slab->free_list = free_obj;
  }

  list_add(&cache->free_buffer, slab);
  cache->num_slabs++;
  return false;
}

/*
 * @brief Shrink cache via its free list while
 * maintaining at least `cache->min_slabs` count of pages
 *
 * @params[in] cache cache to be shrunk
 * */
static bool shrink_cache(SlabCache *cache) {
  bool err;
  Slab *slab;
  if (cache == NULL)
    return true;

  while (cache->free_buffer.count > cache->min_slabs &&
         cache->free_buffer.buf) {
    slab = cache->free_buffer.buf;

    list_remove(&cache->free_buffer, slab);
    cache->num_slabs--;
    err = vmm_free((uint32_t)(uintptr_t)slab, 1);
    if (err)
      return true;
  }

  return false;
}

/*
 * @brief Initialise the slab caches with the initial
 * amounts as defined in cache_config enum
 *
 * Since the caches are 0 initialised at the start,
 * this function entails calling `grow_cache` until
 * we obtain required number of pages
 * to fulfill for our initial config
 * */
bool kmalloc_init(void) {
  for (unsigned i = 0; i < NUM_CACHES; i++) {
    caches[i] = (SlabCache){.obj_size = cache_config[i].size,
                            .min_slabs = cache_config[i].min_slabs};

    for (unsigned j = 0; j < caches[i].min_slabs; j++) {
      if (grow_cache(&caches[i]))
        return true;
    }
  }
  return false;
}

/*
 * @brief Return pointer to slab cache that is the closest fit
 * to a given size. Returns NULL if the passed size is too large
 *
 * @params[in] size size of item we want to store
 * */
static SlabCache *best_fit_cache(size_t size) {
  for (unsigned i = 0; i < NUM_CACHES; i++) {
    if (caches[i].obj_size >= size)
      return &caches[i];
  }

  return NULL;
}

/*
 * @brief Helper function to remove given `Slab` from the `SlabList`
 *
 * @params[in] l `SlabList` to be updated
 * @params[in] s `Slab` to be removed from `SlabList`
 * */
static void list_remove(SlabList *l, Slab *s) {

  if (s->prev)
    s->prev->next = s->next;

  else
    l->buf = s->next;

  if (s->next)
    s->next->prev = s->prev;

  l->count--;
}

/*
 * @brief Helper function to add a `Slab` to a `SlabList`
 *
 * @params[in] l `SlabList` to be updated
 * @params[in] s `Slab` to be added to `SlabList`
 * */
static void list_add(SlabList *l, Slab *s) {
  s->prev = NULL;
  s->next = l->buf;

  if (l->buf)
    l->buf->prev = s;

  l->buf = s;
  l->count++;
}

/*
 * @brief move s given`Slab` from a source `SlabList` to a destination
 * `SlabList`
 *
 * @params[in] src `SlabList` source
 * @params[in] dest `SlabList` destination
 * @param[in] s `Slab` to be moved
 * */
static bool slab_move(SlabList *src, SlabList *dest, Slab *s) {
  if (src == NULL || dest == NULL || s == NULL)
    return true;

  list_remove(src, s);
  list_add(dest, s);
  return false;
}

/*
 * @brief generic malloc implementation to be used for allocation in the kernel
 *
 * Search for the best fitting cache for the size specified. If no cache fits,
 * then we request the required number of pages from the VMM directly.
 *
 * @note The total size requested from the VMM is the requested size plus the
 * size of a `LargeHeader` to mark the entry (add 8 bytes to the required size)
 * and round up to the nearest page
 *
 * @note We disable maskable interrupts during `kmalloc` execution and resotre
 * flags before return
 *
 * @params[in] size Size of memory to be allocated
 *
 * @warning **DO NOT USE IN USERSPACE**
 * */
void *kmalloc(size_t size) {
  uint32_t f = irq_save();
  SlabCache *c = best_fit_cache(size);
  bool err;
  uint32_t virt_addr;
  Slab *curr;
  SlabList *from;

  if (c == NULL) {
    // For large allocations, we request pages from VMM directly
    uint32_t n = (size + 4095 + sizeof(LargeHeader)) >> 12;
    err = vmm_alloc(n, PAGE_WRITABLE, &virt_addr);
    if (err)
      goto failure_path;

    LargeHeader *header = (LargeHeader *)(uintptr_t)virt_addr;
    header->magic = LARGE_MAGIC;
    header->npages = n;

    irq_restore(f);
    return (void *)(header + 1);
  }

  curr = c->partially_full_buffer.buf;
  if (curr == NULL)
    curr = c->free_buffer.buf;
  if (curr == NULL) {
    if (grow_cache(c))
      goto failure_path;
    curr = c->free_buffer.buf;
  }

  if (curr->active_objects == 0)
    from = &c->free_buffer;
  else
    from = &c->partially_full_buffer;

  FreeObject *obj = curr->free_list;
  curr->free_list = obj->next;
  curr->active_objects++;

  if (curr->free_list == NULL)
    slab_move(from, &c->full_buffer, curr);
  else if (from == &c->free_buffer)
    slab_move(from, &c->partially_full_buffer, curr);

  irq_restore(f);
  return obj;

failure_path:
  irq_restore(f);
  return NULL;
}

/*
 * @brief Generic free implementation to free pointers assigned by `kmalloc`
 * */
void kfree(void *ptr) {
  uint32_t f = irq_save();
  if (ptr == NULL)
    goto exit_path;

  uintptr_t page = (uintptr_t)ptr & ~(uintptr_t)0xFFF;
  uint32_t magic = *(uint32_t *)page;

  if (magic == SLAB_MAGIC) {
    Slab *slab = (Slab *)page;
    SlabCache *c = slab->cache;

    if (slab->active_objects == 0)
      goto exit_path; // nothign allocated

    uintptr_t first = page + sizeof(Slab);
    if ((uintptr_t)ptr < first ||
        ((uintptr_t)ptr - first) % c->obj_size != 0) // not
                                                     // aligned
                                                     // correctly
      goto exit_path;

    SlabList *from;
    if (slab->active_objects == slab->total_objects)
      from = &c->full_buffer;
    else
      from = &c->partially_full_buffer;

    FreeObject *obj = (FreeObject *)ptr;
    obj->next = slab->free_list;
    slab->free_list = obj;
    slab->active_objects--;

    if (slab->active_objects == 0) {

      slab_move(from, &c->free_buffer, slab);
      shrink_cache(c);

    } else if (from == &c->full_buffer) {

      slab_move(from, &c->partially_full_buffer, slab);
    }

  } else if (magic == LARGE_MAGIC) {
    if ((uintptr_t)ptr != page + sizeof(LargeHeader))
      goto exit_path;
    LargeHeader *header = (LargeHeader *)page;
    vmm_free((uint32_t)page, header->npages);
  }

exit_path:
  irq_restore(f);
  return;
}
