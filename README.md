# MICROS
Akash Sivanandan

## Overview
DISCOS is a kernel with a ramdisk filesystem, virtual memory, a userspace, (very rudimentary) user level
threads and a ramdisk filesystem

In the interest of time, and since we have quite a lot of files, I'll be
presenting an abbreviated overview, instead of going file-by-file. 


The submission can be broken down into three main directories:
1. `kernel/`: this contains the bulk of the implementation, and hence I will
   dive deeper into it a little below. 
2. `user/`: Contains a very rudimentary shell, and the port of the provided
   filesystem tests. 
3. `tools/`: Contains a small python script to generate Liu-Leyland bounds to a
   C array to be used during RMS scheduling. 



### Detailed breakdown
The kernel binary consists of 2 main sections:

The kernel itself, and the userspace code binary that we include using `incbin`. Since loading arbitrary binaries would require parsing and interacting with some form of persistent storage along with parsing ELF headers to parse all the other sections, bundling the userspace application into the kernel binary was the best compromise I could find. During the build process, we independently build an ELF binary of the `user/` directory, and then copy it as a raw binary into the kernel's final binary, bookmarked with various markers defined in `kernel/user_img.s` and the metadata stored in `user_img_metadata.h`. 


Other than these, the kernel has the following major modules:
* `arch/`: contains interrupt impelementation specific to pentium era processors
  and a linker file for x86
* `common/`: contains a generic ringbuffer implementation that can be used with
  any type in `kernel/common/ringbuffer.c`, and `kernel/common/utils.c` contains
  a miscellaneous set of util functions used commonly throughout the kernel. 
* `drivers/`: Contains a keyboard driver implementation, mostly based off our
  first assignment. 
* `fs/`: contains filesystem iplementation along with interrupt safe syscall wrappers
* `kernel.c`: initial load point of the kernel
* `memory/`: contains implementations for the pmm, the vmm and the kernel
  general allocator (SLAB allocator)
* `sched/`: contains scheduling implementation for both a weighted RR and the
  RMS implementation from our MICROS assignment


## Building

### Requirements
- An ELF cross toolchain providing `i686-elf-as` and `i686-elf-ld`.
- Either `i686-elf-gcc` or Clang with support for the `i386-unknown-none-elf` target.
- GNU Make.
- `qemu-system-i386` to run the kernel.


### Build

From the repository root:

```sh
make
```

This produces `kernel.elf`. The build uses cross GCC when available,
otherwise it falls back to Clang.

To rebuild from scratch:

```sh
make clean
make
```

### Scheduler selection

Round robin is the default. Select either implementation at build or boot:

```sh
make SCHEDULER=rr
make SCHEDULER=rms
make run-kernel SCHEDULER=rr
```


### Run

Build and boot the current kernel directly in QEMU:

```sh
make run-kernel
```

The default memory allocation is 1024 MiB. To change it:

```sh
make run-kernel MEMORY=128
```


## References

### References that were used for MICROS
* [OSDev IDT setup tutorial](https://wiki.osdev.org/GDT_Tutorial#The_IDT_and_why_it's_needed)
* [Caling conventions for external functions](https://wiki.osdev.org/System_V_ABI#i386)
* [Setting up the PIC](https://wiki.osdev.org/8259_PIC)
* [GDT tutorial](https://wiki.osdev.org/GDT_Tutorial)
* [PIT setup OSDev](https://wiki.osdev.org/Programmable_Interval_Time)
* [In depth details for IDT](https://wiki.osdev.org/Interrupts_Tutorial)
* [Specs and in depth details for GDT setup](https://wiki.osdev.org/Global_Descriptor_Table)
* [TSC reference](https://www.felixcloutier.com/x86/rdtsc)
* [RMS reference(specifically the Liu Leyland threshold)](https://en.wikipedia.org/wiki/Rate-monotonic_scheduling#Examples)
* [Reference functions for assembly routines](https://wiki.osdev.org/Inline_Assembly/Examples#I/O_access)
* [FPU setup](https://wiki.osdev.org/FPU)

### References that were used for DISCOS
* [OSDEV PS2 keyboard Commands]( https://wiki.osdev.org/PS/2_Keyboard#Commands )
* [Paging reference OSDev](https://wiki.osdev.org/X86_Paging#Example)
* [Page frame allocator reference OSDev](https://wiki.osdev.org/Writing_A_Page_Frame_Allocator)
* [Some helpful notes on buddy allocators and other allocators in general](https://www.gingerbill.org/article/2021/12/02/memory-allocation-strategies-006/)
* [General OSDev reference on allocator strategies](https://wiki.osdev.org/Page_Frame_Allocation)
* [Some helpful context for loading userspace processes]( https://wiki.osdev.org/Loading_a_Process )
* [Getting to Ring 3](https://wiki.osdev.org/Getting_to_Ring_3)
* [TSS setup](https://wiki.osdev.org/Task_State_Segment)
* [Slub allocator reference](https://cs341.cs.illinois.edu/coursebook/Malloc#case-study-slub-allocator-slab-allocation)

