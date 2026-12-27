// What RYGAN and its programs agree on.
#pragma once

#define TICKS_PER_SECOND 100

enum {  // keys that aren't characters. No typed character has these numbers
    KEY_UP = 1, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_ALL = 14, KEY_COPY, KEY_CUT, KEY_PASTE, KEY_UNDO, KEY_HOME, KEY_END, KEY_DELETE, KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_CLICK, KEY_ESCAPE = 27, KEY_SHIFT = 0x80  // the last one is added to the keys that move the cursor while Shift is down
};

// A program sees 1 MB of memory: first its stack, then the program itself. Before and after that is nothing.
#define PROGRAM_MEMORY      0x400000
#define PROGRAM_MEMORY_SIZE 0x100000
#define PROGRAM_START       0x410000  // also in program.ld

// To ask RYGAN for something, a program sets off this interrupt with one of the numbers below in rax.
#define ASK 0x80
enum { ASK_END, ASK_PRINT, ASK_PUT, ASK_CLEAR, ASK_COLUMNS, ASK_ROWS, ASK_KEY, ASK_SLEEP, ASK_TICKS,
       ASK_NAME, ASK_DRAW, ASK_FETCH, ASK_FETCHED };  // only for the browser, see browser/browser.h
