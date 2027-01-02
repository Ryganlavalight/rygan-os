// The second part of our own bootloader. The first 512 bytes of the CD (cd.S) or of RYGAN's disk (disk.S) have loaded all of
// it, together with RYGAN's programs and as much of RYGAN as fits. Those 512 bytes may be from another version, so nothing in
// here uses them. Here comes the rest of RYGAN: the BIOS can only write to the first MB of memory, so each sector goes from there
// to a place far behind, and main.c puts the start of RYGAN in front of that.
#define WIDTH  1280    // the screen, in dots
#define HEIGHT 800
#define TABLES 0x1000  // six page tables go here
#define BUFFER 0x1000  // before that, the sectors that the BIOS reads go here
#define MOST   1089    // so many sectors are here already, up to 0x90000
#define HIGH   32      // in MB. Everything after that goes so far behind its place
#define TRACK  18      // see cd.S
#define STACK  0x1000  // from here down, for main.c. In a page with code in it, a PC without help for VMs would take seconds

    .section .start, "ax"
    .code16
    .globl next
next:
    jmp 1f
    .balign 8
    .long file_rygan - 0x7c00  // RYGAN starts so many bytes behind the start of this file. When it builds itself, it puts the
                               // new one there (compiler/build.c)
1:  mov %di, chosen        // for main.c
    mov %dl, drive         // the BIOS's number for the disk
    mov $0, %ax
    mov %ax, %es
    mov $_end - 0x7e00 + 511, %eax
    shr $9, %eax           // so many sectors
    test %di, %di
    jz 1f
    mov (%di), %eax
    add $MOST, %eax
    mov %eax, sector       // the last one that's here already
    mov 4(%di), %eax       // a RYGAN that has built itself has another size, and disk.S knows it
    dec %eax
1:  mov %ax, sectors
    mov $MOST, %bp

// Gets one more sector, if there is one.
more:
    cmp sectors, %bp
    jae complete
    cmpw $0, chosen
    jne 1f
    lea 1(%bp), %ax        // the CD is like a floppy disk, where each track has two sides, see cd.S
    mov $TRACK, %cl
    div %cl
    mov %ah, %cl
    inc %cl
    mov %al, %ch
    shr $1, %ch
    mov %al, %dh
    and $1, %dh
    mov drive, %dl
    mov $BUFFER, %bx
    mov $0x0201, %ax
    jmp 2f
1:  incl sector
    mov drive, %dl
    mov $question, %si
    mov $0x42, %ah
2:  int $0x13
    jc failed
    mov $move, %si         // the BIOS can also move memory beyond the first MB
    mov $512 / 2, %cx
    mov $0x87, %ah
    int $0x15
    jc failed
    addl $512, move_to
    inc %bp
    jmp more
failed:
    mov $unreadable, %si
    call print
    jmp stop

complete:
    mov $loaded, %si
    call print
    movzwl sectors, %eax
    shr %eax
    call print_number

    // The BIOS has a list of all the memory. Each call gets one piece of it: where it starts, its size and what it's for.
    // We keep the ones that are free to use, for main.c.
    mov $pieces, %di
    xor %ebp, %ebp         // how much they are together, in KB
    xor %ebx, %ebx         // 0 asks for the first piece. The BIOS changes this to what asks for the next one
1:  mov $0xe820, %eax
    mov $0x534d4150, %edx
    mov $20, %ecx
    int $0x15
    jc 3f
    cmpl $1, 16(%di)       // 1 means that it's free to use
    jne 2f
    mov 8(%di), %eax       // the size in bytes, a 64-bit number
    mov 12(%di), %edx
    shrd $10, %edx, %eax
    add %eax, %ebp
    add $20, %di
2:  test %ebx, %ebx        // 0 again after the last piece
    jz 3f
    cmp $pieces_end, %di
    jb 1b
3:  movl $0, 16(%di)       // the end of our list
    mov $memory, %si
    call print
    mov %ebp, %eax
    shr $10, %eax
    call print_number
    mov $enough, %si
    call print

    // disk.S has waited already. The BIOS's clock wakes the processor about 18 times a second, and a key wakes it too.
    cmpw $0, chosen
    jne picture
    mov $wait, %si
    call print
    sti
    mov $3 * 18, %cx
1:  hlt
    mov $1, %ah
    int $0x16              // has someone pressed a key?
    loopz 1b

    // The graphics card has a list of modes. We want the one with the right size and 32 bits for each dot.
picture:
    mov $0x4f00, %ax
    mov $modes, %di
    int $0x10
    cmp $0x004f, %ax
    jne no_picture
    mov modes + 14, %si
    movw modes + 16, %fs
1:  mov %fs:(%si), %cx
    add $2, %si
    cmp $0xffff, %cx       // the end of the list
    je no_picture
    mov $0x4f01, %ax
    mov $mode, %di
    int $0x10
    cmpw $WIDTH, mode + 18
    jne 1b
    cmpw $HEIGHT, mode + 20
    jne 1b
    cmpb $32, mode + 25
    jne 1b
    mov $0x4f02, %ax
    mov %cx, %bx
    or $0x4000, %bx        // with the whole picture in one piece of memory
    int $0x10

    // Up to 32-bit mode. The BIOS only works in 16-bit mode, so from here on we're on our own.
    // shortcut: expects a 64-bit processor, and a BIOS that has switched on address line 20 like Proxmox's does. For any
    // other PC, ask cpuid first and call int 0x15 with ax = 0x2401
    cli
    lgdt segments
    mov %cr0, %eax
    or $1, %al
    mov %eax, %cr0
    .byte 0x66, 0xea       // jump to climb in segment 16
    .long climb
    .word 16
    .code32
climb:
    mov $8, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $STACK, %esp

    // 64-bit mode only works with page tables, which say where in the memory every address is. Ours cover the first 4 GB in
    // pages of 2 MB, and every address is just where it says: one table of level 4, one of level 3 and four of level 2.
    mov $TABLES, %edi
    mov %edi, %cr3
    xor %eax, %eax
    mov $6 * 1024, %ecx
    rep stosl
    movl $TABLES + 0x1003, TABLES      // the 3 means that it's in use, and that we may write there
    movl $TABLES + 0x2003, TABLES + 0x1000
    movl $TABLES + 0x3003, TABLES + 0x1008
    movl $TABLES + 0x4003, TABLES + 0x1010
    movl $TABLES + 0x5003, TABLES + 0x1018
    mov $TABLES + 0x2000, %edi
    mov $0x83, %eax                    // the 0x80 makes it a page of 2 MB
1:  mov %eax, (%edi)
    add $0x200000, %eax
    add $8, %edi
    cmp $TABLES + 0x6000, %edi
    jb 1b

    // Up to 64-bit mode.
    mov %cr4, %eax
    or $0x20, %eax                     // the page tables have 64-bit entries
    mov %eax, %cr4
    mov $0xc0000080, %ecx
    rdmsr
    or $0x900, %eax                    // paging will switch on 64-bit mode, and pages can say that there is no code in them
    wrmsr
    mov %cr0, %eax
    or $0x80010000, %eax               // paging, and pages that say so can't be changed
    mov %eax, %cr0
    .byte 0xea                         // jump to the next 1 in segment 24
    .long 1f
    .word 24
    .code64
1:  call main64

    .code16
no_picture:
    mov $no_mode, %si
    call print
    jmp stop

// Shows the number in eax.
print_number:
    xor %edx, %edx
    mov $10, %ecx
    div %ecx
    push %dx  // the last digit has to wait until the ones before it are on the screen
    test %eax, %eax
    jz 1f
    call print_number
1:  pop %ax
    add $'0', %al
    jmp print_char

#include "print.S"

unreadable:
    .asciz "The disk or the CD can't be read.\r\n"
loaded:
    .asciz "The rest of the bootloader, RYGAN and its programs are in memory now: "
memory:
    .asciz " KB.\r\nThe BIOS says that this PC has "
enough:
    .asciz " MB of memory.\r\n"
wait:
    .asciz "RYGAN starts in 3 seconds, or when you press a key.\r\n"
no_mode:
    .asciz "The graphics card can't show 1280 x 800 dots.\r\n"

// The processor never uses the first segment, so that one has room for what lgdt needs to know: the size and place of this.
    .balign 8
segments:
    .word 4 * 8 - 1
    .long segments
    .word 0
    .quad 0x00cf92000000ffff  // number 8: 4 GB for data, from address 0 on
    .quad 0x00cf9a000000ffff  // number 16: the same for 32-bit code
    .quad 0x00209a0000000000  // number 24: 64-bit code, which has no such limits

// What the BIOS has to know for each sector: where it is on the disk, and where it goes.
    .data
drive:
    .word 0
sectors:
    .word 0
question:
    .word 16, 1, BUFFER, 0  // the size of this, one sector, and where to put it
sector:
    .quad 0
move:
    .quad 0, 0
    .word 0xffff, BUFFER, 0x9300, 0
    .word 0xffff
move_to:
    .long 0x93090000        // 0x90000, and the 93 means that this is memory to write to
    .byte 0, HIGH >> 4      // which starts so many times 16 MB later
    .quad 0, 0

// The BIOS's answers.
    .globl chosen, pieces, mode
chosen:
    .word 0  // where disk.S has the entry of this version in its list, or 0 if this comes from the CD
pieces:
    .skip 20 * 50  // of memory. Proxmox's BIOS has 2 or 3 that are free to use
pieces_end:
    .skip 20
modes:
    .skip 512
mode:
    .skip 256
