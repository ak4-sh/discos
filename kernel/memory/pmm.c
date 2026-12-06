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

static inline Node node_get(unsigned order, uint32_t node_index) {
  uint32_t b = WIDTH_POWER(order);
  uint32_t bits = 1u << b;
  uint32_t offset = node_index << b;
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

static inline void node_put(unsigned order, uint32_t node_index, Node node) {
  uint32_t b = WIDTH_POWER(order);
  uint32_t bits = 1u << b;
  uint32_t offset = node_index << b;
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

static inline bool is_reserved(uint32_t frame) {
  uint32_t word_idx = frame >> 5;
  uint32_t status = reserved_pages[word_idx];
  return status & (1u << (frame & KEEP_LOWER_FIVE_BITS));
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

  for (unsigned order = 1; order <= 20; order++) {
    uint32_t nodes = MAX_FRAMES >> order;
    for (uint32_t node_index = 0; node_index < nodes; node_index++) {
      rebuild_node(order, node_index);
    }
  }

  for (unsigned order = 0; order <= 10; order++) {
    for (uint32_t node_index = 0; node_index < (MAX_FRAMES >> order);
         node_index++) {
      if (!node_fully_free(order, node_get(order, node_index)))
        continue;
      if (order == 10 ||
          !node_fully_free(order + 1, node_get(order + 1, node_index >> 1)))
        free_blocks[order]++;
    }
  }
}

/* Rebuild one node from its two children */
static void rebuild_node(unsigned order, uint32_t node_index) {
  Node left = node_get(order - 1, 2 * node_index);
  Node right = node_get(order - 1, 2 * node_index + 1);

  Node parent;
  if (order <= 10 && node_fully_free(order - 1, left) &&
      node_fully_free(order - 1, right)) {
    parent.longest = order + 1; // merge
    parent.count = 1u << order;
  } else {
    parent.longest =
        left.longest > right.longest ? left.longest : right.longest;
    parent.count = left.count + right.count;
  }
  node_put(order, node_index, parent);
}

// Rebuild a node's ancestors upto the root
static void fix_up(unsigned order, uint32_t node_index) {
  for (unsigned k = order + 1; k <= 20; ++k) {
    node_index >>= 1; // parent's index
    rebuild_node(k, node_index);
  }
}

/*
 * Allocate a node of the requested order.
 *
 * Can allocate a block of max size 4 MiB, to
 * min size 4 KiB
 *
 * Returns:
 *  - false if no error
 *  - true if we fail
 * */
bool alloc_pages(unsigned order, uint32_t *result) {
  if (order > 10)
    return true;
  Node left;
  unsigned curr_order = 20;
  uint32_t curr_index = 0;
  unsigned split_from = 0;

  bool found_free = false;

  if (node_get(20, 0).longest < order + 1)
    return true; // nothing big enough anywhere

  while (curr_order > order) {
    left = node_get(curr_order - 1, 2 * curr_index);
    if (left.longest >= order + 1)
      curr_index *= 2;
    else
      curr_index = curr_index * 2 + 1;

    curr_order--;

    if (!found_free &&
        node_fully_free(curr_order, node_get(curr_order, curr_index)) &&
        curr_order <= 10) {
      found_free = true;
      split_from = curr_order;
    }
  }

  // Block split_from is gone; one free half remains at each order below it
  free_blocks[split_from]--;
  for (unsigned k = order; k < split_from; k++)
    free_blocks[k]++;

  // now, we have a block of order curr_order,
  // and we have index curr_index
  *result = curr_index << (order + 12);
  node_put(order, curr_index, (Node){.count = 0, .longest = 0});
  fix_up(order, curr_index);
  return false;
}

bool free_pages(uint32_t addr) {
  if (addr & 0xFFF)
    return true;

  uint32_t frame = addr >> 12;

  if (is_reserved(frame))
    return true;

  uint32_t node_index = frame;
  unsigned order = 0;
  while (node_get(order, node_index).longest != 0) {
    if (order == 10)
      return true;

    order++;
    node_index >>= 1;
  }

  // we have the desired block now
  // we need to check if the passed addr is at the start
  //
  if (frame & ((1u << order) - 1))
    return true;

  node_put(order, node_index,
           (Node){.longest = order + 1, .count = 1u << order});
  fix_up(order, node_index);

  /* free_blocks: find how far it merged */
  unsigned merged_to = order;
  uint32_t i = node_index;
  // keep traversing up the tree until we reach a node that is not fully free
  while (merged_to < 10 &&
         node_fully_free(merged_to + 1, node_get(merged_to + 1, i >> 1))) {
    merged_to++;
    i >>= 1;
  }

  for (unsigned k = order; k < merged_to; k++)
    free_blocks[k]--;       // each merge absorbed a free buddy at order k
  free_blocks[merged_to]++; // the final merged block

  return false;
}

bool acquire_frame(uint32_t *addr) { return alloc_pages(0, addr); }

bool free_frame(uint32_t addr) { return free_pages(addr); }
