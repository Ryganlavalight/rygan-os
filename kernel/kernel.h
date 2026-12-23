// What the parts of the kernel offer each other.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define TICKS_PER_SECOND 100
#define ESC '\033'
#define PAGE 4096                // the processor manages memory in pieces of this many bytes

// interrupts.c
extern volatile uint64_t ticks;  // timer ticks since the kernel started
void interrupts_start(void);
const char *uptime(void);        // like "0:01:23"

// keyboard.c
void keyboard_interrupt(void);   // takes in one press or release
char keyboard_read(void);        // the next typed character, or 0 if there is none

// memory.c
extern size_t memory_total, memory_left;  // in bytes
int memory_start(void);          // 0 if Limine didn't say where the memory is
int memory_test(void);           // 1 if it passes
void *memory_take(size_t bytes); // a block filled with zeros, or NULL if there isn't enough left
void memory_give_back(void *block);
void *memset(void *to, int value, size_t count);

// screen.c
int screen_start(void);          // 0 if there is no usable screen
void screen_fill(uint32_t color);
void screen_bar(const char *left, const char *right);
void print(const char *text);
void print_char(char c);
void print_number(uint64_t number);
void print_hex(uint64_t number);

static inline void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
