// What RYGAN and its programs agree on.
#pragma once
#include <stdint.h>

#define TICKS_PER_SECOND 100
#define ADDRESS_ROOM 4096  // for a web address, with a 0 at the end. Some that websites send you on to are very long

enum {  // keys that aren't characters. No typed character has these numbers
    KEY_UP = 1, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_MOVE, KEY_WHEEL_UP, KEY_WHEEL_DOWN,
    KEY_ALL = 14, KEY_COPY, KEY_CUT, KEY_PASTE, KEY_UNDO, KEY_HOME, KEY_END, KEY_DELETE, KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_CLICK, KEY_DRAG, KEY_LINE, KEY_ESCAPE = 27, KEY_F5, KEY_LET_GO,  // KEY_LINE is Ctrl+L, for a new line to type in
    KEY_SHIFT = 0x80  // this is added to Tab and the keys that move the cursor while Shift is down, and to 1 to 9 and x while Alt is
};

// A program sees 1 MB of memory: first its stack, then the program itself. Before and after that is nothing.
#define PROGRAM_MEMORY      0x400000
#define PROGRAM_MEMORY_SIZE 0x100000
#define PROGRAM_START       0x410000  // also in program.ld

// To ask RYGAN for something, a program sets off this interrupt with one of the numbers below in rax.
#define ASK 0x80
enum { ASK_END, ASK_PRINT, ASK_PUT, ASK_CLEAR, ASK_COLUMNS, ASK_ROWS, ASK_KEY, ASK_SLEEP, ASK_TICKS,
       ASK_NAME, ASK_DRAW, ASK_FETCH, ASK_FETCHED, ASK_COPY,  // these five are only for RYGAN's browser
       ASK_WINDOW, ASK_WRITE,
       ASK_PASTE };                                           // and so is this one

// ASK_WINDOW gives the program's window another name and another size, counted in characters. From then on, the program is an
// app: it gets to know what the mouse does, and its window closes when it ends. ASK_WRITE writes a text at any place, with a
// color for the characters and one for what's behind them.

// ASK_NAME sets the name of the browser's window, and ASK_DRAW its picture, with how many dots it's wide and high. Someone can
// change the size of the window at any time, and pictures with another size aren't shown. ASK_FETCH orders something from the
// web, and ASK_FETCHED finds out whether it's there. The browser can have this many orders at a time. ASK_COPY puts text on
// the clipboard. ASK_PASTE gets what's on there, but only once after each KEY_PASTE.
#define FETCHES 8
#define FORM_ROOM (1 << 20)      // how many bytes one can send
struct wanted {                  // what ASK_FETCH orders
    char address[ADDRESS_ROOM];
    char from[ADDRESS_ROOM];     // the page with the link, the form or the picture, or nothing if you typed the address
    uint64_t is_page;            // or only a part of that page, like a picture
    uint64_t is_form;            // then it sends this:
    uint64_t body, size;
    char type[100];              // the way that it's written down
};

// For the browser and for apps, ASK_KEY also returns what the mouse does: KEY_CLICK when the button goes down, KEY_DRAG for
// every new place until it goes up, and KEY_WHEEL_UP or KEY_WHEEL_DOWN for every step of the wheel. The place in the window is
// in the bits from 8 and 20 on, counted in dots. Only the browser also gets KEY_LET_GO when the button goes up, and KEY_MOVE for
// new places without the button. When the mouse leaves its window, that's the place NOWHERE, NOWHERE.
#define NOWHERE 4095
struct fetched {
    uint64_t body, size;         // where the page starts in the answer, and where it ends. It may be a gzip file
    char address[ADDRESS_ROOM];  // where it really came from
    char problem[128];           // why there is no answer, or nothing
};
