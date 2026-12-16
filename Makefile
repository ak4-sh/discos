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
OBJCOPY = $(CROSS_COMPILE)objcopy

CPPFLAGS += -Ikernel

ASFLAGS = --32 -march=i586
CFLAGS = -m32 -march=i386 -std=c11 -O2 -Wall -Wextra -Wpedantic \
         -ffreestanding -fno-pie -fno-pic -fno-stack-protector \
         -fno-asynchronous-unwind-tables -fno-unwind-tables \
         -mno-mmx -mno-sse -mno-sse2
LDFLAGS = -m elf_i386 -T kernel/arch/x86/linker.ld --build-id=none -z noexecstack
SCHEDULER ?= rr
ifeq ($(SCHEDULER),rr)
SCHEDULER_SOURCE = kernel/sched/rr_priority_scheduling

CPPFLAGS += -DRR_SCHEDULING
else ifeq ($(SCHEDULER),rms)
SCHEDULER_SOURCE = kernel/sched/scheduling
CPPFLAGS += -DRMS_SCHEDULING
else
$(error Unknown scheduler '$(SCHEDULER)'; choose rr or rms)
endif

BUILD_DIR = build/$(SCHEDULER)

SOURCES = kernel/arch/x86/memos_2 kernel/kernel \
          kernel/sched/threading kernel/memory/mem_utils \
          kernel/common/utils kernel/arch/x86/interrupts \
          kernel/sched/lookup_table kernel/common/ringbuffer \
          kernel/memory/paging $(SCHEDULER_SOURCE) \
          kernel/memory/pmm kernel/memory/vmm \
          kernel/memory/kernel_allocator kernel/fs/filesystem \
          kernel/fs/syscalls kernel/drivers/keyboard kernel/user_img
ifeq ($(FS_TEST),1)
ifneq ($(SCHEDULER),rr)
$(error The RAM disk thread tests require SCHEDULER=rr)
endif
BUILD_DIR = build/test-$(SCHEDULER)
CPPFLAGS += -DRAMDISK_TEST
SOURCES += tests/test_file
CPPFLAGS += -Itests
KERNEL = kernel-test.elf
else
KERNEL = kernel.elf
endif
OBJECTS = $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(SOURCES)))

QEMU ?= qemu-system-i386
MEMORY ?= 1024
IMAGE ?= memos-2.img
STORAGE_IMAGE ?= storage.img
QEMU_FLAGS = -m $(MEMORY) -display cocoa,zoom-to-fit=on,show-cursor=on

.PHONY: all clean run run-kernel test test-kernel FORCE
all: $(KERNEL)

# Boot the static exported image independently of the source build.
run:
	$(QEMU) $(QEMU_FLAGS) -drive file=$(IMAGE),format=raw,if=ide,index=0 \
		-drive file=$(STORAGE_IMAGE),format=raw,if=ide,index=1 -boot c

# QEMU can load this Multiboot ELF directly to test the current source.
run-kernel: kernel.elf
	$(QEMU) $(QEMU_FLAGS) -kernel kernel.elf \
		-drive file=$(STORAGE_IMAGE),format=raw,if=ide,index=0

$(KERNEL): $(OBJECTS) kernel/arch/x86/linker.ld FORCE
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

$(BUILD_DIR)/%.o: %.s | $(BUILD_DIR)
	mkdir -p $(@D)
	$(AS) $(ASFLAGS) -o $@ $<

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	mkdir -p $(@D)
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


USER_BUILD_DIR = build/user
USER_SOURCES = user/main.c user/lib/syscall.c user/test_file.c user/lib/ringbuffer.c user/lib/utils.c
USER_OBJECTS = $(patsubst user/%.c,$(USER_BUILD_DIR)/%.o,$(USER_SOURCES))
USER_OBJECTS += $(USER_BUILD_DIR)/start.o

.PHONY: user
user: $(USER_BUILD_DIR)/shell.elf
$(BUILD_DIR)/kernel/user_img.o: $(USER_BUILD_DIR)/shell.bin

$(USER_BUILD_DIR)/shell.elf: $(USER_OBJECTS) user/linker.ld
	$(LD) -m elf_i386 -T user/linker.ld --build-id=none \
		-z noexecstack -o $@ $(USER_OBJECTS)

$(USER_BUILD_DIR)/%.o: user/%.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -Iuser -MMD -MP -c $< -o $@

$(USER_BUILD_DIR)/%.o: user/%.s
	mkdir -p $(@D)
	$(AS) $(ASFLAGS) -o $@ $<

$(USER_BUILD_DIR)/shell.bin: $(USER_BUILD_DIR)/shell.elf
	$(OBJCOPY) -O binary $< $@

-include $(USER_OBJECTS:.o=.d)
