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
