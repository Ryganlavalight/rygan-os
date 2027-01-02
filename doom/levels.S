# The levels, as a part of the program.
.section .data
.globl levels, levels_end
.balign 16
levels:
    .incbin "freedoom1.wad"
levels_end:
.section .note.GNU-stack, "", @progbits
