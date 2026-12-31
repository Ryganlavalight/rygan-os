// What programs.c and linux.c know about a program that runs.
#pragma once
#include "kernel.h"

#define PROGRAM_FILES 32
#define PROGRAM_KEYS  1024          // so many can wait for it, because pasted text comes as keys, too
#define PROGRAM_TOP   0x7fff00000000  // the end of a standard program's memory, with the stack just before it
#define MAP_START     0x100000000     // where it gets more memory

struct open_file {
    char name[NAME_ROOM];  // empty if this one is free
    uint8_t *data;
    size_t size, room, at;
    int may_write, appends, changed;
};

struct program {
    char name[NAME_ROOM], words[WORDS_ROOM];  // the words are what was typed after its name, see program_words()
    struct text *volatile text;              // where it writes, or NULL if nothing runs here
    volatile int stop, ended;                // stop is 1 once someone wants it to end
    int is_standard;                         // 1 if it wasn't made for RYGAN and talks to it like to Linux
    int is_browser;                          // 1 if it's RYGAN's own web browser. Only that one can use the internet
    int is_compiler;                         // 1 if it's RYGAN's compiler. Only that one may read all of your files
    int result;                              // what a standard program says at its end. 0 means that it did its work
    int is_app;                              // 1 if it asked for a window of its own size, so the mouse works in there
    char title[NAME_ROOM];                   // of its window
    int drew;                                // whether it has drawn on the screen, instead of just printing
    volatile int may_paste;                  // someone pressed Ctrl+V, so the browser gets to know what's on the clipboard
    volatile int may_use_files;              // so many files and windows it can ask for, because someone clicked or pressed a key that often
    volatile uint32_t keys[PROGRAM_KEYS];
    volatile uint16_t added, taken;

    uint8_t *file;                           // what's in its file, until it's in its own memory
    size_t size;
    uint64_t tables;                         // tell the processor where its memory is, or 0 for the kernel's own
    size_t pages;                            // how many it has, with those for the tables
    uint64_t stack_bottom, heap_start, heap_end, map_next;

    uint64_t kernel_stack, thread;           // two of the processor's registers while it's another job's turn,
    uint8_t numbers[512] __attribute__((aligned(16)));  // and those for calculating with fractions

    struct open_file files[PROGRAM_FILES];
    char line[LINE_SIZE];                    // the last one that was typed
    size_t line_length, line_at;
    int code[2], codes, code_state;          // of a control code that it's printing
};

int program_map(struct program *p, uint64_t address, size_t bytes);     // 0 if there isn't enough memory
void program_unmap(struct program *p, uint64_t address, size_t bytes);
int program_owns(struct program *p, uint64_t address, size_t bytes);    // whether all of this is its own memory
void program_check(struct program *p);                                  // doesn't return if it should stop
void program_title(struct program *p, const char *title, size_t length);
uint32_t program_read_key(struct program *p);                           // 0 if there is none

void browser_start(void);
void browser_end(int number);
uint64_t browser_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c);

const char *linux_load(struct program *p, uint64_t *code, uint64_t *stack);  // returns what's wrong with the file, or NULL
void linux_close_files(struct program *p);
