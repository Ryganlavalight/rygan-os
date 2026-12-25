// What the parts of the kernel offer each other.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../programs/calls.h"

#define PAGE 4096                // the processor manages memory in pieces of this many bytes
#define SECTOR 512               // and the disk works in these

struct text;                     // see screen.c below

// clock.c
const char *clock_time(char text[9]);  // writes something like "2:35 PM" and returns where it starts

// desktop.c
const char *desktop_start(void); // from now on print() writes in a window. Returns why there is no desktop, or NULL

// disk.c
extern uint32_t disk_sectors;    // how many there are
int disk_start(void);            // 0 if there is no hard disk
int disk_read(uint32_t sector, void *to, uint32_t count);  // 0 if the disk failed, like the next one
int disk_write(uint32_t sector, const void *from, uint32_t count);  // it's safely on the disk afterwards

// files.c
void files_start(void);          // also prints what it found
void files_print(void);
const char *file_add(const char *name, const char *text, size_t length);  // these return what went wrong, or NULL
const char *file_save(const char *name, const char *text, size_t length);  // in place of what was in the file
const char *file_print(const char *name);
const char *file_delete(const char *name);
const char *file_load(const char *name, void *to, size_t room, size_t *size);  // a file that isn't there counts as empty
extern volatile uint64_t file_changes;  // how many there have been
uint64_t files_size(uint64_t *count);  // how many bytes all the files have together

// interrupts.c
extern volatile uint64_t ticks;  // timer ticks since the kernel started
void interrupts_start(void);
const char *uptime(char text[32]);  // writes something like "0:01:23" and returns where it starts
#define NOT_ITS_MEMORY "It used memory that doesn't belong to it."
const char *program_enter(uint64_t code, uint64_t stack);  // runs a program, and returns why it crashed or NULL
_Noreturn void program_end(const char *problem);           // makes program_enter() return this

// jobs.c
void job_start(void (*work)(void));  // work() runs next to the other jobs from now on, and must never end
void job_sleep(uint64_t count);  // lets the other jobs run for this many ticks
void job_tick(void);             // for the timer: gives the next job its turn
extern uint64_t idle_cycles;     // how long the processor had nothing to do
char *job_hold(char *lock);      // waits until no other job has it
void job_let_go(char **lock);
#define HOLD(lock) char *held __attribute__((cleanup(job_let_go))) = job_hold(&lock)  // up to the end of this { }

// keyboard.c
enum { FOR_TERMINAL, FOR_DESKTOP };  // who a key is for
extern volatile int keyboard_for;     // who gets those that are typed from now on
void keyboard_interrupt(void);   // takes in one press or release
char keyboard_read(int whose);   // the next character or arrow key, or 0 if there is none
extern volatile int keyboard_escape;  // 1 after someone pressed Esc in the terminal

// memory.c
extern uint8_t *memory_window;   // the kernel sees all of the VM's memory from this address on
extern size_t memory_total, memory_left;  // in bytes
int memory_start(void);          // 0 if Limine didn't say where the memory is
int memory_test(void);           // 1 if it passes
void memory_print(void);         // how much there is and how much is free
void *memory_take(size_t bytes); // a block filled with zeros, or NULL if there isn't enough left
void memory_give_back(void *block);
void *memset(void *to, int value, size_t count);
void *memcpy(void *to, const void *from, size_t count);

// monitor.c
void monitor_show(struct text *page);  // writes everything anew. Has to be called once a second

// mouse.c
int mouse_start(void);           // 0 if there is no mouse
int mouse_read(uint32_t *x, uint32_t *y, int *button);  // 1 if there is news. The right and bottom edges are at 65536

// notes.c
extern struct text *notes_page;  // where the notes are shown
void notes_start(void);          // reads them from the disk
void notes_key(char key);
void notes_click(size_t column, size_t row);
void notes_show(void);           // if something changed
void notes_save(void);           // right now, if they aren't saved yet

// programs.c
void programs_start(void);       // makes sure that the programs from the ISO are on the disk
void program_run(const char *name);  // until it ends, crashes or someone presses Esc

// screen.c
#define CHAR_W 8                 // the size of the font's characters
#define CHAR_H 16
#define BLACK  0x000000
#define DARK   0x444444
#define GREY   0xaaaaaa
#define WHITE  0xffffff
#define GREEN  0x2e8b2e
struct text {                    // something to write on: the whole screen, or a part of a window
    volatile uint32_t *at;       // its top left corner
    size_t width;                // of the picture that it's in, in pixels
    size_t columns, rows;        // how many characters fit
    size_t column, row;          // where the next one goes
    uint32_t ink, paper;         // the colours of the characters and of what's behind them
    size_t scale;                // how many times bigger than in the font the characters are
    int cursor;                  // 1 if it has a cursor
    volatile int changed;        // 1 if there is something new, for the desktop
};
extern struct text *terminal;    // where print() writes. That's the whole screen until the desktop starts
int screen_start(void);          // 0 if there is no usable screen
void screen_fill(uint32_t color);  // the whole screen, and from now on print() writes there
void screen_size(uint32_t *width, uint32_t *height);  // in pixels
void screen_show(const uint32_t *picture, size_t left, size_t top, size_t wide, size_t high);  // this part of a picture as big as the screen
void draw_char(volatile uint32_t *at, size_t width, size_t scale, char c, uint32_t ink, uint32_t paper);  // in a picture of this width
void text_clear(struct text *text);
void text_char(struct text *text, char c);
void text_print(struct text *text, const char *string);
void text_put(struct text *text, size_t column, size_t row, char c, uint32_t ink);
void text_move(struct text *text, int distance);  // moves the cursor this many characters, back if it's negative
void print(const char *string);  // these also write to the log
void print_char(char c);
void print_number(uint64_t number);
void print_hex(uint64_t number);
char *digits(char *end, uint64_t number, int base);  // writes a number just before `end` and returns where it starts

// shell.c
_Noreturn void shell(void);

// No other job gets a turn between these two.
static inline uint64_t interrupts_off(void) {
    uint64_t flags;
    asm volatile("pushf\n pop %0\n cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void interrupts_restore(uint64_t flags) {
    asm volatile("push %0\n popf" : : "r"(flags) : "memory", "cc");
}

static inline uint64_t cycles(void) {  // the processor counts them all the time
    uint32_t low, high;
    asm volatile("rdtsc" : "=a"(low), "=d"(high));
    return (uint64_t)high << 32 | low;
}

static inline void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline void outw(uint16_t port, uint16_t value) {
    asm volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
