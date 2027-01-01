// The first 512 bytes of the CD, which nobody needs there. But the same file can go to a USB stick, and then a PC starts with
// these. They have a list of the parts of a disk, and the only one in there is the floppy disk for UEFI (fat.S). Whoever makes the
// CD fills in where that is.
// shortcut: a PC with a BIOS only gets a text. Load boot.S from here when older PCs should start from the stick, too
    .text
    .code16
    .globl _start
_start:
    xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $_start, %sp       // the stack grows down from here
    cld
    mov $text, %si
    call print
    mov $0, %ah
    int $0x16              // waits for a key
    .byte 0xea             // and jumps to where a PC starts, 0xffff * 16
    .word 0, 0xffff

#include "print.S"

text:
    .ascii "\r\nRYGAN only starts from a USB stick if the PC uses UEFI. This PC has used the\r\n"
    .ascii "older way, its BIOS. Look for UEFI in its settings, or in the menu where you\r\n"
    .asciz "pick what it starts from.\r\nPress a key to restart."

    .org 510
    .word 0xaa55
