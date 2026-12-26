// The side quest: our own bootloader. When a PC with a classic BIOS starts from a disk, the BIOS only loads its first
// 512 bytes, to address 0x7c00, and runs them in the 16-bit mode from 1981. Ours load the rest of the bootloader.
    .code16
    .globl _start
_start:
    xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $_start, %sp     // the stack grows down from here
    cld

    mov $hello, %si
    call print

    mov $0x0200 + 17, %ax  // read 17 sectors of 512 bytes, the rest of a floppy disk's first track
    mov $next, %bx         // to the place right behind these 512 bytes
    mov $2, %cx            // from sector 2 on. The BIOS counts them from 1
    mov $0, %dh            // on the first side of the disk. Its number is in dl, where the BIOS left it
    int $0x13
    jnc next
    mov $unreadable, %si
    call print

stop:
    hlt
    jmp stop

// Shows the text at si.
print:
    lodsb
    test %al, %al
    jz 1f
    mov $0x0e, %ah
    mov $7, %bx
    int $0x10
    jmp print
1:  ret

hello:
    .asciz "\r\nHello from the first 512 bytes of RYGAN's own bootloader.\r\n"
unreadable:
    .asciz "The next part can't be read from the disk.\r\n"

    .org 510
    .word 0xaa55  // the BIOS only starts disks that have this here

next:
    mov $loaded, %si
    call print
    jmp stop

loaded:
    .asciz "They loaded the next part from the disk, and this line comes from there.\r\n"

    .org 18 * 512  // the whole first track. This fails to build when the bootloader gets bigger than that
