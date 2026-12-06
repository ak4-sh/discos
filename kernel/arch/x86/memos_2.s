.set MAGIC, 0x1BADB002
.set FLAGS, 0x00000003

/* Must be aligned within the first 8 KiB of the kernel file. */
.section .multiboot, "a"
    .balign 4
    .long MAGIC
    .long FLAGS
    .long -(MAGIC + FLAGS)

.section .bss, "aw", @nobits
.balign 16
# reserving an initial 32 kib stack
# for our kernel
stack_bottom:
.skip 32768
.global stack_top
stack_top:

.section .text, "ax"
.code32
.global _start
.type _start, @function
.extern kernel_main
_start:
    cli
    cld
    movl $stack_top, %esp
    xorl %ebp, %ebp

    subl $8, %esp
    pushl %ebx
    pushl %eax
    call kernel_main

.Lhalt:
    sti
    hlt
    jmp .Lhalt
.size _start, . - _start

.section .text.routines, "ax"
.code32
.global _setup_gdt
.type _setup_gdt, @function
.global _halt_routine
.type _halt_routine, @function
.global _load_idt
.type _load_idt, @function

# routine to setup gdt
# We pass a pointer to a
# GDTR
_setup_gdt:
    movl 4(%esp), %eax          # First C argument: pointer to GDTR operand
    lgdt (%eax)
    ljmp $0x08, $.reload_codesegment    # gdt_table[1]: kernel code

.reload_codesegment:
    movw $0x10, %ax             # gdt_table[2]: kernel data and stack
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    ret

# routine to load and setup
# IDT
_load_idt:
    movl 4(%esp), %eax
    lidt (%eax)
    ret

# macto to simplify
# writing a bunch of values
# to a specified port
.macro pic_write port, value
    movw $\port, %dx
    movb $\value, %al
    outb %al, %dx
.endm

.globl _setup_pic
.type _setup_pic, @function
# setup the master and slave PIC
# Only unmask IRQ 0
# TODO: unmask irq 1 if I get time
_setup_pic:
    pic_write 0x20, 0x11
    pic_write 0xA0, 0x11

    pic_write 0x21, 0x20
    pic_write 0xA1, 0x28

    pic_write 0x21, 0x04
    pic_write 0xA1, 0x02

    pic_write 0x21, 0x01
    pic_write 0xA1, 0x01

    pic_write 0x21, 0xFC    # Unmask IRQ0 and IRQ1 on the master PIC.
    pic_write 0xA1, 0xFF    # Keep all slave PIC IRQs masked.

    ret

# routine to check if floating point
# calculations are possible
# we check fpu status by querying cr0
.global _check_fpu
.type _check_fpu, @function
_check_fpu:
    movl %cr0, %edx
    andl $~0x0c, %edx
    movl %edx, %cr0

    subl $4, %esp
    movw $0xffff, (%esp)
    fninit
    fnstsw (%esp)
    cmpw $0, (%esp)
    leal 4(%esp), %esp
    jne .nofpu
    jmp .hasfpu

.hasfpu:
    movl $0, %eax
    ret

.nofpu:
    movl $1, %eax
    ret


.global _check_tst
.type _check_tst, @function
_check_tst:
    rdtsc                  # High 32 bits in EDX, low 32 bits in EAX.
    ret

.globl loadPageDirectory
.type loadPageDirectory, @function
loadPageDirectory:
push %ebp
mov %esp, %ebp
mov 8(%esp), %eax
mov %eax, %cr3
mov %ebp, %esp
pop %ebp
ret

.globl enablePaging
.type enablePaging, @function
enablePaging:
push %ebp
mov %esp, %ebp
movl %cr4, %eax
# Set CR4.PGE (bit 7) so that the CPU respects
# our global bit flag in page table entries
orl  $0x80, %eax
movl %eax, %cr4
mov %cr0, %eax
or $0x80000000, %eax
mov %eax, %cr0
mov %ebp, %esp
pop %ebp
ret


_halt_routine:
1: 
    cli
    hlt
    jmp 1b


.section .text.isr_stubs, "ax"
.code32

.macro isr_error_stub name
    isr_stub_\name\():
        call exception_handler
        iret
.endm

.macro isr_no_error_stub name
    isr_stub_\name\():
        call exception_handler
        iret
.endm

isr_no_error_stub 0
isr_no_error_stub 1
isr_no_error_stub 2
isr_no_error_stub 3
isr_no_error_stub 4
isr_no_error_stub 5
isr_no_error_stub 6
isr_no_error_stub 7
isr_error_stub    8
isr_no_error_stub 9
isr_error_stub    10
isr_error_stub    11
isr_error_stub    12
isr_error_stub    13
# Page faults push an error code followed by the saved EIP, CS and EFLAGS.
# This handler never returns, so no register restoration is needed.
isr_stub_14:
    cli
    cld
    mov %cr2, %eax
    mov (%esp), %ecx
    mov 4(%esp), %edx
    and $-16, %esp
    sub $4, %esp
    push %edx
    push %ecx
    push %eax
    call page_fault_handler
    ud2

isr_no_error_stub 15
isr_no_error_stub 16
isr_error_stub    17
isr_no_error_stub 18
isr_no_error_stub 19
isr_no_error_stub 20
isr_no_error_stub 21
isr_no_error_stub 22
isr_no_error_stub 23
isr_no_error_stub 24
isr_no_error_stub 25
isr_no_error_stub 26
isr_no_error_stub 27
isr_no_error_stub 28
isr_no_error_stub 29
isr_error_stub    30
isr_no_error_stub 31

.globl irq0_stub
.type irq0_stub, @function
.extern irq0_handler

irq0_stub:
    pushal
    pushl %ds
    pushl %es
    pushl %fs
    pushl %gs
    pushl %ss

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    cld

    movb $0x20, %al
    outb %al, $0x20

    movl %esp, %eax       # Save the frame address before aligning.
    andl $-16, %esp
    subl $12, %esp
    pushl %eax
    call irq0_handler

    movl %eax, %esp       # Restore whichever frame C selected.
    popl %ss
    popl %gs
    popl %fs
    popl %es
    popl %ds
    popal
    iret

.globl irq1_stub
.type irq1_stub, @function
.extern irq1_handler
irq1_stub:
    pushal
    pushl %ds
    pushl %es
    pushl %fs
    pushl %gs
    pushl %ss

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    cld

    movb $0x20, %al
    outb %al, $0x20

    movl %esp, %eax       # Save the frame address before aligning.
    andl $-16, %esp
    subl $12, %esp
    pushl %eax
    call irq1_handler

    movl %eax, %esp       # Restore whichever frame C selected.
    popl %ss
    popl %gs
    popl %fs
    popl %es
    popl %ds
    popal
    iret


.globl block_intr_stub
.type block_intr_stub, @function
.extern block_intr_handler

# Routine called when we fire a custom
# interrupt when a task finishes before
# its scheduled deadline
block_intr_stub:
    pushal
    pushl %ds
    pushl %es
    pushl %fs
    pushl %gs
    pushl %ss

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    cld
# first free position
# after the reserved IRQs
    movl %esp, %eax       # Save the frame address before aligning.
    andl $-16, %esp
    subl $12, %esp
    pushl %eax
    call block_intr_handler

    movl %eax, %esp       # Restore whichever frame C selected.
    popl %ss
    popl %gs
    popl %fs
    popl %es
    popl %ds
    popal
    iret



.globl reschedule_stub
.type reschedule_stub, @function
.extern reschedule_handler

# Routine called when we fire a custom
# interrupt when a task finishes before
# its scheduled deadline
reschedule_stub:
    pushal
    pushl %ds
    pushl %es
    pushl %fs
    pushl %gs
    pushl %ss

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    cld
# first free position
# after the reserved IRQs
    movl %esp, %eax       # Save the frame address before aligning.
    andl $-16, %esp
    subl $12, %esp
    pushl %eax
    call reschedule_handler

    movl %eax, %esp       # Restore whichever frame C selected.
    popl %ss
    popl %gs
    popl %fs
    popl %es
    popl %ds
    popal
    iret

.globl syscall_stub
.type syscall_stub, @function
.extern syscall_handler
syscall_stub:
    pushal
    pushl %ds
    pushl %es
    pushl %fs
    pushl %gs
    pushl %ss

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    cld

# first free position
# after the reserved IRQs
    movl %esp, %eax       # Save the frame address before aligning.
    andl $-16, %esp
    subl $12, %esp
    pushl %eax
    call syscall_handler

    movl %eax, %esp       # Restore whichever frame C selected.
    popl %ss
    popl %gs
    popl %fs
    popl %es
    popl %ds
    popal
    iret

.global fake_initial_context
.type fake_initial_context, @function

fake_initial_context:
    movl 4(%esp), %eax      # High end of the new thread's stack.
    andl $-16, %eax         # keep 16 byte alignment
    subl $68, %eax          # 17 words, including the fake return slot.

    movl $0x10,  0(%eax)    # SS
    movl $0x10,  4(%eax)    # GS
    movl $0x10,  8(%eax)    # FS
    movl $0x10, 12(%eax)    # ES
    movl $0x10, 16(%eax)    # DS

    movl $0,  20(%eax)       # EDI
    movl $0,  24(%eax)       # ESI
    movl $0,  28(%eax)       # EBP
    movl $0, 32(%eax)       # ESP slot skipped by popal
    movl $0, 36(%eax)       # EBX
    movl $0, 40(%eax)       # EDX
    movl $0, 44(%eax)       # ECX
    movl $0, 48(%eax)       # EAX

    movl 8(%esp), %edx
    movl %edx, 52(%eax)     # EIP = thread entry routine
    movl $0x08, 56(%eax)    # CS
    movl $0x202, 60(%eax)   # EFLAGS, with interrupts enabled
    movl $0, 64(%eax)       # Fake return slot
    ret                     # Return the frame address in EAX.


.global fake_initial_userspace_context
.type fake_initial_userspace_context, @function

fake_initial_userspace_context:
    movl 4(%esp), %eax      # High end of the new thread's stack.
    andl $-16, %eax         # keep 16 byte alignment
    subl $72, %eax          # 18 words, including user ESP and SS

    movl $0x10,  0(%eax)    # SS
    movl $0x23,  4(%eax)    # GS
    movl $0x23,  8(%eax)    # FS
    movl $0x23, 12(%eax)    # ES
    movl $0x23, 16(%eax)    # DS

    movl $0,  20(%eax)       # EDI
    movl $0,  24(%eax)       # ESI
    movl $0,  28(%eax)       # EBP
    movl $0, 32(%eax)       # ESP slot skipped by popal
    movl $0, 36(%eax)       # EBX
    movl $0, 40(%eax)       # EDX
    movl $0, 44(%eax)       # ECX
    movl $0, 48(%eax)       # EAX

    movl 8(%esp), %edx
    movl %edx, 52(%eax)     # EIP = thread entry routine
    movl $0x1B, 56(%eax)    # CS
    movl $0x202, 60(%eax)   # EFLAGS, with interrupts enabled
    movl 12(%esp), %edx     # Third argument: user stack pointer
    movl %edx, 64(%eax)     # User ESP
    movl $0x23, 68(%eax)    # User SS
    ret                     # Return the frame address in EAX.

.section .rodata.isr_stub_table, "a"
.balign 4
.global isr_stub_table
isr_stub_table:
    .irp vector,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
        .long isr_stub_\vector
    .endr

.section .user.text, "ax"
.code32
.global user_entry
.type user_entry, @function

user_entry:
    int $0x31

1:
    pause
    jmp 1b

.global user_entry_end
user_entry_end:

.section .note.GNU-stack, "", @progbits
