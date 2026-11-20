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
OBJECTS = build/memos_2.o build/kernel.o build/threading.o build/mem_utils.o build/utils.o build/interrupts.o build/scheduling.o build/lookup_table.o build/ringbuffer.o

QEMU ?= qemu-system-i386
MEMORY ?= 1024
IMAGE ?= memos-2.img
QEMU_FLAGS = -m $(MEMORY) -display cocoa,zoom-to-fit=on

.PHONY: all clean run run-kernel
all: kernel.elf

# Boot the static exported image independently of the source build.
run:
	$(QEMU) $(QEMU_FLAGS) -drive file=$(IMAGE),format=raw -boot c

# QEMU can load this Multiboot ELF directly to test the current source.
run-kernel: kernel.elf
	$(QEMU) $(QEMU_FLAGS) -kernel kernel.elf

kernel.elf: $(OBJECTS) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)

build/%.o: %.s | build
	$(AS) $(ASFLAGS) -o $@ $<

build/%.o: %.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build:
	mkdir -p $@

clean:
	rm -rf build kernel.elf

-include $(OBJECTS:.o=.d)
