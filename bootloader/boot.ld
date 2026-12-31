/* Where the bootloader goes in memory: the first 512 bytes where the BIOS puts them, and the rest right behind them. */
OUTPUT_FORMAT(binary)

SECTIONS
{
    . = 0x7c00;
    .start : { *(.start) }
    .rest : { *(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.* COMMON) }
    .files : { *(.files) }
    _end = .;
    ASSERT(. <= 0x90000, "RYGAN and its programs don't fit in the memory that the BIOS can load them to")

    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
