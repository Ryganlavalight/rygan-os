// What both bootloaders do in the end: they put RYGAN where it belongs in the memory and start it. RYGAN has some questions in
// its own memory, and this fills in the answers. They're in the format of Limine, another bootloader (limine.h).
// UEFI loads our program to any place in the memory. So everything in here is static, and nothing starts out with the address of
// something else, because those are the only things that RYGAN's own compiler then finds.
#include <elf.h>
#include "../kernel/cd.h"
#include "../kernel/limine.h"

#define PAGE   4096ul
#define MB     (1ul << 20)
#define WINDOW 0xffff800000000000  // from here on, RYGAN sees all of the memory, starting with address 0
#define RYGAN  0xffffffff80000000  // where RYGAN sees itself, see linker.ld

// Where RYGAN sees something of ours.
#define SEEN(thing) ((void *)((uint64_t)&(thing) + WINDOW))

// What a page table can say about a page.
enum { PRESENT = 1, WRITE = 2, LARGE = 0x80 };
#define NO_CODE (1ul << 63)

// These files become a part of the bootloader. The assembler looks for them in its folders.
#define FILE(name, path) \
    asm(".pushsection .files, \"aw\"\n .balign 8\n .globl file_" #name ", end_" #name "\n" \
        "file_" #name ": .incbin \"" path "\"\n end_" #name ":\n .popsection");
#define PROGRAM(name) FILE(name, #name)
#define FIND(label) ({ char *at; asm("lea " #label "(%%rip), %0" : "=r"(at)); at; })

PROGRAMS(PROGRAM)  // the Makefile has the list

// The answers for RYGAN. RYGAN's own compiler would put what has no value yet behind all of this, where nobody has loaded or
// cleared anything. So it gets a 0.
static struct limine_framebuffer screen = { .bpp = 32, .red_mask_shift = 16 };
static struct limine_framebuffer *screens[1] = { 0 };
static struct limine_framebuffer_response screen_answer = { .framebuffer_count = 1 };

static struct limine_memmap_entry *regions = 0;  // each bootloader has made room for these two
static struct limine_memmap_entry **region_list = 0;
static struct limine_memmap_response memory_answer = { 0 };

static struct limine_hhdm_response window_answer = { .offset = WINDOW };

#define EMPTY(name) { 0 },
static struct limine_file programs[] = { PROGRAMS(EMPTY) };
static struct limine_file *program_list[sizeof programs / sizeof *programs] = { 0 };
static struct limine_module_response programs_answer = { 0 };

static struct limine_file this_file = { 0 };  // its path is the name of this version on RYGAN's disk, if it comes from there
static struct limine_executable_file_response file_answer = { 0 };

static uint64_t place = 0;    // where RYGAN really is in the memory,
static uint64_t next = 0;     // and the first page behind it that isn't in use yet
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

static void show_window(uint64_t from, uint64_t to, uint64_t rules) {
    for (uint64_t at = from & -(2 * MB); at < to; at += 2 * MB)
        show(WINDOW + at, at | rules | WRITE | LARGE, 21);
}

static void add_region(uint64_t start, uint64_t end, uint64_t type) {
    struct limine_memmap_entry *region = &regions[memory_answer.entry_count];
    region->base = start;
    region->length = end - start;
    region->type = type;
    region_list[memory_answer.entry_count++] = SEEN(*region);
}

// RYGAN's file has several parts. Each one says where it goes, and whether RYGAN may change it or run code in it. RYGAN's own
// compiler adds notes behind them that nobody needs.
static const Elf64_Phdr *last_part(const char *rygan) {
    const Elf64_Ehdr *file = (const void *)rygan;
    const Elf64_Phdr *last = (const Elf64_Phdr *)(rygan + file->e_phoff) + file->e_phnum - 1;
    while (last->p_type != PT_LOAD)
        last--;
    return last;
}

static uint64_t size_in_memory(const char *rygan) {
    return (last_part(rygan)->p_vaddr - RYGAN + last_part(rygan)->p_memsz + PAGE - 1) & -PAGE;
}

// Puts RYGAN at its place. What comes after it is for the page tables.
static void load(const char *rygan) {
    const Elf64_Phdr *part = (const Elf64_Phdr *)(rygan + ((const Elf64_Ehdr *)rygan)->e_phoff);
    next = place + size_in_memory(rygan);
    tables = new_table();
    for (; part <= last_part(rygan); part++) {
        char *to = (char *)(place + part->p_vaddr - RYGAN);
        for (uint64_t i = 0; i < part->p_memsz; i++)
            to[i] = i < part->p_filesz ? rygan[part->p_offset + i] : 0;  // the file leaves out the zeros at the end of a part
        uint64_t rules = (part->p_flags & PF_W ? WRITE : 0) | (part->p_flags & PF_X ? 0 : NO_CODE);
        for (uint64_t at = part->p_vaddr & -PAGE; at < part->p_vaddr + part->p_memsz; at += PAGE)
            show(at, (place + at - RYGAN) | rules, 12);
    }
}

// Each question starts with a number that nothing else has. The answer goes to the same place in all of them.
static void answer(const char *rygan, const uint64_t question[4], void *reply) {
    for (uint64_t *at = (uint64_t *)place; at < (uint64_t *)(place + size_in_memory(rygan)); at++)
        if (at[0] == question[0] && at[1] == question[1] && at[2] == question[2] && at[3] == question[3])
            ((struct limine_hhdm_request *)at)->response = reply;
}
#define ANSWER(rygan, id, reply) do { \
    static const uint64_t question[] = id; \
    answer(rygan, question, SEEN(reply)); \
} while (0)

static void add_program(char *start, const char *end, const char *name) {
    struct limine_file *program = &programs[programs_answer.module_count];
    program->address = SEEN(*start);
    program->size = end - start;
    program->string = SEEN(*name);
    program_list[programs_answer.module_count++] = SEEN(*program);
}

static void answer_all(const char *rygan) {
    // First of all, RYGAN asks whether we know the same version of Limine's rules, and a 0 means yes.
    static const uint64_t version[] = LIMINE_BASE_REVISION(4);
    for (uint64_t *at = (uint64_t *)place; at < (uint64_t *)(place + size_in_memory(rygan)); at++)
        if (at[0] == version[0] && at[1] == version[1] && at[2] == version[2])
            at[2] = 0;

    screens[0] = SEEN(screen);
    screen_answer.framebuffers = SEEN(screens);
    memory_answer.entries = SEEN(*region_list);
    programs_answer.modules = SEEN(program_list);
    file_answer.executable_file = SEEN(this_file);
#define ADD(name) add_program(FIND(file_##name), FIND(end_##name), #name " (program)");  // the name that it gets on RYGAN's disk
    PROGRAMS(ADD)
    ANSWER(rygan, LIMINE_FRAMEBUFFER_REQUEST_ID, screen_answer);
    ANSWER(rygan, LIMINE_MEMMAP_REQUEST_ID, memory_answer);
    ANSWER(rygan, LIMINE_HHDM_REQUEST_ID, window_answer);
    ANSWER(rygan, LIMINE_MODULE_REQUEST_ID, programs_answer);
    ANSWER(rygan, LIMINE_EXECUTABLE_FILE_REQUEST_ID, file_answer);
}

// Changes to RYGAN's page tables and jumps to its first instruction. We aren't at an address that they have. So for a moment,
// they get the window a second time, where we are, and then we go on in the window and take that away again.
_Noreturn static void jump(const char *rygan) {
    for (int i = 0; i < 256; i++)
        tables[i] = tables[256 + i];
    asm volatile("mov %1, %%cr3\n"
                 "lea 1f(%%rip), %%rax\n"
                 "add %0, %%rax\n"
                 "jmp *%%rax\n"
                 "1: lea (%0, %1), %%rdi\n"
                 "xor %%eax, %%eax\n"
                 "mov $256, %%ecx\n"
                 "rep stosq\n"
                 "mov %1, %%cr3\n"
                 "jmp *%2"
                 : : "r"(WINDOW), "r"(tables), "r"(((const Elf64_Ehdr *)rygan)->e_entry) : "rax", "rcx", "rdi", "memory");
    __builtin_unreachable();
}
