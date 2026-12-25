// What RYGAN and its programs agree on.
#pragma once

#define TICKS_PER_SECOND 100

enum { KEY_UP = 1, KEY_DOWN, KEY_LEFT, KEY_RIGHT };  // numbers that no typed character has

// A program sees 1 MB of memory: first its stack, then the program itself. Before and after that is nothing.
#define PROGRAM_MEMORY      0x400000
#define PROGRAM_MEMORY_SIZE 0x100000
#define PROGRAM_START       0x410000  // also in program.ld

// To ask RYGAN for something, a program sets off this interrupt with one of the numbers below in rax.
#define ASK 0x80
enum { ASK_END, ASK_PRINT, ASK_PUT, ASK_CLEAR, ASK_COLUMNS, ASK_ROWS, ASK_KEY, ASK_SLEEP, ASK_TICKS };
