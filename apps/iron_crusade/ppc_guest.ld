ENTRY(_iron_crusade_ppc_start)
SECTIONS
{
    . = 0x00000000;
    .text : {
        *(.text.entry)
        *(.text .text.*)
    }
    . = ALIGN(16);
    .rodata : {
        *(.rodata .rodata.*)
    }
    . = ALIGN(16);
    __got2_start = .;
    .got2 : {
        *(.got2)
    }
    __got2_end = .;
    . = ALIGN(16);
    /DISCARD/ : { *(.comment) *(.note.*) *(.eh_frame) *(.gnu.attributes) *(.sdata*) *(.sbss*) }
}
