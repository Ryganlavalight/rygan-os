// The side quest: our own bootloader. When a PC with a classic BIOS starts from a disk, the BIOS only loads its first
// 512 bytes, to address 0x7c00, and runs them in the 16-bit mode from 1981. Ours load the rest of the bootloader.
#define WIDTH  1280  // the screen, in dots
#define HEIGHT 800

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

    // 16-bit code only reaches the first MB of memory, and the picture is far behind that. So we visit 32-bit mode for a
    // moment, just to get a segment without that limit. It stays that way in es when we're back. QEMU also draws the picture
    // without this, but a real processor doesn't.
    cli
    lgdt segments
    mov %cr0, %eax
    or $1, %al
    mov %eax, %cr0
    mov $8, %cx
    mov %cx, %es
    and $~1, %al
    mov %eax, %cr0
    xor %cx, %cx
    mov %cx, %es

    // The upper half of the screen stays black for our text. The lower half goes from black to green.
    movzwl mode + 16, %edx             // how many bytes a row of dots takes
    imul $HEIGHT / 2, %edx, %ebx
    add mode + 40, %ebx                // where the picture is in memory
    xor %esi, %esi
1:  imul $0xffff / (HEIGHT / 2 - 1), %esi, %eax
    and $0xff00, %eax
    mov %ebx, %edi
    mov $WIDTH, %ecx
    rep stosl %eax, %es:(%edi)
    add %edx, %ebx
    inc %esi
    cmp $HEIGHT / 2, %esi
    jb 1b
    sti

    mov $picture, %si
    call print
    jmp stop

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
    .asciz "This is a graphics screen. We can paint each of its 1280 x 800 dots in any color.\r\n"
no_mode:
    .asciz "The graphics card can't show 1280 x 800 dots.\r\n"

// The processor never uses the first segment, so that one has room for what lgdt needs to know: the size and place of this.
    .balign 8
segments:
    .word 2 * 8 - 1
    .long segments
    .word 0
    .quad 0x00cf92000000ffff  // number 8: 4 GB for data, from address 0 on

    .org 18 * 512  // the whole first track. This fails to build when the bootloader gets bigger than that

// Free memory behind the bootloader, for the BIOS's answers.
piece:
    .set modes, piece + 32
    .set mode, modes + 512
