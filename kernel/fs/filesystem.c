#include "filesystem.h"
#include "common/utils.h"
#include "memory/kernel_allocator.h"
#include "memory/vmm.h"
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FILESYSTEM_SIZE 2097152
#define RAMDISK_BLOCK_SIZE 256
#define INODE_SIZE 64
#define INODE_ARR_SIZE 256
#define INODE_STARTING_IDX 1
#define SUPERBLOCK_IDX 0
#define BITMAP_BLOCKS 4
#define DIRENTRY_SIZE 16
#define REQ_PAGES (FILESYSTEM_SIZE / 4096)

#define BITMAP_STARTING_IDX (INODE_STARTING_IDX + INODE_ARR_SIZE)
#define DATA_BLOCKS_START (BITMAP_STARTING_IDX + BITMAP_BLOCKS)
#define TOTAL_BLOCKS (FILESYSTEM_SIZE / RAMDISK_BLOCK_SIZE)
#define NUM_DATA_BLOCKS (TOTAL_BLOCKS - DATA_BLOCKS_START)
#define INODES_PER_BLOCK (RAMDISK_BLOCK_SIZE / INODE_SIZE)
#define NUM_INODES (INODE_ARR_SIZE * INODES_PER_BLOCK)
#define DIRENTRY_PER_BLOCK (RAMDISK_BLOCK_SIZE / DIRENTRY_SIZE)

#define MAX_PATHNAME_LEN 300
typedef struct Block {
  uint8_t data[RAMDISK_BLOCK_SIZE];
} Block;

typedef struct SuperBlock {
  uint32_t free_blocks;
  uint32_t free_inodes;
  uint32_t first_free_block;
  uint8_t reserved[RAMDISK_BLOCK_SIZE - (3 * sizeof(uint32_t))];
} __attribute__((packed)) SuperBlock;

typedef struct Inode {
  char type[4];
  uint32_t size;
  uint32_t location[10];
  bool read;
  bool write;
  uint8_t reserved[INODE_SIZE - 50];
} Inode;

typedef struct IndexBlock {
  uint32_t blocks[RAMDISK_BLOCK_SIZE / sizeof(uint32_t)];
} IndexBlock;

typedef struct RamDisk {
  uint8_t *ptr;
  SuperBlock *sb;
  Inode *inodes;
} RamDisk;

typedef char FileName[14];

typedef struct DirectoryEntry {
  FileName name;
  uint16_t inode_idx;
} DirectoryEntry;

typedef struct {
  DirectoryEntry entries[DIRENTRY_PER_BLOCK];
} DirBlock;

static OpenFileTable *oft = NULL;

static RamDisk rd;
static char INODE_REG[] = "reg";
static char INODE_DIR[] = "dir";

static inline void mem_zero(void *dst, uint32_t bytes) {
  uint32_t n_dwords = bytes >> 2;
  __asm__ volatile("rep stosl"
                   : "+D"(dst),
                     "+c"(n_dwords) // EDI = dst, ECX = dword count
                   : "a"(0)         // EAX = value to store
                   : "memory");
}

static inline void *memcpy(void *dst, const void *src, size_t n) {
  void *ret = dst;
  __asm__ volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(n) : : "memory");
  return ret;
}

static inline int memcmp(void *dst, const void *src, size_t n) {
  const uint8_t *p = dst, *q = src;
  if (n == 0)
    return 0;

  __asm__ volatile("repe cmpsb" : "+S"(p), "+D"(q), "+c"(n) : : "memory", "cc");
  return (int)*(p - 1) - (int)*(q - 1);
}

static void *block_address(uint32_t block_idx) {
  return rd.ptr + block_idx * RAMDISK_BLOCK_SIZE;
}

static void set_inode_as_dir(Inode *inode) {
  memcpy(inode->type, &INODE_DIR, 4);
}

static void set_inode_as_reg(Inode *inode) {
  memcpy(inode->type, &INODE_REG, 4);
}

static uint8_t *get_bitmap(void) { return block_address(BITMAP_STARTING_IDX); }

static bool get_dir_entry(Inode *dir, uint32_t idx, bool allocate,
                          DirectoryEntry **res) {
  uint32_t block_idx;

  if (get_inode_block(dir, idx / DIRENTRY_PER_BLOCK, &block_idx, allocate))
    return true;

  DirBlock *block = block_address(block_idx);
  *res = &block->entries[idx % DIRENTRY_PER_BLOCK];
  return false;
}

static void mark_occupied(uint32_t idx) {
  uint8_t *bitmap = get_bitmap();
  uint32_t bit = idx % 8;
  uint32_t byte_idx = idx / 8;
  bitmap[byte_idx] |= (1u << bit);
}

static bool is_occupied(uint32_t idx) {
  uint8_t *bitmap = get_bitmap();
  uint32_t bit = idx % 8;
  uint32_t byte_idx = idx / 8;
  return bitmap[byte_idx] & (1u << bit);
}

static bool is_free(uint32_t idx) { return !is_occupied(idx); }

static void mark_free(uint32_t idx) {
  uint8_t *bitmap = get_bitmap();
  uint32_t bit = idx % 8;
  uint32_t byte_idx = idx / 8;
  bitmap[byte_idx] &= ~(1u << bit);
}

static size_t strnlen(const char *buf) {
  size_t len = 0;
  while (len < MAX_PATHNAME_LEN && buf[len] != '\0') {
    len++;
  }
  return len;
}

static bool split(const char *in, const char d, char ***out, size_t *n) {
  size_t len = 0;
  len = strnlen(in);
  size_t l = 0, r = 0;
  size_t buf_len = 8;
  size_t words_found = 0;

  char **res = kmalloc(sizeof(char *) * buf_len);
  if (res == NULL) {
    goto cleanup_routine;
  }

  while (r < len) {
    if (in[r] == d) {
      size_t word_len = (r - l + 1);
      char *tmp = kmalloc(word_len * sizeof(char));

      if (tmp == NULL)
        goto cleanup_routine;

      memcpy(tmp, in + l, (r - l));
      tmp[r - l] = '\0';

      if (words_found + 1 == buf_len) {
        buf_len *= 2;
        char **new_buf = kmalloc(buf_len * sizeof(char *));

        if (new_buf == NULL) {
          kfree(tmp);
          goto cleanup_routine;
        }

        memcpy(new_buf, res, words_found * sizeof(char *));
        kfree(res);
        res = new_buf;
      }
      res[words_found] = tmp;

      words_found++;
      l = r + 1;
    }
    r++;
  }
  if (l < len) {
    if (words_found + 1 == buf_len) {
      buf_len++;
      char **new_buf = kmalloc(buf_len * sizeof(char *));

      if (new_buf == NULL)
        goto cleanup_routine;

      memcpy(new_buf, res, words_found * sizeof(char *));
      kfree(res);
      res = new_buf;
    }

    char *tmp = kmalloc(len - l + 1 * sizeof(char));
    if (tmp == NULL)
      goto cleanup_routine;

    memcpy(tmp, in + l, len - l);
    tmp[len - l] = '\0';
    res[words_found] = tmp;
    words_found++;
  }

  *out = res;
  *n = words_found;
  return false;
cleanup_routine:
  for (size_t i = 0; i < words_found; i++) {
    kfree(res[i]);
  }

  kfree(res);
  return true;
}

bool filesystem_init(OpenFileTable *table) {

  if (table == NULL)
    fatal("passed null open file table pointer");

  uint32_t virt_addr;
  if (vmm_alloc(REQ_PAGES, PAGE_WRITABLE, &virt_addr)) {
    fatal("Failed to allocate 2 MB for filesystem");
  }

  oft = table;

  rd.ptr = (uint8_t *)(uintptr_t)virt_addr;
  mem_zero(rd.ptr, FILESYSTEM_SIZE);

  SuperBlock *sb = block_address(SUPERBLOCK_IDX);

  sb->free_inodes = NUM_INODES;
  sb->free_blocks = NUM_DATA_BLOCKS;
  sb->first_free_block = DATA_BLOCKS_START;
  rd.sb = sb;
  rd.inodes = block_address(INODE_STARTING_IDX);

  Inode *root = &rd.inodes[0];
  root->size = 0;
  rd.sb->free_inodes--;
  set_inode_as_dir(root);

  for (int i = 0; i < DATA_BLOCKS_START; i++) {
    mark_occupied(i);
  }

  return false;
}

bool alloc_block(uint32_t *res) {
  if (rd.sb->free_blocks == 0) {
    return true;
  }

  uint32_t start = rd.sb->first_free_block - DATA_BLOCKS_START;
  for (uint32_t i = 0; i < NUM_DATA_BLOCKS; i++) {
    uint32_t idx = DATA_BLOCKS_START + (start + i) % NUM_DATA_BLOCKS;

    if (is_free(idx)) {
      mark_occupied(idx);
      *res = idx;
      rd.sb->free_blocks--;
      if (idx + 1 < TOTAL_BLOCKS) {
        rd.sb->first_free_block = idx + 1;
      } else {
        rd.sb->first_free_block = DATA_BLOCKS_START;
      }
      mem_zero(block_address(idx), RAMDISK_BLOCK_SIZE);
      return false;
    }
  }
  return true;
}

bool free_block(uint32_t idx) {
  if (idx < DATA_BLOCKS_START || idx >= TOTAL_BLOCKS) {
    return true;
  }

  if (is_free(idx))
    return true;

  mark_free(idx);
  rd.sb->free_blocks++;
  rd.sb->first_free_block =
      idx < rd.sb->first_free_block ? idx : rd.sb->first_free_block;

  return false;
}

bool alloc_inode(bool is_reg, uint32_t *res) {
  if (rd.sb->free_inodes == 0)
    return true;

  for (int i = 0; i < NUM_INODES; i++) {
    Inode *inode = &rd.inodes[i];
    if (inode->type[0] == 0) {
      mem_zero(inode, sizeof(Inode));
      if (is_reg)
        set_inode_as_reg(inode);
      else
        set_inode_as_dir(inode);

      inode->read = true;
      inode->write = true;

      rd.sb->free_inodes--;
      *res = i;
      return false;
    }
  }
  return true;
}

bool free_inode_blocks(Inode *inode) {
  for (uint32_t i = 0; i < 10; i++) {
    if (inode->location[i] == 0)
      continue;

    if (i < 8) {
      if (free_block(inode->location[i])) {
        return true;
      }
    } else if (i == 8) {

      IndexBlock *b = block_address(inode->location[8]);
      for (uint32_t j = 0; j < RAMDISK_BLOCK_SIZE / sizeof(uint32_t); j++) {
        if (b->blocks[j] != 0) {
          if (free_block(b->blocks[j]))
            return true;
        }
      }

      if (free_block(inode->location[i]))
        return true;

    } else if (i == 9) {
      IndexBlock *outer_idx_block = block_address(inode->location[9]);

      for (uint32_t j = 0; j < RAMDISK_BLOCK_SIZE / sizeof(uint32_t); j++) {
        if (outer_idx_block->blocks[j] == 0)
          continue;

        IndexBlock *inner_block = block_address(outer_idx_block->blocks[j]);

        for (uint32_t k = 0; k < RAMDISK_BLOCK_SIZE / sizeof(uint32_t); k++) {
          if (inner_block->blocks[k] != 0) {
            if (free_block(inner_block->blocks[k]))
              return true;
          }
        }
        if (free_block(outer_idx_block->blocks[j]))
          return true;
      }
      if (free_block(inode->location[9]))
        return true;
    }
  }
  return false;
}

bool free_inode(uint32_t idx) {
  if (idx >= NUM_INODES || idx == 0)
    return true;

  Inode *inode = &rd.inodes[idx];
  if (inode->type[0] == 0) {
    // inode already free, so this is a double free
    return true;
  }

  if (free_inode_blocks(inode))
    return true;

  mem_zero(inode, sizeof(Inode));
  rd.sb->free_inodes++;
  return false;
}

static bool ensure_block(uint32_t *i, bool alloc) {
  if (*i != 0)
    return false;

  if (!alloc)
    // block not present and no allocation to be done
    return true;

  return alloc_block(i);
}

bool get_inode_block(Inode *i, uint32_t n, uint32_t *res, bool alloc) {
  uint32_t *slot;

  if (n < 8) {
    slot = &i->location[n];
  } else if (n >= 8 && n < 72) {
    // index block location is zeroed out
    if (ensure_block(&i->location[8], alloc))
      return true;

    IndexBlock *ib = block_address(i->location[8]);

    uint32_t single_indirect_offset = n - 8;
    slot = &ib->blocks[single_indirect_offset];
  } else if (n >= 72 && n < 4168) {

    if (ensure_block(&i->location[9], alloc))
      return true;

    IndexBlock *ob = block_address(i->location[9]);

    uint32_t single_indirect_offset = (n - 72) / 64;

    if (ensure_block(&ob->blocks[single_indirect_offset], alloc))
      return true;

    IndexBlock *ib = block_address(ob->blocks[single_indirect_offset]);
    uint32_t double_indirect_offset = (n - 72) % 64;

    if (ensure_block(&ib->blocks[double_indirect_offset], alloc))
      return true;

    slot = &ib->blocks[double_indirect_offset];
  } else {
    return true;
  }

  if (ensure_block(slot, alloc))
    return true;
  *res = *slot;
  return false;
}

bool search_dir(Inode *d, const FileName *n, uint32_t *res) {
  uint32_t num_entries = d->size / sizeof(DirectoryEntry);
  for (uint32_t i = 0; i < num_entries; i++) {
    DirectoryEntry *e = NULL;
    if (get_dir_entry(d, i, false, &e))
      return true;
    if (e->name[0] == '\0')
      continue;

    if (memcmp((void *)e->name, (void *)n, sizeof(FileName)) == 0) {
      *res = e->inode_idx;
      return false;
    }
  }
  return true;
}

bool dir_remove(Inode *d, const FileName *n) {
  uint32_t num_entries = d->size / sizeof(DirectoryEntry);
  for (uint32_t i = 0; i < num_entries; i++) {

    DirectoryEntry *e = NULL;
    if (get_dir_entry(d, i, false, &e))
      return true;

    bool is_last_slot = i == num_entries - 1;

    if (e->name[0] == '\0')
      continue;

    if (memcmp((void *)e->name, (void *)n, sizeof(FileName)) == 0) {
      mem_zero(e, sizeof(DirectoryEntry));
      if (is_last_slot)
        d->size -= sizeof(DirectoryEntry);

      return false;
    }
  }
  return true;
}

bool dir_add(Inode *d, const DirectoryEntry e) {
  uint32_t num_entries = d->size / sizeof(DirectoryEntry);
  for (uint32_t i = 0; i < num_entries; i++) {
    DirectoryEntry *slot;
    if (get_dir_entry(d, i, false, &slot))
      return true;

    if (slot->name[0] == '\0') {
      *slot = e;
      return false;
    }
  }

  DirectoryEntry *slot;
  if (get_dir_entry(d, num_entries, true, &slot))
    return true;

  *slot = e;
  d->size += sizeof(DirectoryEntry);
  return false;
}

bool is_dir_empty(Inode *d) {
  uint32_t num_entries = d->size / sizeof(DirectoryEntry);

  for (uint32_t i = 0; i < num_entries; i++) {
    DirectoryEntry *slot;
    if (get_dir_entry(d, i, false, &slot))
      return false;

    if (slot->name[0] != '\0')
      return false;
  }
  return true;
}

bool path_lookup(const char *p, uint32_t *res) {
  if (p == NULL || p[0] != '/')
    return true;

  size_t n = 0;
  char **o = NULL;
  if (split(p, '/', &o, &n))
    return true;

  bool err = false;
  uint32_t cur = 0;

  for (size_t k = 0; k < n; k++) {
    size_t len = strnlen(o[k]);

    if (len == 0)
      continue;

    if (len > sizeof(FileName)) {
      err = true;
      break;
    }

    FileName name = {0};
    memcpy(name, o[k], len);

    Inode *dir = &rd.inodes[cur];
    if (memcmp(dir->type, INODE_DIR, 4) != 0) {
      err = true;
      break;
    }
    if (search_dir(dir, &name, &cur)) {
      err = true;
      break;
    }
  }

  for (size_t k = 0; k < n; k++)
    kfree(o[k]);
  kfree(o);

  if (!err)
    *res = cur;
  return err;
}

bool path_parent(const char *pth, uint32_t *p, FileName *n) {
  if (pth == NULL || pth[0] != '/')
    return true;

  char **o = NULL;
  size_t l = 0;
  if (split(pth, '/', &o, &l))
    return true;

  bool err = false;

  size_t last = l;
  for (size_t k = l; k-- > 0;) {
    if (o[k][0] != '\0') {
      last = k;
      break;
    }
  }
  if (last == l) {
    err = true;
    goto out;
  }

  uint32_t cur = 0;
  for (size_t k = 0; k < last; k++) {
    size_t len = strnlen(o[k]);
    if (len == 0)
      continue;
    if (len > sizeof(FileName)) {
      err = true;
      goto out;
    }

    FileName name = {0};
    memcpy(name, o[k], len);

    Inode *dir = &rd.inodes[cur];
    if (memcmp(dir->type, INODE_DIR, 4) != 0 || search_dir(dir, &name, &cur)) {
      err = true;
      goto out;
    }
  }

  if (memcmp(rd.inodes[cur].type, INODE_DIR, 4) != 0) {
    err = true;
    goto out;
  }

  size_t len = strnlen(o[last]);
  if (len > sizeof(FileName)) {
    err = true;
    goto out;
  }
  FileName tmp = {0};
  memcpy(tmp, o[last], len);
  memcpy(*n, tmp, sizeof(FileName));
  *p = cur;

out:
  for (size_t k = 0; k < l; k++)
    kfree(o[k]);
  kfree(o);
  return err;
}

int create_node(char *p, bool is_reg) {
  uint32_t res;
  FileName n;

  if (path_parent(p, &res, &n) == true) {
    return -1;
  }

  Inode *dir = &rd.inodes[res];

  uint32_t existing;
  if (!search_dir(dir, &n, &existing))
    return -1;

  uint32_t file_idx;

  DirectoryEntry e = {0};
  memcpy(e.name, &n, sizeof(FileName));
  if (alloc_inode(is_reg, &file_idx))
    return -1;
  e.inode_idx = file_idx;

  if (dir_add(dir, e)) {
    free_inode(file_idx);
    return -1;
  }

  return 0;
}

int rd_creat(char *p) { return create_node(p, true); }

int rd_mkdir(char *p) { return create_node(p, false); }

bool fd_table_init(FdTable **t, size_t capacity) {
  if (t == NULL || capacity == 0 ||
      capacity > SIZE_MAX / sizeof(FileDescriptor))
    return true;

  FdTable *table = kmalloc(sizeof(*table));

  if (table == NULL)
    return true;

  FileDescriptor *fds = kmalloc(capacity * sizeof(FileDescriptor));
  if (fds == NULL) {
    kfree(table);
    return true;
  }

  for (size_t i = 0; i < capacity; i++) {
    if (i < 3)
      fds[i] = FD_RESERVED;
    else
      fds[i] = FD_UNUSED;
  }

  table->fds = fds;
  table->max_count = capacity;
  *t = table;
  return false;
}

bool openfile_table_init(OpenFileTable **t, size_t capacity) {
  if (t == NULL || capacity == 0 || capacity > SIZE_MAX / sizeof(File))
    return true;

  OpenFileTable *table = kmalloc(sizeof(*table));
  if (table == NULL)
    return true;

  File *files = kmalloc(sizeof(*files) * capacity);
  if (files == NULL) {
    kfree(table);
    return true;
  }

  for (size_t i = 0; i < capacity; i++)
    files[i] = (File){0};

  table->files = files;
  table->max_count = capacity;
  *t = table;
  return false;
}

bool alloc_open_file(OpenFileTable *t, Inode *i, uint32_t *idx) {
  if (t == NULL || i == NULL || idx == NULL)
    return true;

  for (size_t j = 0; j < t->max_count; j++) {
    if (t->files[j].i == NULL) {
      t->files[j].i = i;
      t->files[j].c = 0;
      *idx = (uint32_t)j;
      return false;
    }
  }
  return true;
}

bool release_open_file(OpenFileTable *t, uint32_t i) {
  if (t == NULL)
    return true;

  if (i >= t->max_count)
    return true;

  if (t->files[i].i == NULL)
    return true;

  t->files[i] = (File){0};
  return false;
}

bool alloc_fd(FdTable *t, uint32_t i, FileDescriptor *fd) {
  if (t == NULL || fd == NULL || i == FD_UNUSED || i == FD_RESERVED)
    return true;

  for (size_t j = 0; j < t->max_count; j++) {
    if (t->fds[j] != FD_UNUSED)
      continue;

    t->fds[j] = i;
    *fd = (FileDescriptor)j;
    return false;
  }

  return true;
}

bool remove_fd(FdTable *t, FileDescriptor fd) {
  if (t == NULL || fd >= t->max_count || t->fds[fd] == FD_RESERVED ||
      t->fds[fd] == FD_UNUSED)
    return true;

  t->fds[fd] = UINT32_MAX;
  return false;
}

bool resolve_fd(FdTable *fds, OpenFileTable *files, FileDescriptor fd,
                uint32_t *res) {
  if (fds == NULL || files == NULL || fd >= fds->max_count || res == NULL)
    return true;

  uint32_t file_idx = fds->fds[fd];

  if (file_idx == FD_RESERVED || file_idx >= files->max_count ||
      file_idx == FD_UNUSED)
    return true;

  File *f = &files->files[file_idx];
  if (f->i == NULL)
    return true;

  *res = file_idx;
  return false;
}

int rd_open(char *p) {
  uint32_t n;
  if (path_lookup(p, &n))
    return -1;

  Inode *i = &rd.inodes[n];
  uint32_t out;

  if (alloc_open_file(oft, i, &out))
    return -1;

  if (out <= INT_MAX)
    return (int)out;

  release_open_file(oft, out);
  return -1;
}

bool get_inode_from_fd(FdTable *fdt, FileDescriptor fd, Inode **out) {
  if (out == NULL || fdt == NULL || fd >= fdt->max_count)
    return true;

  uint32_t idx = fdt->fds[fd];

  if (idx >= oft->max_count)
    return true;

  Inode *i = oft->files[idx].i;
  if (i == NULL)
    return true;

  *out = i;
  return false;
}

int rd_close(int open_file_idx) {
  if (open_file_idx < 0)
    return -1;

  uint32_t idx = (uint32_t)open_file_idx;
  if (release_open_file(oft, idx))
    return -1;

  return 0;
}

int rd_read(int open_file_idx, char *addr, int n) {
  if (open_file_idx < 0 || n < 0)
    return -1;

  if (n == 0)
    return 0;

  if (addr == NULL)
    return -1;

  uint32_t to_be_read = (uint32_t)n;
  uint32_t idx = (uint32_t)open_file_idx;

  if (idx >= oft->max_count)
    return -1;

  File *f = &oft->files[idx];
  Inode *i = f->i;

  if (i == NULL || i->type[0] == 0 ||
      memcmp(i->type, INODE_REG, sizeof(INODE_REG)) != 0)
    return -1;

  if (f->c >= i->size)
    return 0;

  uint32_t rem_bytes = i->size - f->c;

  if (rem_bytes > to_be_read)
    rem_bytes = to_be_read;

  uint32_t copied = 0;

  while (rem_bytes > 0) {
    uint32_t file_block = f->c / RAMDISK_BLOCK_SIZE;
    uint32_t offset = f->c % RAMDISK_BLOCK_SIZE;
    uint32_t block_idx;
    if (get_inode_block(i, file_block, &block_idx, false)) {
      if (copied > 0)
        return (int)copied;
      else
        return -1;
    }

    uint8_t *data = block_address(block_idx);

    uint32_t chunk = RAMDISK_BLOCK_SIZE - offset;
    if (chunk > rem_bytes)
      chunk = rem_bytes;

    memcpy(addr + copied, data + offset, chunk);

    f->c += chunk;
    copied += chunk;
    rem_bytes -= chunk;
  }

  return (int)copied;
}

int rd_write(int open_file_idx, char *addr, int n) {
  if (addr == NULL || n < 0)
    return -1;

  if (n == 0)
    return 0;

  uint32_t to_be_written = (uint32_t)n;

  if (oft->max_count <= (uint32_t)open_file_idx || open_file_idx < 0)
    return -1;

  File *f = &oft->files[open_file_idx];
  Inode *i = f->i;

  if (i == NULL || i->type[0] == 0 ||
      (memcmp(i->type, INODE_REG, sizeof(INODE_REG)) != 0))
    return -1;

  uint32_t rem_bytes = to_be_written;

  while (rem_bytes > 0) {
    uint32_t file_block = f->c / RAMDISK_BLOCK_SIZE;
    uint32_t offset = f->c % RAMDISK_BLOCK_SIZE;
    uint32_t block_idx;

    if (get_inode_block(i, file_block, &block_idx, true)) {
      if (rem_bytes < to_be_written)
        return (int)(to_be_written - rem_bytes);
      return -1;
    }
    uint8_t *data = block_address(block_idx);
    uint32_t chunk = RAMDISK_BLOCK_SIZE - offset;

    if (chunk > rem_bytes)
      chunk = rem_bytes;

    uint32_t written = to_be_written - rem_bytes;
    memcpy(data + offset, addr + written, chunk);

    f->c += chunk;
    rem_bytes -= chunk;

    if (f->c > i->size)
      i->size = f->c;
  }

  return (int)to_be_written;
}

int rd_lseek(int open_file_idx, int offset) {
  if (open_file_idx < 0 || offset < 0)
    return -1;

  if (open_file_idx > UINT32_MAX || offset > UINT32_MAX)
    return -1;

  uint32_t idx = (uint32_t)open_file_idx;
  uint32_t n = (uint32_t)offset;

  if (oft->max_count <= idx)
    return -1;

  File *file = &oft->files[idx];
  if (file == NULL || file->i == NULL)
    return -1;

  Inode *i = file->i;
  if (memcmp(i->type, INODE_DIR, sizeof(INODE_DIR)) == 0)
    return -1;

  if (n > i->size)
    n = i->size;

  file->c = n;
  return (int)n;
}

int rd_unlink(char *p) {
  uint32_t n;
  if (path_lookup(p, &n))
    return -1;

  if (n == 0)
    // root dir
    return -1;

  Inode *i = &rd.inodes[n];

  for (size_t c = 0; c < oft->max_count; c++) {
    if (oft->files[c].i == i) {
      return -1;
    }
  }

  // we know the file isn't open. We still need
  //  to check if it's a dir, and if so if it has any contents
  //
  bool is_dir = memcmp(i->type, INODE_DIR, sizeof(INODE_DIR)) == 0;

  if (is_dir && !is_dir_empty(i))
    return -1;

  uint32_t parent_idx;
  FileName name;
  if (path_parent(p, &parent_idx, &name))
    return -1;

  if (dir_remove(&rd.inodes[parent_idx], &name))
    return -1;

  if (free_inode(n))
    return -1;

  return 0;
}

int rd_readdir(int open_file_idx, char *addr) {
  if (open_file_idx < 0 || addr == NULL)
    return -1;

  uint32_t idx = (uint32_t)open_file_idx;

  if (idx >= oft->max_count)
    return -1;

  File *f = &oft->files[idx];

  if (f->i == NULL)
    return -1;

  Inode *i = f->i;
  bool is_dir = memcmp(i->type, INODE_DIR, sizeof(INODE_DIR)) == 0;
  if (!is_dir)
    return -1;

  while (f->c < i->size) {
    uint32_t entry_idx = f->c / sizeof(DirectoryEntry);
    DirectoryEntry *e;

    if (get_dir_entry(i, entry_idx, false, &e))
      return -1;

    f->c += sizeof(DirectoryEntry);

    if (e->name[0] == '\0')
      continue;

    memcpy(addr, e->name, 14);
    memcpy(addr + 14, &e->inode_idx, 2);
    return 1;
  }

  return 0;
}
// GDT entry 5.
int rd_chmod(char *p, AccessMode m) {
  uint32_t res;
  if (path_lookup(p, &res))
    return -1;

  Inode *i = &rd.inodes[res];
  i->read = m.read;
  i->write = m.write;
  return 0;
}

bool close_all_fds(FdTable *fdt) {
  if (fdt == NULL)
    return true;

  for (size_t i = 0; i < fdt->max_count; i++) {
    if (fdt->fds[i] == FD_RESERVED || fdt->fds[i] == FD_UNUSED)
      continue;

    FileDescriptor fd = fdt->fds[i];

    if (release_open_file(oft, fd))
      return true;

    fdt->fds[i] = FD_UNUSED;
  }

  return false;
}

int rd_file_size(int open_file_idx, uint32_t *out_size) {
  if (oft == NULL || open_file_idx < 0 || out_size == NULL)
    return -1;

  if ((size_t)open_file_idx >= oft->max_count)
    return -1;

  Inode *inode = oft->files[open_file_idx].i;
  if (inode == NULL)
    return -1;

  *out_size = inode->size;
  return 0;
}

int rd_rewind_dir(int open_file_idx) {
  if (open_file_idx < 0)
    return -1;

  if (open_file_idx > UINT32_MAX)
    return -1;

  uint32_t idx = (uint32_t)open_file_idx;

  if (oft->max_count <= idx)
    return -1;

  File *file = &oft->files[idx];
  if (file == NULL || file->i == NULL)
    return -1;

  Inode *i = file->i;
  if (memcmp(i->type, INODE_REG, sizeof(INODE_REG)) == 0)
    return -1;

  file->c = 0;
  return 0;
}
