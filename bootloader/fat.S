// A floppy disk of 1.44 MB with one file on it, EFI/BOOT/BOOTX64.EFI. That's where every PC with UEFI looks for a program to start,
// and it has to be on a disk in this old format, FAT. RYGAN's CD has this one in it. Everything is counted in sectors of 512
// bytes here, and the file always has as many of them, so that all the numbers can stay as they are.
#define FILE_SECTORS 256
#define FOLDER (2 + FILE_SECTORS)  // the file is at the start, and the two folders come after it. The first place has number 2

    .text
    .globl _start
_start:
    .byte 0xeb, 0xfe, 0x90
    .ascii "RYGAN   "
    .word 512
    .byte 1
    .word 1
    .byte 2                // how many copies of the list that comes next there are
    .word 224, 2880
    .byte 0xf0
    .word 9, 18, 2
    .long 0, 0
    .byte 0, 0, 0x29
    .long 0x5247414e
    .ascii "RYGAN      FAT12   "
    .org 510
    .word 0xaa55

// For each sector, the number of the next one in the same file, or 0xfff after the last. Two numbers take 3 bytes.
#define LIST \
    .set at, 2; \
    .byte 0xf0, 0xff, 0xff; \
    .rept FILE_SECTORS / 2 - 1; \
    .byte (at + 1) & 255, (at + 1) >> 8 | ((at + 2) & 15) << 4, (at + 2) >> 4; \
    .set at, at + 2; \
    .endr; \
    .byte (at + 1) & 255, (at + 1) >> 8 | 0xf0, 0xff; \
    .byte 0xff, 0xff, 0xff
    LIST
    .org 10 * 512
    LIST
    .org 19 * 512

#define ENTRY(name, kind, at, size) .ascii name; .byte kind; .skip 14; .word at; .long size
    ENTRY("EFI        ", 16, FOLDER, 0)
    .org 33 * 512

    .incbin "boot.efi"
    .org (33 + FILE_SECTORS) * 512
    ENTRY(".          ", 16, FOLDER, 0)
    ENTRY("..         ", 16, 0, 0)
    ENTRY("BOOT       ", 16, FOLDER + 1, 0)
    .org (34 + FILE_SECTORS) * 512
    ENTRY(".          ", 16, FOLDER + 1, 0)
    ENTRY("..         ", 16, FOLDER, 0)
    ENTRY("BOOTX64 EFI", 32, 2, FILE_SECTORS * 512)
    .org 2880 * 512
