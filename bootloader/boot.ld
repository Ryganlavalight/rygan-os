/* Where the bootloader goes in memory: the first 512 bytes where the BIOS puts them, and the rest right behind them. */
OUTPUT_FORMAT(binary)
NOCROSSREFS_TO(.start .rest .files)

SECTIONS
{
    . = 0x7c00;
    .start : { *(.start) }
    ASSERT(. == 0x7e00, "The first part has to have exactly 512 bytes")
    .rest : { *(.next) *(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.* COMMON) }
    .files : { *(.files) }
    sectors = (. - 0x7e00 + 511) / 512;
    ASSERT(. <= 0x90000, "RYGAN and its programs don't fit in the memory that the BIOS can load them to")

    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
