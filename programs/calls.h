// What RYGAN and its programs agree on.
#pragma once
#include <stdint.h>

#define TICKS_PER_SECOND 100
#define ADDRESS_ROOM 4096  // for a web address, with a 0 at the end. Some that websites send you on to are very long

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
       ASK_NAME, ASK_DRAW, ASK_FETCH, ASK_FETCHED };  // the last four are only for RYGAN's browser

// ASK_NAME sets the name of the browser's window, and ASK_DRAW its picture. ASK_FETCH orders something from the web, and
// ASK_FETCHED finds out whether it's there. The browser can have this many orders at a time. ASK_KEY also returns clicks
// for it: a KEY_CLICK, with the place in the picture in the bits from 8 and 20 on.
#define FETCHES 4
struct fetched {
    uint64_t body, size;         // where the page starts in the answer, and where it ends
    char address[ADDRESS_ROOM];  // where it really came from
    char problem[128];           // why there is no answer, or nothing
};
