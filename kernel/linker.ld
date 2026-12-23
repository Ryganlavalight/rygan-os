/* Where each part of the kernel goes in memory, and what may be done with it. */
ENTRY(start)

PHDRS
{
    text   PT_LOAD FLAGS(5); /* read and run */
    rodata PT_LOAD FLAGS(4); /* read only */
    stack  PT_LOAD FLAGS(6); /* read and write */
    data   PT_LOAD FLAGS(6); /* read and write */
}

SECTIONS
{
    /* Limine wants kernels in the top 2 GiB of the address space. */
    . = 0xffffffff80000000;

    .text : { *(.text .text.*) } :text

    . = ALIGN(CONSTANT(MAXPAGESIZE));
    .rodata : { *(.rodata .rodata.*) } :rodata

    /* The stack fills up from top to bottom. Nothing is in the page below it,
       so a full stack crashes RYGAN instead of quietly overwriting other things. */
    . = ALIGN(CONSTANT(MAXPAGESIZE));
    stack_guard = .;
    . += CONSTANT(MAXPAGESIZE);
    .stack (NOLOAD) : { . += 64K; stack_top = .; } :stack

    . = ALIGN(CONSTANT(MAXPAGESIZE));
    .data : {
        KEEP(*(.limine_requests_start))
        KEEP(*(.limine_requests))
        KEEP(*(.limine_requests_end))
        *(.data .data.*)
    } :data
    .bss : { *(.bss .bss.* COMMON) } :data

    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
