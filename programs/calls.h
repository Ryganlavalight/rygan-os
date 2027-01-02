// What RYGAN and its programs agree on.
#pragma once
#include <stdint.h>

#define TICKS_PER_SECOND 100
#define ADDRESS_ROOM 4096  // for a web address, with a 0 at the end. Some that websites send you on to are very long

enum {  // keys that aren't characters. No typed character has these numbers
    KEY_UP = 1, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_MOVE, KEY_WHEEL_UP, KEY_WHEEL_DOWN,
    KEY_ALL = 14, KEY_COPY, KEY_CUT, KEY_PASTE, KEY_UNDO, KEY_HOME, KEY_END, KEY_DELETE, KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_CLICK, KEY_DRAG, KEY_LINE, KEY_ESCAPE = 27, KEY_F5, KEY_LET_GO, KEY_F6,  // KEY_LINE is Ctrl+L, for a new line to type in
    KEY_SHIFT = 0x80  // this is added to Tab and the keys that move the cursor while Shift is down, and to 1 to 9 and x while Alt is.
};                    // The browser gets these with it, too: Ctrl+Shift+C and the like, and the letters without a name here while Ctrl is down.
                      // For standard programs, there are also /, \ and ] while Ctrl is down, and capital letters while Alt is

// A program sees 1 MB of memory: first its stack, then the program itself. Before and after that is nothing.
#define PROGRAM_MEMORY      0x400000
#define PROGRAM_MEMORY_SIZE 0x100000
#define PROGRAM_START       0x410000  // also in program.ld

// To ask RYGAN for something, a program sets off this interrupt with one of the numbers below in rax.
#define ASK 0x80
enum { ASK_END, ASK_PRINT, ASK_PUT, ASK_CLEAR, ASK_COLUMNS, ASK_ROWS, ASK_KEY, ASK_SLEEP, ASK_TICKS,
       ASK_NAME, ASK_DRAW, ASK_FETCH, ASK_FETCHED, ASK_COPY,  // these five are only for RYGAN's browser
       ASK_WINDOW, ASK_WRITE,
       ASK_PASTE,                                             // and so are these
       ASK_COOKIES, ASK_COOKIE, ASK_KEPT, ASK_KEEP, ASK_MORE, ASK_SEND, ASK_SAVE, ASK_CHOOSE, ASK_CHOSEN,
       ASK_OPEN,
       ASK_DOTS, ASK_HELD, ASK_SOUND, ASK_WAITING,            // these are for every program again
       ASK_RYGANS, ASK_TELL, ASK_HEAR, ASK_OFFER, ASK_TAKE, ASK_WORDS,  // and so are these
       ASK_NEXT,                                              // this is for those that Files opens something with
       ASK_MAKE, ASK_PROBLEM, ASK_CODE };                     // and these three are only for the app with the AI

// ASK_WINDOW gives the program's window another name and another size, counted in characters. From then on, the program is an
// app: it gets to know what the mouse does, and its window closes when it ends. ASK_WRITE writes a text at any place, with a
// color for the characters and one for what's behind them.

// ASK_WORDS gets what was typed behind the program's name when it started, with a 0 at the end. The numbers are where to put that
// and how much room there is.

// ASK_DOTS draws a picture anywhere in the window. The first number is where its dots are, row by row, each like the colors in colors.h.
// The second one is how many it's wide, with how many it's high in the upper half. The third one is the place of its top left corner,
// with how far down that is in the upper half. What's outside of the window gets left out.

// ASK_HELD finds out whether a key is down right now, or was since the last time that the program asked for it. Nothing is down for a
// program that isn't at the front. Once a program has asked that, it's a game: Esc and Ctrl+C are keys like all others there.
enum { HELD_SHIFT = 128, HELD_CONTROL, HELD_ALT };  // the keys that only matter together with others. The rest is as in the list above

// ASK_SOUND plays sound after what the program has played before. The first number is where it is, and the second one how many samples
// that are, each with 16 bits for the left and as many for the right. It returns how many of them RYGAN has taken, because there's
// only room for SOUND_ROOM, or NO_SOUND if there's nothing that could play them. ASK_WAITING returns how many haven't been played yet.
#define SOUND_RATE 44100         // so many make a second
#define SOUND_ROOM 32768
#define NO_SOUND   ((uint64_t)-1)

// ASK_NEXT is for the programs that show pictures and play songs. They get the next file of that kind in the same folder, or the one
// before if the second number is 0. The first one is where its name goes, with room for 104 characters. It returns 0 if there's no other.

// Programs can talk to those on other RYGANs in the same home. ASK_RYGANS copies a list of RYGANS struct rygan to the first number. They
// stay in their places there, and the first one is this RYGAN itself. ASK_TELL sends a text: the numbers are the address, where the text is
// and how long it is. It returns 0 if RYGAN is too busy or doesn't know that address. ASK_HEAR gets the message with the number in
// the second one, or the next that's still there, and copies it to the first one. It returns 0 if there is none yet. The numbers
// start at 1, and what you've sent also gets one, as soon as it has arrived. All programs see all messages, so they should start with
// a word that says what they're about, like "chat hello". ASK_OFFER lets someone choose a file for an address. Over there, that's a message
// like "file 3 1200 photo.png", with the file's number and size. ASK_TAKE, with the number of that message, gets it into the folder
// downloads. For both, someone has to click or to press a key first. They return 0 if that doesn't work right now.
#define RYGANS       16
#define RYGAN_NAME   20          // for a name, with a 0 at the end
#define MESSAGE_ROOM 240         // the same for a text
struct rygan {
    uint32_t address;            // 0 if there is none in this place
    uint32_t is_here;            // 0 if it hasn't said anything for a while
    char name[RYGAN_NAME];
};
enum { FROM_THEM, FROM_ME, FROM_RYGAN };  // the last one is about something that worked or went wrong
struct message {
    uint64_t number;
    uint32_t address, kind;      // the address is the other one's
    char text[MESSAGE_ROOM];
};

// ASK_NAME sets the name of the browser's window, and ASK_DRAW its picture. The second number is how many dots it's wide, with how many
// it's high in the upper half. The third one is the first row that's different from the last picture, with how many there are in the upper
// half. Someone can change the size of the window at any time, and pictures with another size aren't shown. ASK_FETCH orders something from the
// web, and ASK_FETCHED finds out whether it's there. The browser can have this many orders at a time. ASK_COPY puts text on
// the clipboard. ASK_PASTE gets what's on there, but only once after each KEY_PASTE.
#define FETCHES 20
#define FORM_ROOM (32 << 20)     // how many bytes one can send
#define LINES_ROOM 16384         // and how long the lines from a script can be
struct wanted {                  // what ASK_FETCH orders
    char address[ADDRESS_ROOM];
    char from[ADDRESS_ROOM];     // the page with the link, the form or the picture, or nothing if you typed the address
    uint64_t is_page;            // or only a part of that page, like a picture
    uint64_t is_form;            // then it sends this:
    uint64_t body, size;
    char type[100];              // the way that it's written down
    // The rest is for what scripts want:
    char method[16];             // instead of GET or POST, or nothing
    uint64_t lines, lines_size;  // more lines for the start of the question, each with \r\n at its end
    uint64_t no_cookies;         // none go with it, and none come back
    uint64_t one_answer;         // the first answer counts, even if it only says where else to look
    uint64_t in_parts;           // it's given away while it comes in, however long that takes
    uint64_t is_socket;          // the same in both directions, until one side ends it. Websites call that a WebSocket
    uint64_t is_file;            // whatever comes for this page goes to the disk. That's for links that say "download", and
    char file[256];              // this is what they call it, or nothing
};

// With in_parts or is_socket, ASK_FETCHED only waits for the start of the answer. After that, ASK_MORE gets what has come since: it
// puts that at the second number, with room for the third one, and returns how long it is, or one of the two below. Through a
// socket, ASK_SEND sends something from there. That returns how much of it RYGAN has taken: nothing as long as it's busy with more.
#define ALL_HERE ((uint64_t)-1)  // that was the last part
#define BROKEN   ((uint64_t)-2)  // and here, some of it is missing

// For the browser and for apps, ASK_KEY also returns what the mouse does: KEY_CLICK when the button goes down, KEY_DRAG for
// every new place until it goes up, and KEY_WHEEL_UP or KEY_WHEEL_DOWN for every step of the wheel. The place in the window is
// in the bits from 8 and 20 on, counted in dots. Only the browser also gets KEY_LET_GO when the button goes up, and KEY_MOVE for
// new places without the button. When the mouse leaves its window, that's the place NOWHERE, NOWHERE.
#define NOWHERE 4095

struct fetched {
    uint64_t body, size;         // where the page starts in the answer, and where it ends. It may be a gzip file
    char address[ADDRESS_ROOM];  // where it really came from
    char problem[128];           // why there is no answer, or nothing
    char file[128];              // what it's called on RYGAN's disk, if it went there
};

// What comes for a page and isn't one goes straight to RYGAN's disk, into the folder downloads. The browser only gets its name. As long
// as some of it is missing, ASK_FETCHED returns IS_COMING, and the size is how much is there. ASK_SAVE does the same with something that
// a script has made. The first number is where a struct fetched with a name is, which gets the answer, too. The others say where the
// bytes are and how many. ASK_CHOOSE lets someone choose a file from the disk, or stops that if the first number is 0. ASK_CHOSEN finds
// out which one it is: it returns 0 as long as nobody knows, and NOTHING_CHOSEN if it's none at all. The first number is where a struct
// fetched for its name and size goes. The second one is where to put the file, or 0, and the third one how much room there is. It takes
// whole sectors of 512 bytes. ASK_OPEN opens another window of the browser. The number is where a struct fetched with its address is,
// which gets the answer, too. For each of these files and windows, someone has to click or to press a key first.
#define IS_COMING      2
#define NOTHING_CHOSEN 2

// With the name "picture", the browser has no window. Then it only makes the background for the desktop: it gets the file with
// ASK_CHOSEN, and gives back the picture with ASK_DRAW, in the size that's in its words. With the name of a picture there instead, it's
// an ordinary program that shows it in a window.

// Websites can remember things in the browser. For all of these, the first number is where the address of the page is, which has
// ADDRESS_ROOM characters. ASK_COOKIES puts the cookies that its scripts may see at the second one, like "name=value; other=value".
// The third one is how much room there is. Without enough of it, some are missing. ASK_COOKIE takes a new one, like
// "name=value; path=/", with its length. ASK_KEEP keeps a text for the website, in place of the one before, and ASK_KEPT gets it
// back. That returns how long it is, and only copies it if there's enough room.
#define KEPT_ROOM (2 << 20)      // for the text of one website

// The app with the AI (programs/ai.c) may use ASK_FETCH, ASK_FETCHED and ASK_MORE, too, but only for computers at home. It also has
// ASK_COPY, and ASK_KEPT and ASK_KEEP for its own settings, where the first number doesn't matter. ASK_MAKE saves C code as a file,
// turns it into a program and starts that. The numbers are where the code is, how long it is and where a struct ai_made is. ASK_PROBLEM
// gets the last mistake or crash, with the code around it: where to put that, and how much room there is. It returns how
// long it is. ASK_CODE does the same with the code of the program that the app has made last.
enum { MADE, HAS_MISTAKE, NOT_MADE };  // what ASK_MAKE returns. With NOT_MADE, it isn't about the code
struct ai_made {
    char name[32];               // of the program. RYGAN takes another one if that's taken, and only small letters, digits and -
    uint64_t again;              // the program takes the place of the one that the app made last
    uint64_t line;               // where the mistake is, or 0 if nobody knows
    char problem[200];           // what's wrong
};
