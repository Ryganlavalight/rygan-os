// The last part of the bootloader, in 64-bit mode: puts RYGAN where it belongs in the memory and starts it. RYGAN has some
// questions in its own memory, and we fill in the answers. They're in the format of Limine, another bootloader (limine.h).
#include <elf.h>
#include "../kernel/limine.h"

#define PAGE   4096ul
#define MB     (1ul << 20)
#define WINDOW 0xffff800000000000  // from here on, RYGAN sees all of the memory, starting with address 0
#define RYGAN  0xffffffff80000000  // where RYGAN sees itself, see linker.ld
#define PLACE  MB                  // and where it really is. What comes before is ours

// Where RYGAN sees something of ours.
#define SEEN(thing) ((void *)((char *)&(thing) + WINDOW))

// What a page table can say about a page.
enum { PRESENT = 1, WRITE = 2, LARGE = 0x80 };
#define NO_CODE (1ul << 63)

// These files are right behind the bootloader, so they're in memory already. The assembler looks for them in its folders.
#define FILE(name, path) \
    extern char file_##name[], size_##name[]; \
    asm(".pushsection .files, \"aw\"\n .balign 8\n" \
        ".globl file_" #name "\nfile_" #name ": .incbin \"" path "\"\n .set size_" #name ", . - file_" #name "\n .popsection");
#define PROGRAM(name) FILE(name, #name)
PROGRAMS(PROGRAM)  // the Makefile has the list
FILE(rygan, "rygan")  // the last one, because the ones that RYGAN builds are bigger

// Where disk.S has the entry of this version in its list, or 0 if RYGAN comes from the CD. The name is at its byte 8.
extern uint16_t chosen;

// What boot.S got from the BIOS: the pieces of memory that are free to use, and the screen.
extern struct __attribute__((packed)) piece {
    uint64_t start, size;
    uint32_t type;  // 0 after the last one
} pieces[];
extern struct __attribute__((packed)) {
    uint8_t before[16];
    uint16_t pitch, width, height;  // the pitch is how many bytes a row of dots takes
    uint8_t between[18];
    uint32_t picture;               // where the picture is in memory
} mode;

// The answers for RYGAN. RYGAN's own compiler would put what has no value yet behind all of this, where nobody has loaded or
// cleared anything. So it gets a 0.
static struct limine_framebuffer screen = { .bpp = 32 };
static struct limine_framebuffer *screens[] = { SEEN(screen) };
static struct limine_framebuffer_response screen_answer = { .framebuffer_count = 1, .framebuffers = SEEN(screens) };

static struct limine_memmap_entry regions[51] = { 0 };  // boot.S keeps up to 50 pieces of memory, and we split one
static struct limine_memmap_entry *region_list[51] = { 0 };
static struct limine_memmap_response memory_answer = { .entries = SEEN(region_list) };

static struct limine_hhdm_response window_answer = { .offset = WINDOW };

// The names are the ones that the programs get on RYGAN's disk.
#define ANSWER(name) SEEN(((struct limine_file){ \
    .address = SEEN(file_##name), .size = (uint64_t)size_##name, .string = SEEN(#name " (program)") })),
static struct limine_file *programs[] = { PROGRAMS(ANSWER) };
static struct limine_module_response programs_answer = {
    .module_count = sizeof programs / sizeof *programs,
    .modules = SEEN(programs),
};

static struct limine_file this_file = { 0 };
static struct limine_executable_file_response file_answer = { .executable_file = SEEN(this_file) };

static const struct {
    uint64_t question[4];
    void *answer;
} answers[] = {
    { LIMINE_FRAMEBUFFER_REQUEST_ID, SEEN(screen_answer) },
    { LIMINE_MEMMAP_REQUEST_ID, SEEN(memory_answer) },
    { LIMINE_HHDM_REQUEST_ID, SEEN(window_answer) },
    { LIMINE_MODULE_REQUEST_ID, SEEN(programs_answer) },
    { LIMINE_EXECUTABLE_FILE_REQUEST_ID, SEEN(file_answer) },
};

static uint64_t next = 0;     // the first page behind RYGAN that we haven't used yet
static uint64_t *tables = 0;  // RYGAN's page tables

static uint64_t *new_table(void) {
    uint64_t *table = (uint64_t *)next;
    for (int i = 0; i < 512; i++)
        table[i] = 0;
    next += PAGE;
    return table;
}

// Makes RYGAN see a page of memory at this address. Pages have 4 KB with a shift of 12, and 2 MB with a shift of 21.
static void show(uint64_t address, uint64_t page, int page_shift) {
    uint64_t *table = tables;
    for (int shift = 39; shift > page_shift; shift -= 9) {
        uint64_t *entry = &table[address >> shift & 511];
        if (!*entry)
            *entry = (uint64_t)new_table() | WRITE | PRESENT;
        table = (uint64_t *)(*entry & -PAGE);
    }
    table[address >> page_shift & 511] = page | PRESENT;
}

static void add_region(uint64_t start, uint64_t end, uint64_t type) {
    struct limine_memmap_entry *region = &regions[memory_answer.entry_count];
    region->base = start;
    region->length = end - start;
    region->type = type;
    region_list[memory_answer.entry_count++] = SEEN(*region);
}

_Noreturn void main64(void) {
    // RYGAN's file has several parts. Each one says where it goes, and whether RYGAN may change it or run code in it. The
    // file leaves out the zeros at the end of a part. RYGAN's own compiler adds notes behind them that nobody needs.
    const Elf64_Ehdr *file = (void *)file_rygan;
    const Elf64_Phdr *parts = (void *)(file_rygan + file->e_phoff), *last = parts + file->e_phnum - 1;
    while (last->p_type != PT_LOAD)
        last--;
    next = (PLACE + last->p_vaddr - RYGAN + last->p_memsz + PAGE - 1) & -PAGE;
    tables = new_table();
    for (const Elf64_Phdr *part = parts; part <= last; part++) {
        char *place = (char *)(PLACE + part->p_vaddr - RYGAN);
        for (uint64_t i = 0; i < part->p_memsz; i++)
            place[i] = i < part->p_filesz ? file_rygan[part->p_offset + i] : 0;
        uint64_t rules = (part->p_flags & PF_W ? WRITE : 0) | (part->p_flags & PF_X ? 0 : NO_CODE);
        for (uint64_t at = part->p_vaddr & -PAGE; at < part->p_vaddr + part->p_memsz; at += PAGE)
            show(at, (PLACE + at - RYGAN) | rules, 12);
    }

    // The window has the screen in it, too. That's somewhere in the first 4 GB.
    uint64_t window_size = 4096 * MB;
    for (struct piece *piece = pieces; piece->type; piece++)
        if (piece->start + piece->size > window_size)
            window_size = piece->start + piece->size;
    for (uint64_t at = 0; at < window_size; at += 2 * MB)
        show(WINDOW + at, at | WRITE | LARGE, 21);

    // RYGAN only wants to hear about whole pages.
    // shortcut: trusts the BIOS to list the memory in order, sort it here if RYGAN ever meets a PC that doesn't
    for (struct piece *piece = pieces; piece->type; piece++) {
        uint64_t start = (piece->start + PAGE - 1) & -PAGE, end = (piece->start + piece->size) & -PAGE;
        if (start == PLACE) {
            add_region(start, next, LIMINE_MEMMAP_EXECUTABLE_AND_MODULES);
            start = next;
        }
        add_region(start, end, start < PLACE ? LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE : LIMINE_MEMMAP_USABLE);
    }

    if (chosen)
        this_file.path = (char *)(WINDOW + chosen + 8);
    screen.address = (void *)(WINDOW + mode.picture);
    screen.width = mode.width;
    screen.height = mode.height;
    screen.pitch = mode.pitch;

    // Each question starts with a number that nothing else has. First of all, RYGAN asks whether we know the same version of
    // Limine's rules, and a 0 means yes.
    static const uint64_t version[] = LIMINE_BASE_REVISION(4);
    for (uint64_t *at = (uint64_t *)PLACE; at < (uint64_t *)next; at++) {
        if (at[0] == version[0] && at[1] == version[1] && at[2] == version[2])
            at[2] = 0;
        for (unsigned i = 0; i < sizeof answers / sizeof *answers; i++) {
            const uint64_t *question = answers[i].question;
            if (at[0] == question[0] && at[1] == question[1] && at[2] == question[2] && at[3] == question[3])
                ((struct limine_hhdm_request *)at)->response = answers[i].answer;  // it's at the same place in all of them
        }
    }

    // RYGAN's page tables don't have the addresses that this runs at. But they have the window, and so do ours. So go on
    // there, change to RYGAN's tables and jump to its first instruction.
    asm volatile("lea 1f(%%rip), %%rax\n"
                 "add %0, %%rax\n"
                 "jmp *%%rax\n"
                 "1: mov %1, %%cr3\n"
                 "jmp *%2"
                 : : "r"(WINDOW), "r"(tables), "r"(file->e_entry) : "rax", "memory");
    __builtin_unreachable();
}
