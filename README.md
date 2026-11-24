# MICROS
Akash Sivanandan

## Overview
MICROS is a kernel with pre-emptive rate monotonic scheduling, with individual
stacks for each thread. 

### File breakdown

1. `kernel.c` 
Contains the entry point of the C code. We query the GRUB memory map, 
setup the GDT, the IDT, and then remap the PIC and PIT and enable interrupts.
For the purpose of easy demoing, we also start 4 threads with different
periodicity, that each update their tick count when active. 

2. `memos_2.s`
Sets up the initial CPU state before calling `kernel.c`. `memos_2` also contains
all the ISR stubs for the reserved 32 interrupts, along with stubs for IRQ 0 and
our custom software interrupt 48. 

We also have routines for loading the GDT, setting up the IDT and setting up the
PIC, checking the TSC, along with checking if FPU is present and setting it up if so. 

3. `generate_lookup_table.py`
Short python script to generate the Liu Leyland bounds for 0 to 255 tasks in
advance, so that we don't waste compute in  computing these larege thresholds. 

4. 
    -  `interrupts.c`
    Contains constructors for loading IDT, also contains setup code for the PIT and
    handlers for IRQ 0, ISR 48 and a generic exception handler for other IRQs that
    acknowledges the PIC. 
    - `interupts.h`
    Header file containing function signatures for public methods in
    `interrupts.c`

5. `linker.ld`
Linker script for packaging our binary. We want to start at 1 MB since the space
below is often messy and a pain to deal with. We setup multiboot alignment, and
make sure to discard exception handling frames etc. 

6. `lookup_table.c` and `lookup_table.h`
Contains lookup table for querying the Liu Leyland bounds for 0 to MAX_THREADS. 

7. `mem_utils.c`
Mainly contains code from MEMOS 2. We build a local copy of the GRUB memory map,
and account for the space occupied by the kernel. This is known to us due to our
bookmarks for `kernel_start` and `kernel_end` as defined in our linker script. 

8. `mem_utils.h`
Contains method definitions for public use functions in `mem_utils.c`

9. `scheduling.c` 
Contains the local variables for keeping track of our thread state. The ready
heap contains a list of pointers to TCBs stored in our backing array. Contains
functions for checking if any periodic threads are due to be released, and then
adds them to the ready queue after updating their status to READY if so. Also
contains our scheduling logic.

Threads are assigned priority by ascending order
of their Period, i.e. shorter periods get to go first. In case of a tie we break the
tie with the smaller Thread ID, since our Thread IDs are monotonically
increasing. When we want to schedule, we check if the highest priority thread in
the ready heap has precedence over the current running task. If so, that task
gets pre-empted and its context gets saved for later. 

10. `scheduling.h`
Contains function definitions for public use functions in `scheduling.c`

11. `threading.c`
Contains constructors for TCBs. Also includes functions to fake the initial
context of a thread that's launching for the first time. Also contains our
thread_entry function that gets executed whenever a thread is active. This
function loads the function associated with a thread, and handles the returns. 

12. `threading.h`
Contains function definitions for public use functions in `threading.c`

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

Each implementation has its own build directory, so switching does not require
`make clean`. Both implement `scheduling.h`: initialize with `scheduler_init()`,
create threads with `thread_create()`, and let the common interrupt handlers call
`scheduler_tick()`, `scheduler_thread_exit()`, and `schedule(ticks)`.
Scheduler calls and thread creation require interrupts to be disabled.
`ThreadArgs_t.metadata` supplies RMS period/cost; `ThreadArgs_t.priority` supplies
RR priority. RR ignores RMS metadata and uses weighted round robin between
queues: four high turns, two medium turns, then one low turn. Empty queues are
skipped, and each queue rotates its threads FIFO. A higher-priority arrival does
not interrupt an active slice. The current quantum is 1000 ticks (about one
second at the 1 kHz timer rate).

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




