// The side quest: our own bootloader. When a PC with a classic BIOS starts from a disk, the BIOS only loads its first
// 512 bytes, to address 0x7c00, and runs them in the 16-bit mode from 1981. Ours load the rest of the bootloader.
#define WIDTH  1280    // the screen, in dots
#define HEIGHT 800
#define TABLES 0x1000  // six page tables go here, below the stack

    .section .start, "ax"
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
    call print_char
    jmp print
1:  ret

// Shows the character in al.
print_char:
    mov $0x0e, %ah
    mov $7, %bx  // in light grey
    int $0x10
    ret

hello:
    .asciz "\r\nHello from the first 512 bytes of RYGAN's own bootloader.\r\n"
unreadable:
    .asciz "The next part can't be read from the disk.\r\n"

    .org 510
    .word 0xaa55  // the BIOS only starts disks that have this here

next:
    mov $loaded, %si
    call print

    // The BIOS has a list of all the memory. Each call gets one piece of it: where it starts, its size and what it's for.
    xor %ebp, %ebp         // how much of it is free to use, in KB
    xor %ebx, %ebx         // 0 asks for the first piece. The BIOS changes this to what asks for the next one
1:  mov $0xe820, %eax
    mov $0x534d4150, %edx
    mov $20, %ecx
    mov $piece, %di
    int $0x15
    jc 3f
    cmpl $1, piece + 16    // 1 means that it's free to use
    jne 2f
    mov piece + 8, %eax    // the size in bytes, a 64-bit number
    mov piece + 12, %edx
    shrd $10, %edx, %eax
    add %eax, %ebp
2:  test %ebx, %ebx        // 0 again after the last piece
    jnz 1b
3:  mov $memory, %si
    call print
    mov %ebp, %eax
    shr $10, %eax
    call print_number
    mov $press, %si
    call print
    mov $0, %ah
    int $0x16              // waits for a key

    // The graphics card has a list of modes. We want the one with the right size and 32 bits for each dot.
    mov $0x4f00, %ax
    mov $modes, %di
    int $0x10
    cmp $0x004f, %ax
    jne no_picture
    lfs modes + 14, %si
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

    mov $picture, %si
    call print
    mov $0, %ah
    int $0x16

    // Up to 32-bit mode. The BIOS only works in 16-bit mode, so from here on we're on our own.
    // shortcut: expects a 64-bit processor, and a BIOS that has switched on address line 20 like Proxmox's does. For any
    // other PC, ask cpuid first and call int 0x15 with ax = 0x2401
    cli
    lgdt segments
    mov %cr0, %eax
    or $1, %al
    mov %eax, %cr0
    ljmp $16, $climb
    .code32
climb:
    mov $8, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $_start, %esp

    // The upper half of the screen turns black, so there is room for more text. The lower half goes from black to green.
    movzwl mode + 16, %edx             // how many bytes a row of dots takes
    mov mode + 40, %edi                // where the picture is in memory
    imul $HEIGHT / 2 / 4, %edx, %ecx
    xor %eax, %eax
    rep stosl
    mov %edi, %ebx
    xor %esi, %esi
1:  imul $0xffff / (HEIGHT / 2 - 1), %esi, %eax
    and $0xff00, %eax
    mov %ebx, %edi
    mov $WIDTH, %ecx
    rep stosl
    add %edx, %ebx
    inc %esi
    cmp $HEIGHT / 2, %esi
    jb 1b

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
    or $0x100, %eax                    // paging will switch on 64-bit mode
    wrmsr
    mov %cr0, %eax
    or $0x80000000, %eax               // paging
    mov %eax, %cr0
    ljmp $24, $1f
    .code64
1:  call main64
1:  hlt
    jmp 1b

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

loaded:
    .asciz "They loaded the next part from the disk, and this line comes from there.\r\n"
memory:
    .asciz "The BIOS says that this PC has "
press:
    .asciz " MB of memory.\r\nPress a key to switch on the graphics.\r\n"
picture:
    .ascii "This is a graphics screen. We can paint each of its 1280 x 800 dots in any color.\r\n"
    .asciz "The processor is still in its 16-bit mode from 1981. Press a key to take it to 64-bit mode.\r\n"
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

// The BIOS's answers.
    .bss
piece:
    .skip 20  // of memory
modes:
    .skip 512
    .globl mode
mode:
    .skip 256
