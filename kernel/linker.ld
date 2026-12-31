/* Where each part of the kernel goes in memory, and what may be done with it. */
ENTRY(start)

PHDRS
{
    text   PT_LOAD FLAGS(5); /* read and run */
    rodata PT_LOAD FLAGS(4); /* read only */
    data   PT_LOAD FLAGS(6); /* read and write */
}

SECTIONS
{
    /* The top 2 GiB of the address space. The bootloader counts on this too. */
    . = 0xffffffff80000000;

    .text : { *(.text .text.*) } :text

    . = ALIGN(CONSTANT(MAXPAGESIZE));
    .rodata : { *(.rodata .rodata.*) } :rodata

    . = ALIGN(CONSTANT(MAXPAGESIZE));
    .data : {
        KEEP(*(.limine_requests))
        *(.data .data.*)
    } :data
    .bss : { *(.bss .bss.* COMMON) } :data

    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
