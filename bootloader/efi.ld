/* The bootloader for UEFI. Nothing in it depends on where it goes in memory, so it says that this is address 0. */
OUTPUT_FORMAT(binary)

SECTIONS
{
    . = 0;
    .start : { *(.start) }
    .rest : { *(.text .text.* .rodata .rodata.* .data .data.* .bss .bss.* COMMON) }
    .files : { *(.files) }
    _end = .;

    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
