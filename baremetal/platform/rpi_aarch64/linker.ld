ENTRY(_start)

SECTIONS
{
    /* Standard Raspberry Pi 64-bit kernel8.img load address */
    . = 0x00080000;

    .text ALIGN(4096) : {
        KEEP(*(.text.entry))
        *(.text*)
    }

    .rodata ALIGN(4096) : {
        *(.rodata*)
    }

    .init_array ALIGN(8) : {
        __init_array_start = .;
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
        KEEP(*(.init_array))
        __init_array_end = .;
    }

    .data ALIGN(4096) : {
        *(.data*)
    }

    .bss ALIGN(4096) : {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        . = ALIGN(16);
        __bss_end = .;
    }

    kernel_end = .;

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note*)
        *(.comment*)
    }
}
