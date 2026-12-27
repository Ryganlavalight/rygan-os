/* Where the bootloader goes in memory: the first 512 bytes where the BIOS puts them, and the rest right behind them. */
OUTPUT_FORMAT(binary)

SECTIONS
{
    . = 0x7c00;
    .text : { *(.start) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) *(.bss .bss.* COMMON) }

    /* The first 512 bytes load a floppy disk's first track, which has 18 sectors of 512 bytes. RYGAN comes after that. */
    ASSERT(. <= 0x7c00 + 18 * 512, "The bootloader has to fit on the first track of a floppy disk")
    . = 0x7c00 + 18 * 512;
    .files : { *(.files) }
    sectors = (SIZEOF(.files) + 511) / 512;
    ASSERT(. <= 0x90000, "RYGAN and its programs don't fit in the memory that the BIOS can load them to")

    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
