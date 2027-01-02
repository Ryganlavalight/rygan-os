// The first 512 bytes of RYGAN's CD. When a PC with a classic BIOS starts from a disk, the BIOS loads only that much of it, to
// address 0x7c00, and runs it in the 16-bit mode from 1981. These load the rest of our bootloader, together with RYGAN.
#define TRACK 18  // how many sectors of 512 bytes a track of a floppy disk has on each side
#define MOST  1089  // as many sectors fit in the memory that the BIOS can write to, up to 0x90000. It's also in boot.S

    .section .start, "ax"
    .code16
    .globl _start
_start:
    xor %di, %di           // boot.S wants to know what it comes from, and 0 means the CD
    mov %di, %ds
    mov %di, %es
    mov %di, %ss
    mov $_start, %sp       // the stack grows down from here
    cld

    mov $hello, %si
    call print

    // The CD has all of this as a floppy disk. We load it sector by sector, to the place right behind these 512 bytes.
    mov $next, %ax
    shr $4, %ax
    mov %ax, %es           // the BIOS writes to es * 16 + bx, so that it gets beyond the first 64 KB
    mov $0, %bx
    mov $_end - 0x7e00 + 511, %ebp
    shr $9, %ebp           // so many sectors
    cmp $MOST, %bp
    jbe 1f
    mov $MOST, %bp         // boot.S gets the rest
1:
    mov $2, %cx            // on the first track, from sector 2 on. The BIOS counts them from 1
    mov $0, %dh            // on the first side of the disk. Its number is in dl, where the BIOS left it
1:  mov $0x0201, %ax       // read one sector
    int $0x13
    jc failed
    mov %es, %ax
    add $512 / 16, %ax
    mov %ax, %es
    inc %cl
    cmp $TRACK, %cl
    jbe 2f
    mov $1, %cl
    xor $1, %dh            // go on with the other side of this track
    jnz 2f
    inc %ch                // or with the next track, if that was the other side
2:  dec %bp
    jnz 1b
    jmp next

failed:
    mov $unreadable, %si
    call print

#include "print.S"

hello:
    .asciz "\r\nHello from the first 512 bytes of RYGAN's own bootloader.\r\n"
unreadable:
    .asciz "The CD can't be read.\r\n"

    .org 510
    .word 0xaa55  // the BIOS only starts disks that have this here
