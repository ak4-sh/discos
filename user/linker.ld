OUTPUT_FORMAT(elf32-i386)
OUTPUT_ARCH(i386)
ENTRY(_start)

SECTIONS
{
    . = 0x40000000;
    user_image_start = .;

    .text : {
        *(.text.start)
        *(.text .text.*)
    }

    .rodata ALIGN(4096) : {
        *(.rodata .rodata.*)
    }

    .data ALIGN(4096) : {
        *(.data .data.*)
    }

    .bss ALIGN(4096) (NOLOAD) : {
        user_bss_start = .;
        *(COMMON)
        *(.bss .bss.*)
        user_bss_end = .;
    }

    . = ALIGN(4096);
    user_image_end = .;
}
