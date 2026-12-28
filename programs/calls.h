// What RYGAN and its programs agree on.
#pragma once
#include <stdint.h>

#define TICKS_PER_SECOND 100
#define ADDRESS_ROOM 4096  // for a web address, with a 0 at the end. Some that websites send you on to are very long

enum {  // keys that aren't characters. No typed character has these numbers
    KEY_UP = 1, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_MOVE, KEY_WHEEL_UP, KEY_WHEEL_DOWN,
    KEY_ALL = 14, KEY_COPY, KEY_CUT, KEY_PASTE, KEY_UNDO, KEY_HOME, KEY_END, KEY_DELETE, KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_CLICK, KEY_DRAG, KEY_LINE, KEY_ESCAPE = 27, KEY_F5,  // KEY_LINE is Ctrl+L, for a new line to type in
    KEY_SHIFT = 0x80  // this is added to the keys that move the cursor while Shift is down, and to 1 to 9 and x while Alt is
};

// A program sees 1 MB of memory: first its stack, then the program itself. Before and after that is nothing.
#define PROGRAM_MEMORY      0x400000
#define PROGRAM_MEMORY_SIZE 0x100000
#define PROGRAM_START       0x410000  // also in program.ld

// To ask RYGAN for something, a program sets off this interrupt with one of the numbers below in rax.
#define ASK 0x80
enum { ASK_END, ASK_PRINT, ASK_PUT, ASK_CLEAR, ASK_COLUMNS, ASK_ROWS, ASK_KEY, ASK_SLEEP, ASK_TICKS,
       ASK_NAME, ASK_DRAW, ASK_FETCH, ASK_FETCHED, ASK_COPY };  // the last five are only for RYGAN's browser

// ASK_NAME sets the name of the browser's window, and ASK_DRAW its picture, with how many dots it's wide and high. Someone can
// change the size of the window at any time, and pictures with another size aren't shown. ASK_FETCH orders something from the
// web, and ASK_FETCHED finds out whether it's there. The browser can have this many orders at a time. ASK_COPY puts text on
// the clipboard.
#define FETCHES 8

// For the browser, ASK_KEY also returns what the mouse does: KEY_CLICK when the button goes down, KEY_DRAG for every new place
// until it goes up, KEY_MOVE for those without the button, and KEY_WHEEL_UP or KEY_WHEEL_DOWN for every step of the wheel. The
// place in the picture is in the bits from 8 and 20 on. When the mouse leaves the window, it's on the place NOWHERE, NOWHERE.
#define NOWHERE 4095
struct fetched {
    uint64_t body, size;         // where the page starts in the answer, and where it ends. It may be a gzip file
    char address[ADDRESS_ROOM];  // where it really came from
    char problem[128];           // why there is no answer, or nothing
};
