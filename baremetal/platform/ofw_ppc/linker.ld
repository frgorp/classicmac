ENTRY(_start)
OUTPUT_FORMAT(elf32-powerpc)
OUTPUT_ARCH(powerpc:common)

SECTIONS
{
    /* Load at 16 MB: clear of Open Firmware vectors (0x0000..0x2FFF) and
       within +-32 MB absolute branch (ba) range for exception trampolines. */
    . = 0x01000000;

    .text ALIGN(4096) : AT(0x00000000) {
        KEEP(*(.text.entry))
        *(.text .text.*)
    }

    .rodata ALIGN(4096) : {
        *(.rodata .rodata.*)
    }

    .init_array ALIGN(8) : {
        __init_array_start = .;
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
        KEEP(*(.init_array))
        __init_array_end = .;
    }

    .data ALIGN(4096) : {
        *(.data .data.*)
        *(.sdata .sdata.*)
    }

    .bss ALIGN(4096) : {
        __bss_start = .;
        *(COMMON)
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        __bss_end = .;
    }

    __kernel_end = .;
}
