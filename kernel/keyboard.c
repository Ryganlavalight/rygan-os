// The keyboard sends a number each time a key goes down or up. This turns them into characters.
#include "kernel.h"

#define ESCAPE      0x01
#define LEFT_SHIFT  0x2a
#define RIGHT_SHIFT 0x36
#define CAPS_LOCK   0x3a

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

// Filled by the interrupt, emptied by keyboard_read().
static volatile uint8_t codes[64], added, taken;
volatile int keyboard_escape;

void keyboard_interrupt(void) {
    uint8_t code = inb(0x60);
    if (code == ESCAPE)
        keyboard_escape = 1;
    if ((uint8_t)(added - taken) < sizeof codes)  // if nobody has read the keys for a while, new ones get lost
        codes[added++ % sizeof codes] = code;
}

char keyboard_read(void) {
    static int shift, caps, two_byte;
    while (taken != added) {
        uint8_t code = codes[taken % sizeof codes];
        taken++;
        int second = two_byte;
        two_byte = code == 0xe0;
        int released = code & 0x80;
        code &= 0x7f;
        if (two_byte)
            continue;
        if (second) {
            if (!released && code < sizeof two_byte_keys && two_byte_keys[code])
                return two_byte_keys[code];
            continue;
        }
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
