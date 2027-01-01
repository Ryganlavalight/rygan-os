// The start of our bootloader for PCs with UEFI, which is what newer ones have in place of a BIOS. UEFI starts a program like
// this one in 64-bit mode right away, so there's a lot less to do. But it wants the format of programs for Windows. The next
// 4096 bytes are that format. Most numbers in there are always the same, and these say something about us:
#define IN_MEMORY 0x100000  // we get so many bytes of memory. What the file doesn't fill is 0

    .section .start, "ax"
    .globl _start
_start:
    .ascii "MZ"
    .org 60
    .long 64               // the next line is here
    .ascii "PE\0\0"
    .word 0x8664, 1        // for 64-bit processors, and with one part
    .long 0, 0, 0
    .word 160, 0x22e       // the size up to `part`. Without a 1 at the end, we may go anywhere in the memory
    .word 0x20b, 0
    .long 0, 0, 0
    .long 4096, 4096       // the first instruction is here
    .quad 0
    .long 4096, 512
    .word 0, 0, 0, 0, 2, 0
    .long 0
    .long IN_MEMORY, 4096
    .long 0
    .word 10, 0            // a program for UEFI
    .quad 0x10000, 0x1000, 0x10000, 0x1000
    .long 0, 6
    .quad 0, 0, 0, 0, 0
    .long 4084, 12         // the list of addresses that depend on where we are. There are none, but it has to be there
part:
    .ascii ".all\0\0\0\0"
    .long IN_MEMORY - 4096, 4096
    .long _end - 4096, 4096
    .long 0, 0
    .word 0, 0
    .long 0xe0000020       // code that we may run, read and change

    .org 4084
    .long 4096, 12
    .word 0, 0

// UEFI calls this. It expects the rules for functions on Windows, and C has those of Linux here: what a function gets comes in
// other registers, and two that Windows wants to have back may change.
    push %rbx
    push %rdi
    push %rsi
    mov %rcx, %rdi
    mov %rdx, %rsi
    call efi_start
    pop %rsi
    pop %rdi
    pop %rbx
    ret

// And the other way round: call_efi(function, a, b, c, d, e) calls a function of UEFI.
    .globl call_efi
call_efi:
    push %rbp
    mov %rsp, %rbp
    sub $48, %rsp
    and $-16, %rsp
    mov %rdi, %rax
    mov %r9, 32(%rsp)
    mov %r8, %r9
    mov %rcx, %r8
    mov %rsi, %rcx
    call *%rax
    leave
    ret
