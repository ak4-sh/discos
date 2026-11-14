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
stack_bottom:
.skip 16384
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
    cli
    hlt
    jmp .Lhalt
.size _start, . - _start

.section .text.routines, "ax"
.code32
.global _setup_gdt
.type _setup_gdt, @function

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


.section .note.GNU-stack, "", @progbits
