.section .text.start
.code32
.global _start
.extern user_main
.extern user_bss_start
.extern user_bss_end

_start:
    cld
    andl $-16, %esp

    movl $user_bss_start, %edi
    movl $user_bss_end, %ecx
    subl %edi, %ecx
    xorl %eax, %eax
    rep stosb

    call user_main


1:
    pause
    jmp 1b


.global user_thread_return
user_thread_return:
    movl $16, %eax 
    int $0x31
1:
    pause
    jmp 1b
