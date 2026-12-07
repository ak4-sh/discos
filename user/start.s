.section .text.start
.code32
.global _start
.extern user_main

_start:
    cld
    andl $-16, %esp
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
