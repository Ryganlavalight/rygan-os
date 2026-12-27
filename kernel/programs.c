// Programs: they run outside the kernel, where they see nothing but their own memory and have to ask RYGAN for the rest.
#include "kernel.h"
#include "limine.h"

#define FOR_PROGRAMS 7  // the flags in the tables below for memory that a program may read and write

// The ISO comes with some programs. limine.conf has their names.
__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request programs_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
};

// A program's memory, and the four levels of tables that tell the processor where it is.
struct space {
    uint64_t tables[4][PAGE / 8];
    uint8_t memory[PROGRAM_MEMORY_SIZE];
};

static int drew;  // whether the program has drawn on the screen, instead of just printing

// Copies the programs from the ISO to the disk, except for those that are on it already.
void programs_start(void) {
    struct limine_module_response *answer = programs_request.response;
    for (uint64_t i = 0; answer && i < answer->module_count; i++) {
        struct limine_file *program = answer->modules[i];
        uint8_t *original = program->address;
        size_t room = (program->size + SECTOR - 1) / SECTOR * SECTOR, size;
        uint8_t *copy = memory_take(room);
        if (!copy)
            return;
        int same = !file_load(program->string, copy, room, &size) && size == program->size;
        for (size_t at = 0; same && at < size; at++)
            same = copy[at] == original[at];
        memory_give_back(copy);
        if (!same) {
            file_delete(program->string, 0);  // there may be one from an older RYGAN
            file_add(program->string, program->address, program->size);
        }
    }
}

static uint64_t table_entry(void *memory) {
    return ((uint8_t *)memory - memory_window) | FOR_PROGRAMS;
}

// shortcut: one program at a time, because all jobs share its tables and its way back, give each job its own when that's not enough
void program_run(const char *name) {
    // Names that you type can't have a space in them, so nothing you do with files can touch a program.
    static const char ending[] = PROGRAM_ENDING;
    char file[48];
    size_t length = 0;
    while (name[length] && length < sizeof file - sizeof ending)
        length++;
    memcpy(file, name, length);
    memcpy(file + length, ending, sizeof ending);

    struct space *space = memory_take(sizeof *space);
    if (!space) {
        print("There isn't enough memory for a program.\n");
        return;
    }
    drew = keyboard_escape = 0;
    const size_t stack = PROGRAM_START - PROGRAM_MEMORY;
    size_t size;
    const char *problem = file_load(file, space->memory + stack, sizeof space->memory - stack, &size);
    if (problem || !size) {
        print(problem ? problem : "There is no program with that name. Type files to see them all.\n");
        memory_give_back(space);
        return;
    }

    // The upper half of the first table is the kernel's own. It's off limits for programs, but interrupts need it.
    uint64_t kernel_tables;
    asm volatile("mov %%cr3, %0" : "=r"(kernel_tables));
    memcpy(space->tables[0] + PAGE / 16, memory_window + kernel_tables + PAGE / 2, PAGE / 2);
    space->tables[0][0] = table_entry(space->tables[1]);
    space->tables[1][0] = table_entry(space->tables[2]);
    space->tables[2][PROGRAM_MEMORY / PAGE / 512] = table_entry(space->tables[3]);
    for (size_t i = 0; i < PROGRAM_MEMORY_SIZE / PAGE; i++)
        space->tables[3][i] = table_entry(space->memory + i * PAGE);

    asm volatile("mov %0, %%cr3" : : "r"((uint8_t *)space - memory_window) : "memory");
    problem = program_enter(PROGRAM_START, PROGRAM_START - 8);
    asm volatile("mov %0, %%cr3\n sti" : : "r"(kernel_tables) : "memory");
    memory_give_back(space);

    while (keyboard_read(FOR_TERMINAL))  // these keys were meant for the program
        ;
    if (drew)
        text_clear(terminal);
    if (problem) {
        print(name);
        print(" crashed. ");
        print(problem);
        print("\n");
    }
}

// Does what a program asked for. What it asks for may be nonsense, but it mustn't get at anything that isn't its own.
uint64_t program_asks(uint64_t a, uint64_t b, uint64_t c, uint64_t what, uint64_t d) {
    uint64_t answer = 0;
    switch (what) {
    case ASK_END:
        program_end(NULL);
    case ASK_PRINT:
        if (a < PROGRAM_MEMORY || a > PROGRAM_MEMORY + PROGRAM_MEMORY_SIZE || b > PROGRAM_MEMORY + PROGRAM_MEMORY_SIZE - a)
            program_end(NOT_ITS_MEMORY);
        for (uint64_t i = 0; i < b && !keyboard_escape; i++)
            print_char(((const char *)a)[i]);
        break;
    case ASK_PUT:
        drew = 1;
        text_put(terminal, a, b, c, d);
        break;
    case ASK_CLEAR:
        text_clear(terminal);
        break;
    case ASK_COLUMNS:
        answer = terminal->columns;
        break;
    case ASK_ROWS:
        answer = terminal->rows;
        break;
    case ASK_KEY:
        answer = keyboard_read(FOR_TERMINAL);
        break;
    case ASK_SLEEP:
        for (uint64_t end = ticks + a; ticks < end && !keyboard_escape;)
            job_sleep(1);
        break;
    case ASK_TICKS:
        answer = ticks;
        break;
    default:
        program_end("It asked RYGAN for something that doesn't exist.");
    }
    if (keyboard_escape)
        program_end(NULL);
    return answer;
}
