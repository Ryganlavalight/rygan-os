// The keyboard sends a number each time a key goes down or up. This turns them into characters.
#include "kernel.h"

#define LEFT_SHIFT  0x2a
#define RIGHT_SHIFT 0x36
#define CAPS_LOCK   0x3a
#define PAD_ENTER   0x1c  // these two number pad keys arrive as two-byte codes
#define PAD_SLASH   0x35

// The character on each key of a US keyboard, in the order the keyboard numbers its keys.
// 0 is a key that types nothing.
static const char plain[] =
    "\0\033" "1234567890-=\b\0" "qwertyuiop[]\n\0" "asdfghjkl;'`\0" "\\zxcvbnm,./\0*\0 "
    "\0\0\0\0\0\0\0\0\0\0\0\0\0" "789-456+1230.";
static const char shifted[] =
    "\0\033" "!@#$%^&*()_+\b\0" "QWERTYUIOP{}\n\0" "ASDFGHJKL:\"~\0" "|ZXCVBNM<>?\0*\0 "
    "\0\0\0\0\0\0\0\0\0\0\0\0\0" "789-456+1230.";

// Filled by the interrupt, emptied by keyboard_read().
static volatile uint8_t codes[64], added, taken;

void keyboard_interrupt(void) {
    codes[added % sizeof codes] = inb(0x60);
    added++;
}

// shortcut: arrow keys and the like type nothing, read them when the command line needs them in milestone 5
char keyboard_read(void) {
    static int shift, caps, two_byte;
    while (taken != added) {
        uint8_t code = codes[taken % sizeof codes];
        taken++;
        int second = two_byte;
        two_byte = code == 0xe0;
        int released = code & 0x80;
        code &= 0x7f;
        if (two_byte || (second && code != PAD_ENTER && code != PAD_SLASH))
            continue;
        if (code == LEFT_SHIFT || code == RIGHT_SHIFT)
            shift = !released;
        if (released || code >= sizeof plain)
            continue;
        if (code == CAPS_LOCK)
            caps = !caps;
        char c = (shift ? shifted : plain)[code];
        if (caps && (c | 32) >= 'a' && (c | 32) <= 'z')
            c ^= 32;  // swap upper and lower case
        if (c)
            return c;
    }
    return 0;
}
