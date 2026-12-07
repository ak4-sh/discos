.section .rodata.user_image, "a"
.balign 16

.global user_image_blob_start
.global user_image_blob_end

user_image_blob_start:
    .incbin "build/user/shell.bin"
user_image_blob_end:

.section .note.GNU-stack, "", @progbits
