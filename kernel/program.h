// What programs.c and linux.c know about a program that runs.
#pragma once
#include "kernel.h"

#define PROGRAM_FILES 35             // so many numbers for its files
#define PROGRAM_TOP   0x7fff00000000  // the end of a standard program's memory, with the stack just before it
#define MAP_START     0x100000000     // where it gets more memory

struct open_file {
    int numbers;           // so many of the program's numbers stand for it. 0 if this one is free
    int never_waits;       // reading tells at once if there is nothing yet
    char name[NAME_ROOM];
    uint8_t *data;
    size_t size, room, at;
    int may_write, appends, changed;
};

// For console.c: what a standard program can choose about its window, the way Linux keeps it.
struct choices {
    uint32_t in, out, hardware, local;
    uint8_t kind, special[19];  // the keys with a special meaning. Two of them are numbers about waiting for keys
};
struct looks {
    int ink, paper;        // from Linux's list of colors
    int is_bold, is_dim, is_underlined, is_swapped;
};
#define CONSOLE_CODES 16
struct console {
    struct choices choices;
    char line[LINE_SIZE];  // the last one that was typed
    size_t line_length, line_at;
    char typed[NAME_ROOM], entered[NAME_ROOM];  // the end of what you type, and of the last that you ended with Enter. That may be
    size_t cut, entered_cut;                    // the name of a file, after you took out so many letters of another one
    int code[CONSOLE_CODES], codes, mark, state;  // the code that it's printing
    struct looks looks, kept_looks;
    uint32_t ink, paper;   // the usual color of text, and the one that's behind it now
    size_t top, end;       // only these rows scroll, from the first one up to the one before the second one,
                           // or all up to the last one if that's 0
    size_t kept_column, kept_row;
    int is_full;           // its row is full, and the next character starts a new one,
    int stays;             // unless this is 1
};

// A program without a window: it gets a text to read in place of keys, and RYGAN keeps what it prints.
struct hidden {
    char line[LINE_SIZE];  // its name, and the words behind it
    const char *input;     // belongs to whoever started it
    size_t input_size, input_at;
    uint64_t end;          // it has to be done by this tick, or 0 if it may take as long as it likes. Those with an end are for the website
    char *output;
    size_t size, room;
    int was_cut;           // it printed more than there's room for, so the start is missing
    volatile int is_new;   // some of that isn't in a file yet
    char lock;             // for the last five
    struct text text;      // it may ask how big its window is, so this is as big as others. Nothing ever writes there
    struct program *program;  // the one that it has become
};
enum { NO_KIND, SONGS, PICTURES, KINDS };

struct program {
    char name[NAME_ROOM], words[WORDS_ROOM];  // the words are what was typed after its name, see program_words()
    struct text *volatile text;              // where it writes, or NULL if nothing runs here
    volatile int stop, ended;                // stop is 1 once someone wants it to end
    int is_standard;                         // 1 if it wasn't made for RYGAN and talks to it like to Linux
    int is_browser;                          // 1 if it's RYGAN's own web browser. Only that one can use the internet
    int is_painter;                          // 1 if it's the browser, but only to read a picture for the background. It has no window
    int is_ai;                               // 1 if it's the app with the AI. That one can only reach computers at home
    char made[NAME_ROOM];                    // what the AI has made last
    int is_compiler;                         // 1 if it's RYGAN's compiler. Only that one may read all of your files
    int result;                              // what a standard program says at its end. 0 means that it did its work
    int is_app;                              // 1 if it asked for a window of its own size, so the mouse works in there
    int opens;                               // what kind of file it's for if the Files app has started it, or NO_KIND
    int is_game;                             // 1 if it wants to know which keys are down, and gets Esc and Ctrl+C like other keys
    char title[NAME_ROOM];                   // of its window
    int drew;                                // whether it has drawn on the screen or wanted every key, instead of just printing
    volatile int may_paste;                  // someone pressed Ctrl+V, so the browser gets to know what's on the clipboard
    volatile int may_use_files;              // so many files and windows it can ask for, because someone clicked or pressed a key that often
    volatile uint32_t added, taken;          // how many keys it got, and how many of them it has read

    uint8_t *file;                           // what's in its file, until it's in its own memory
    size_t size;
    uint64_t tables;                         // tell the processor where its memory is, or 0 for the kernel's own
    size_t pages;                            // how many it has, with those for the tables
    uint64_t stack_bottom, heap_start, heap_end, map_next;

    uint64_t kernel_stack, thread;           // two of the processor's registers while it's another job's turn,
    uint8_t numbers[512] __attribute__((aligned(16)));  // and those for calculating with fractions

    struct open_file files[PROGRAM_FILES + 1], *open[PROGRAM_FILES];  // it knows its files by numbers. The first file is its window
    struct console console;
    int is_hidden;                           // 1 if it has no window,
    struct hidden hidden;                    // and then this is what it has instead
};

int program_map(struct program *p, uint64_t address, size_t bytes);     // 0 if there isn't enough memory
void program_unmap(struct program *p, uint64_t address, size_t bytes);
int program_owns(struct program *p, uint64_t address, size_t bytes);    // whether all of this is its own memory
void program_check(struct program *p);                                  // doesn't return if it should stop
void program_title(struct program *p, const char *title, size_t length);
uint32_t program_read_key(struct program *p);                           // 0 if there is none
int program_has_key(struct program *p);
void program_add_key(struct program *p, uint32_t key);

// hidden.c
#define HIDDEN 12                            // how many programs without a window can run at the same time. The last one is for the website
int64_t hidden_read(struct program *p, uint8_t *to, size_t size);  // 0 at the end, like for a file
int64_t hidden_write(struct program *p, const char *from, size_t size);
const char *program_hide(struct hidden *h);  // starts the program in h->line. Returns why that doesn't work, or NULL. Once it has ended,
void program_done(struct program *p);        // this has to give back its place and what it printed
struct program *program_hidden(int number);  // from 0 up to HIDDEN. NULL if nothing runs there

void browser_start(void);
void browser_end(int number);
uint64_t browser_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c);

const char *linux_load(struct program *p, uint64_t *code, uint64_t *stack);  // returns what's wrong with the file, or NULL
void linux_end(struct program *p);

void console_start(struct program *p);
void console_end(struct program *p);
void console_print(struct program *p, char c);
int console_wants_all(const struct program *p);                        // whether it gets every key right away
void console_key(struct program *p, uint8_t key);
int console_has_keys(struct program *p);
int64_t console_read(struct program *p, uint8_t *to, size_t room, int waits);
int64_t console_asks(struct program *p, uint64_t what, uint64_t at);
