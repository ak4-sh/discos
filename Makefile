# Override CROSS_COMPILE for a differently named ELF toolchain.
CROSS_COMPILE ?= i686-elf-
AS = $(CROSS_COMPILE)as
# Prefer cross GCC; Clang can emit i386 ELF on macOS as well.
ifneq ($(shell command -v $(CROSS_COMPILE)gcc 2>/dev/null),)
CC = $(CROSS_COMPILE)gcc
else
CC = clang --target=i386-unknown-none-elf
endif
LD = $(CROSS_COMPILE)ld

ASFLAGS = --32 -march=i586
CFLAGS = -m32 -march=i386 -std=c11 -O2 -Wall -Wextra -Wpedantic \
         -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
         -fno-asynchronous-unwind-tables -fno-unwind-tables \
         -mno-mmx -mno-sse -mno-sse2
LDFLAGS = -m elf_i386 -T linker.ld --build-id=none -z noexecstack
SCHEDULER ?= rr
ifeq ($(SCHEDULER),rr)
SCHEDULER_SOURCE = rr_priority_scheduling
CPPFLAGS += -DRR_SCHEDULING
else ifeq ($(SCHEDULER),rms)
SCHEDULER_SOURCE = scheduling
CPPFLAGS += -DRMS_SCHEDULING
else
$(error Unknown scheduler '$(SCHEDULER)'; choose rr or rms)
endif

BUILD_DIR = build/$(SCHEDULER)
SOURCES = memos_2 kernel threading mem_utils utils interrupts lookup_table ringbuffer paging $(SCHEDULER_SOURCE) pmm vmm kernel_allocator filesystem syscalls
ifeq ($(FS_TEST),1)
ifneq ($(SCHEDULER),rr)
$(error The RAM disk thread tests require SCHEDULER=rr)
endif
BUILD_DIR = build/test-$(SCHEDULER)
CPPFLAGS += -DRAMDISK_TEST
SOURCES += test_file
KERNEL = kernel-test.elf
else
KERNEL = kernel.elf
endif
OBJECTS = $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(SOURCES)))

QEMU ?= qemu-system-i386
MEMORY ?= 1024
IMAGE ?= memos-2.img
QEMU_FLAGS = -m $(MEMORY) -display cocoa,zoom-to-fit=on

.PHONY: all clean run run-kernel test test-kernel FORCE
all: $(KERNEL)

# Boot the static exported image independently of the source build.
run:
	$(QEMU) $(QEMU_FLAGS) -drive file=$(IMAGE),format=raw -boot c

# QEMU can load this Multiboot ELF directly to test the current source.
run-kernel: kernel.elf
	$(QEMU) $(QEMU_FLAGS) -kernel kernel.elf

$(KERNEL): $(OBJECTS) linker.ld FORCE
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

$(BUILD_DIR)/%.o: %.s | $(BUILD_DIR)
	$(AS) $(ASFLAGS) -o $@ $<

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR):
	mkdir -p $@

clean:
	rm -rf build kernel.elf kernel-test.elf

test-kernel:
	$(MAKE) FS_TEST=1 SCHEDULER=rr all

test: test-kernel
	python3 tests/run_ramdisk.py "$(QEMU)" kernel-test.elf

-include $(OBJECTS:.o=.d)
