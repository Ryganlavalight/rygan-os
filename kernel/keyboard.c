// The keyboard sends a number each time a key goes down or up. This turns them into characters.
#include "kernel.h"

#define ESCAPE      0x01
#define LEFT_SHIFT  0x2a
#define RIGHT_SHIFT 0x36
#define CAPS_LOCK   0x3a
#define PAGE_UP     0x49  // after 0xe0
#define PAGE_DOWN   0x51

// The character on each key of a US keyboard, in the order the keyboard numbers its keys.
// 0 is a key that types nothing.
static const char plain[] =
    "\0\0" "1234567890-=\b\0" "qwertyuiop[]\n\0" "asdfghjkl;'`\0" "\\zxcvbnm,./\0*\0 "
    "\0\0\0\0\0\0\0\0\0\0\0\0\0" "789-456+1230.";
static const char shifted[] =
    "\0\0" "!@#$%^&*()_+\b\0" "QWERTYUIOP{}\n\0" "ASDFGHJKL:\"~\0" "|ZXCVBNM<>?\0*\0 "
    "\0\0\0\0\0\0\0\0\0\0\0\0\0" "789-456+1230.";

// Keys that send a two-byte code: the arrows, and Enter and / on the number pad.
static const char two_byte_keys[] = {
    [0x1c] = '\n', [0x35] = '/', [0x48] = KEY_UP, [0x4b] = KEY_LEFT, [0x4d] = KEY_RIGHT, [0x50] = KEY_DOWN,
};

// Filled by the interrupt, emptied by keyboard_read(). One queue is for the terminal, the other for the rest of the desktop.
static volatile char keys[2][64];
static volatile uint8_t added[2], taken[2];
volatile int keyboard_for, keyboard_escape;

static void add(char key) {
    int to = keyboard_for;
    if (to == FOR_TERMINAL && terminal->back)
        text_scroll(terminal, -(int)terminal->back);  // back to where you type
    if ((uint8_t)(added[to] - taken[to]) < sizeof keys[to])  // if nobody has read the keys for a while, new ones get lost
        keys[to][added[to]++ % sizeof keys[to]] = key;
}

void keyboard_interrupt(void) {
    static int shift, caps, two_byte;
    uint8_t code = inb(0x60);
    int second = two_byte, released = code & 0x80;
    two_byte = code == 0xe0;
    code &= 0x7f;
    if (two_byte)
        return;
    if (second) {
        if (!released && code < sizeof two_byte_keys && two_byte_keys[code])
            add(two_byte_keys[code]);
        if (!released && keyboard_for == FOR_TERMINAL && (code == PAGE_UP || code == PAGE_DOWN))
            text_scroll(terminal, (int)(terminal->rows - 1) * (code == PAGE_UP ? 1 : -1));
        return;
    }
    if (code == LEFT_SHIFT || code == RIGHT_SHIFT)
        shift = !released;
    if (released || code >= sizeof plain)
        return;
    if (code == ESCAPE && keyboard_for == FOR_TERMINAL)
        keyboard_escape = 1;
    if (code == CAPS_LOCK)
        caps = !caps;
    char c = (shift ? shifted : plain)[code];
    if (caps && (c | 32) >= 'a' && (c | 32) <= 'z')
        c ^= 32;  // swap upper and lower case
    if (c)
        add(c);
}

char keyboard_read(int whose) {
    if (taken[whose] == added[whose])
        return 0;
    char key = keys[whose][taken[whose] % sizeof keys[whose]];
    taken[whose]++;
    return key;
}
