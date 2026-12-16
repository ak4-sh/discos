#define USER_IMAGE_BASE 0x40000000u
/* Include the shell's zero-initialized test buffers (see user/linker.ld). */
#define USER_IMAGE_END 0x40210000u
#define USER_IMAGE_SIZE (USER_IMAGE_END - USER_IMAGE_BASE)
#define USER_IMAGE_PAGES (USER_IMAGE_SIZE / 4096u)

#define USER_ENTRY 0x40000000u
#define USER_THREAD_RETURN 0x4000001Du
