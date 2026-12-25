// What a program can ask RYGAN for. It can't get at the screen, the keyboard or the disk itself.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "calls.h"

// Interrupts the program, so that RYGAN takes over and answers.
static inline uint64_t ask(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    register uint64_t fourth asm("r8") = d;
    asm volatile("int %1" : "+a"(what) : "i"(ASK), "D"(a), "S"(b), "d"(c), "r"(fourth) : "memory");
    return what;
}

static inline void print(const char *text) {
    size_t length = 0;
    while (text[length])
        length++;
    ask(ASK_PRINT, (uint64_t)text, length, 0, 0);
}

static inline void print_number(uint64_t number) {
    char text[21] = { 0 }, *start = text + 20;
    do
        *--start = '0' + number % 10;
    while (number /= 10);
    print(start);
}

// Draws one character anywhere on the screen. RYGAN clears the screen after a program that did this.
static inline void put(int column, int row, char c, uint32_t color) {
    ask(ASK_PUT, column, row, c, color);
}

static inline void clear(void) {
    ask(ASK_CLEAR, 0, 0, 0, 0);
}

static inline int columns(void) {
    return ask(ASK_COLUMNS, 0, 0, 0, 0);
}

static inline int rows(void) {
    return ask(ASK_ROWS, 0, 0, 0, 0);
}

static inline char key(void) {  // the next one, or 0 if there is none
    return ask(ASK_KEY, 0, 0, 0, 0);
}

static inline void sleep(uint64_t count) {  // in ticks
    ask(ASK_SLEEP, count, 0, 0, 0);
}

static inline uint64_t ticks(void) {  // since RYGAN started
    return ask(ASK_TICKS, 0, 0, 0, 0);
}

// Every program has this, and it's where RYGAN starts it.
void main(void);
__attribute__((section(".start"), used)) static void start(void) {
    main();
    ask(ASK_END, 0, 0, 0, 0);
}
