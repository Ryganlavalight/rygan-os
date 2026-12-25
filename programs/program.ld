/* Where each part of a program goes in its memory. RYGAN puts the file at this address and starts it at the first byte. */
OUTPUT_FORMAT(binary)

SECTIONS
{
    . = 0x410000;  /* PROGRAM_START in calls.h */
    .text : { *(.start) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    .bss : { *(.bss .bss.* COMMON) }
    ASSERT(. <= 0x500000, "This program needs more memory than RYGAN gives it")
    /DISCARD/ : { *(.eh_frame* .note* .comment) }
}
