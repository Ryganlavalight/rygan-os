/* Where the bootloader goes in memory: the first 512 bytes where the BIOS puts them, and the rest right behind them. */
OUTPUT_FORMAT(binary)

SECTIONS
{
    . = 0x7c00;
    .text : { *(.start) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    .bss : { *(.bss .bss.* COMMON) }
    ASSERT(. <= 0x7c00 + 18 * 512, "The bootloader has to fit on the first track of a floppy disk")
    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
