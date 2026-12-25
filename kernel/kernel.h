// What the parts of the kernel offer each other.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../programs/calls.h"

#define PAGE 4096                // the processor manages memory in pieces of this many bytes
#define SECTOR 512               // and the disk works in these

// desktop.c
void desktop(void);              // until someone presses Esc

// disk.c
extern uint32_t disk_sectors;    // how many there are
int disk_start(void);            // 0 if there is no hard disk
int disk_read(uint32_t sector, void *to, uint32_t count);  // 0 if the disk failed, like the next one
int disk_write(uint32_t sector, const void *from, uint32_t count);  // it's safely on the disk afterwards

// files.c
void files_start(void);          // also prints what it found
void files_print(void);
const char *file_add(const char *name, const char *text, size_t length);  // these return what went wrong, or NULL
const char *file_print(const char *name);
const char *file_delete(const char *name);
const char *file_load(const char *name, void *to, size_t room);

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

// keyboard.c
void keyboard_interrupt(void);   // takes in one press or release
char keyboard_read(void);        // the next typed character or arrow key, or 0 if there is none
extern volatile int keyboard_escape;  // 1 after someone pressed Esc

// memory.c
extern uint8_t *memory_window;   // the kernel sees all of the VM's memory from this address on
int memory_start(void);          // 0 if Limine didn't say where the memory is
int memory_test(void);           // 1 if it passes
void memory_print(void);         // how much there is and how much is free
void *memory_take(size_t bytes); // a block filled with zeros, or NULL if there isn't enough left
void memory_give_back(void *block);
void *memset(void *to, int value, size_t count);
void *memcpy(void *to, const void *from, size_t count);

// mouse.c
int mouse_start(void);           // 0 if there is no mouse
void mouse_stop(void);
int mouse_read(uint32_t *x, uint32_t *y, int *button);  // 1 if there is news. The right and bottom edges are at 65536

// programs.c
void programs_start(void);       // makes sure that the programs from the ISO are on the disk
void program_run(const char *name);  // until it ends, crashes or someone presses Esc

// screen.c
#define SCALE  2                 // screen pixels per font dot: fits 80x25 characters on the VM's 1280x800 screen
#define CHAR_W (8 * SCALE)
#define CHAR_H (16 * SCALE)
#define BLACK  0x000000
#define GREY   0xaaaaaa
#define WHITE  0xffffff
int screen_start(void);          // 0 if there is no usable screen
void screen_text(void);          // an empty screen for text, with the status bar at the top
void screen_graphics(void);      // from now on, only screen_show() draws
void screen_size(uint32_t *width, uint32_t *height);  // in pixels
void screen_show(const uint32_t *picture, size_t left, size_t top, size_t wide, size_t high);  // this part of a picture as big as the screen
void draw_char(volatile uint32_t *at, size_t width, char c, uint32_t ink, uint32_t behind);  // in a picture of this width
void screen_fill(uint32_t color);
void screen_clear(void);         // everything except the status bar
void screen_bar(const char *text, size_t from_right);  // writes in the status bar, this far from the right edge
void screen_move(int distance);  // moves the cursor this many characters, back if it's negative
void screen_char(char c);        // the print functions also write to the log, this one doesn't
void screen_put(size_t column, size_t row, char c, uint32_t color);  // row 0 is the one below the status bar
size_t screen_columns(void);
size_t screen_rows(void);        // without the status bar
void print(const char *text);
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
