// The first 512 bytes of RYGAN's own disk. The BIOS loads them to address 0x7c00 and runs them, like those of the CD (cd.S).
// They show which versions of RYGAN the disk has, and load the one that you pick. RYGAN puts them there (kernel/files.c), and
// fills in the list of versions.
#define SIZE    4    // these are counted from the start of an entry in the list: how many sectors it has,
#define NAME    8    // its name,
#define MOST    1089 // as many sectors of it fit in the memory that the BIOS can write to, up to 0x90000. It's also in boot.S
#define ENTRY   24   // and where the next one starts. The first thing in an entry is where the version is on the disk

    .section .start, "ax"
    .code16
    .globl _start
_start:
    xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $_start, %sp       // the stack grows down from here
    cld

    mov $one, %si
    call print
    mov $versions + NAME, %si
    call print
    cmpl $0, versions + ENTRY
    je 1f
    mov $two, %si
    call print
    mov $versions + ENTRY + NAME, %si
    call print
1:  mov $three, %si
    call print

    // The BIOS's clock wakes the processor about 18 times a second, and a key wakes it too.
    sti
    mov $versions, %di     // what starts if nobody presses a key
    mov $3 * 18, %cx
1:  hlt
    mov $1, %ah
    int $0x16              // has someone pressed a key?
    loopz 1b
    jz load
    mov $0, %ah
    int $0x16              // which one?
    cmp $'3', %al
    jne 1f
    int $0x18              // the BIOS goes on with the next disk or CD in its list
1:  cmp $'2', %al
    jne load
    cmpl $0, versions + ENTRY
    je load
    mov $versions + ENTRY, %di  // boot.S wants to know this, too

    // Each version starts with 512 bytes like these. We load what comes after that, sector by sector, to the place right behind us.
load:
    mov (%di), %eax
    mov %eax, sector
    mov SIZE(%di), %cx
    dec %cx
    cmp $MOST, %cx
    jbe 1f
    mov $MOST, %cx         // boot.S gets the rest
1:  incl sector
    mov $question, %si
    mov $0x42, %ah         // read what the question asks for. The disk's number is in dl, where the BIOS left it
    int $0x13
    jc failed
    addw $512 / 16, segment
    loop 1b
    jmp next

failed:
    mov $unreadable, %si
    call print

#include "print.S"

question:
    .word 16               // its own size
    .word 1                // read one sector
    .word 0                // the BIOS writes it to segment * 16 + this
segment:
    .word 0x7e00 / 16
sector:
    .quad 0

one:
    .asciz "\r\n1  RYGAN "
two:
    .asciz "\r\n2  RYGAN "
three:
    .asciz "\r\n3  A CD or another disk\r\nPress a number, or wait 3 seconds for the first one.\r\n"
unreadable:
    .asciz "The disk can't be read.\r\n"

    .org 336
versions:
    .skip 2 * ENTRY        // the same as in kernel/files.c. After this, the disk has its label and where its files are

    .org 510
    .word 0xaa55  // the BIOS only starts disks that have this here
