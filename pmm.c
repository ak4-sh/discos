#include "pmm.h"
#include "mem_utils.h"
#include <stdbool.h>
#include <stdint.h>

/*
 * Plan for replacing the current bitmap based
 * allocator with a buddy allocation strategy.
 *
 * I'm thinking of representing the buddy system as an
 * order 20 binary tree.
 *
 * Max order allowed would be 10 (so 4 MB blocks at max)
 * and min order would be 0 (so page-level granularity)
 *
 * Each node carries 2 augmentations:
 *
 *   - longest: largest fully free order in the node's subtree, including
 *     the node itself, plus 1. 0 means nothing free.
 *     (A fully free order-2 node has longest = 3.)
 *     Range 0 .. min(k + 1, 11). Orders above 10 cap at 11 since
 *     blocks never merge past order 10.
 *
 *   - count: number of free frames in the subtree.
 *     Range 0 .. 2^k, needs k + 1 bits.
 *     Not stored at order 0 (count == longest).
 *
 *   Bits per field and entry width (entry = [count | longest]):
 *
 *     order   longest  count   entry
 *     0       1        -       1
 *     1       2        2       4
 *     2       2        3       8
 *     3-4     3        4-5     8
 *     5-6     3        6-7     16
 *     7-11    4        8-12    16
 *     12-20   4        13-21   32
 *
 *
 *     So this means that for storing order 0, we need only a bitmap
 *
 *     For all arrays I'm thinking of using uint32_t as the array type,
 *     what just changes is how many nodes I'd require
 *
 *
 *
 * These augmentations will only apply from level of order 0 to order
 * 10.
 *
 * After this, from order 11 to order 20 are basically summaries.
 *
 * Order 11 would be a summary of all the 4 MB nodes, then order 12 would b ea
 * summary of all the 8 MB nodes,
 * etc etc until we have the root
 *
 * I will also keep an 11 element array that stores the no. of free blocks in
 * each level. Since levels 11 to 20 are basically summaries, we don't need the
 * no. of free blocks for them.
 *
 * BUt I think I would also need a bitmap to mark reserved pages
 *
 **/

static const uint64_t page_offset_mask = 0x0000000000000FFF;
static const uint64_t page_frame_mask = 0xFFFFFFFFFFFFF000;
#define MAX_FRAMES (1u << 20)

static unsigned region_count;

static uint32_t reserved_pages[MAX_FRAMES / 32];
static uint32_t free_blocks[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

// no. of uint32_t words required per order type:
// ( max frames >> k ) * width required by node / 32
//
//
// and for width: width is 2^b
//
// b is:
//
// if k = 0, then b = 0,
// if k = 1, then b = 2,
// if 2 <=  k < 5, b = 3
// if 5 <= k < 12, b = 4
// else if 12 <= k < 21, b = 5
//

#define WIDTH_POWER(k)                                                         \
  ((k) == 0 ? 0 : (k) == 1 ? 2 : (k) < 5 ? 3 : (k) < 12 ? 4 : 5)

#define LEVEL_WORDS(k) (MAX_FRAMES >> ((k) + 5 - WIDTH_POWER(k)))

#define DECLARE_LEVEL(k) static uint32_t level_##k[LEVEL_WORDS(k)]
#define KEEP_LOWER_FIVE_BITS 0x1F

// bits used by `longest` inside an entry, by entry width
#define LONGEST_BITS(k)                                                        \
  (WIDTH_POWER(k) == 0   ? 1                                                   \
   : WIDTH_POWER(k) == 2 ? 2                                                   \
   : WIDTH_POWER(k) == 3 ? 3                                                   \
                         : 4)

DECLARE_LEVEL(0);
DECLARE_LEVEL(1);
DECLARE_LEVEL(2);
DECLARE_LEVEL(3);
DECLARE_LEVEL(4);
DECLARE_LEVEL(5);
DECLARE_LEVEL(6);
DECLARE_LEVEL(7);
DECLARE_LEVEL(8);
DECLARE_LEVEL(9);
DECLARE_LEVEL(10);
DECLARE_LEVEL(11);
DECLARE_LEVEL(12);
DECLARE_LEVEL(13);
DECLARE_LEVEL(14);
DECLARE_LEVEL(15);
DECLARE_LEVEL(16);
DECLARE_LEVEL(17);
DECLARE_LEVEL(18);
DECLARE_LEVEL(19);
DECLARE_LEVEL(20);

static void rebuild_node(unsigned k, uint32_t j);

typedef struct {
  uint32_t longest;
  uint32_t count;
} Node;

static uint32_t *const level_table[21] = {
    level_0,  level_1,  level_2,  level_3,  level_4,  level_5,  level_6,
    level_7,  level_8,  level_9,  level_10, level_11, level_12, level_13,
    level_14, level_15, level_16, level_17, level_18, level_19, level_20,
};

static inline Node node_get(unsigned order, uint32_t index) {
  uint32_t b = WIDTH_POWER(order);
  uint32_t bits = 1u << b;
  uint32_t offset = index << b;
  uint32_t mask = bits == 32 ? UINT32_MAX : (1u << bits) - 1;
  uint32_t shift = offset & KEEP_LOWER_FIVE_BITS;
  uint32_t longest_bits = LONGEST_BITS(order);

  uint32_t word = level_table[order][offset >> 5];
  uint32_t res = (word >> (shift)) & mask;

  Node node = {.longest = res & ((1u << longest_bits) - 1),
               .count = order == 0 ? res : res >> longest_bits

  };
  return node;
}

static inline void node_put(unsigned order, uint32_t index, Node node) {
  uint32_t b = WIDTH_POWER(order);
  uint32_t bits = 1u << b;
  uint32_t offset = index << b;
  uint32_t mask = bits == 32 ? UINT32_MAX : (1u << bits) - 1;
  uint32_t shift = offset & KEEP_LOWER_FIVE_BITS;
  uint32_t longest_bits = LONGEST_BITS(order);
  uint32_t res =
      order == 0 ? node.longest : (node.count << longest_bits) | node.longest;

  uint32_t *word = &level_table[order][offset >> 5];
  *word = (*word & ~(mask << shift)) | ((res & mask) << shift);
}

static inline bool node_fully_free(unsigned order, Node n) {
  return n.count == (1u << order);
}

static inline void clear_reserved(uint64_t addr) {
  uint32_t frame = (uint32_t)(addr >> 12);
  uint32_t frame_idx = frame >> 5;
  uint32_t reserved_mask = ~(1u << (frame & KEEP_LOWER_FIVE_BITS));
  reserved_pages[frame_idx] &= reserved_mask;
}

void pmm_init(void) {
  for (uint32_t w = 0; w < MAX_FRAMES / 32; w++) {
    reserved_pages[w] = UINT32_MAX;
    level_0[w] = 0;
  }

  for (unsigned k = 0; k <= 10; k++)
    free_blocks[k] = 0;

  const uint64_t limit = (uint64_t)MAX_FRAMES << 12; // 4 GiB
  region_count = memory_region_count();

  for (unsigned i = 0; i < region_count; ++i) {
    const MemoryRange *region = memory_region_at(i);
    uint64_t start = (region->start + page_offset_mask) & page_frame_mask;
    uint64_t end = region->end & page_frame_mask;

    for (uint64_t addr = start; addr < end; addr += 4096) {
      clear_reserved(addr);
      node_put(0, (uint32_t)(addr >> 12), (Node){.longest = 1, .count = 1});
    }
  }

  for (unsigned k = 1; k <= 20; k++) {
    uint32_t nodes = MAX_FRAMES >> k;
    for (uint32_t j = 0; j < nodes; j++) {
      rebuild_node(k, j);
    }
  }

  for (unsigned k = 0; k <= 10; k++) {
    for (uint32_t j = 0; j < (MAX_FRAMES >> k); j++) {
      if (!node_fully_free(k, node_get(k, j)))
        continue;
      if (k == 10 || !node_fully_free(k + 1, node_get(k + 1, j >> 1)))
        free_blocks[k]++;
    }
  }
}

/* Rebuild one node from its two children */
static void rebuild_node(unsigned k, uint32_t j) {
  Node l = node_get(k - 1, 2 * j);
  Node r = node_get(k - 1, 2 * j + 1);

  Node parent;
  if (k <= 10 && node_fully_free(k - 1, l) && node_fully_free(k - 1, r)) {
    parent.longest = k + 1; // merge
    parent.count = 1u << k;
  } else {
    parent.longest = l.longest > r.longest ? l.longest : r.longest;
    parent.count = l.count + r.count;
  }
  node_put(k, j, parent);
}

// Rebuild a node's ancestors upto the root
static void fix_up(unsigned order, uint32_t index) {
  for (unsigned k = order + 1; k <= 20; ++k) {
    index >>= 1; // parent's index
    rebuild_node(k, index);
  }
}
