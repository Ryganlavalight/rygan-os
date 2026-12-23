// What the parts of the kernel offer each other.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define TICKS_PER_SECOND 100
#define ESC '\033'

// interrupts.c
extern volatile uint64_t ticks;  // timer ticks since the kernel started
void interrupts_start(void);
const char *uptime(void);        // like "0:01:23"

// keyboard.c
void keyboard_interrupt(void);   // takes in one press or release
char keyboard_read(void);        // the next typed character, or 0 if there is none

// screen.c
int screen_start(void);          // 0 if there is no usable screen
void screen_fill(uint32_t color);
void screen_bar(const char *left, const char *right);
void print(const char *text);
void print_char(char c);
void print_hex(uint64_t number);

static inline void outb(uint16_t port, uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
