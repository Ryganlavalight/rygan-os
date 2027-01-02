// The keyboard sends a number each time a key goes down or up. This turns them into characters.
#include "kernel.h"

#define ESCAPE      0x01
#define TAB         0x0f
#define LEFT_SHIFT  0x2a
#define RIGHT_SHIFT 0x36
#define CAPS_LOCK   0x3a
#define F1          0x3b
#define F10         0x44
#define F11         0x57
#define F12         0x58
#define CONTROL     0x1d
#define ALT         0x38

// The character on each key of a US keyboard, in the order the keyboard numbers its keys.
// 0 is a key that types nothing.
static const char plain[] =
    "\0\0" "1234567890-=\b\t" "qwertyuiop[]\n\0" "asdfghjkl;'`\0" "\\zxcvbnm,./\0*\0 "
    "\0\0\0\0\0\0\0\0\0\0\0\0\0" "789-456+1230.";
static const char shifted[] =
    "\0\0" "!@#$%^&*()_+\b\0" "QWERTYUIOP{}\n\0" "ASDFGHJKL:\"~\0" "|ZXCVBNM<>?\0*\0 "
    "\0\0\0\0\0\0\0\0\0\0\0\0\0" "789-456+1230.";

// Keys that send a two-byte code: Enter and / on the number pad, the arrows and the keys above them.
static const char two_byte_keys[] = {
    [0x1c] = '\n', [0x35] = '/', [0x48] = KEY_UP, [0x4b] = KEY_LEFT, [0x4d] = KEY_RIGHT, [0x50] = KEY_DOWN,
    [0x47] = KEY_HOME, [0x49] = KEY_PAGE_UP, [0x4f] = KEY_END, [0x51] = KEY_PAGE_DOWN, [0x53] = KEY_DELETE,
};

// Filled by the interrupt, emptied by keyboard_read(). One queue is for the terminal, the other for the rest of the desktop.
static volatile char keys[2][128];  // a command with the longest name for a file fits in there
static volatile uint8_t added[2], taken[2];
volatile int keyboard_for, keyboard_escape, keyboard_used;

static void add(int to, char key) {
    keyboard_used = 1;
    if (to == FOR_TERMINAL && terminal->back)
        text_scroll(terminal, -(int)terminal->back);  // back to where you type
    if ((uint8_t)(added[to] - taken[to]) < sizeof keys[to])  // if nobody has read the keys for a while, new ones get lost
        keys[to][added[to]++ % sizeof keys[to]] = key;
}

// Games want to know which keys are down. Those that send two bytes are 128 places behind the others. If a key goes down and up again
// before anyone asks, that still counts once, for a fifth of a second. What was typed somewhere else before that doesn't.
static volatile uint8_t held[256];
static volatile uint64_t was_held[256];  // since when, counted from 1, or 0

int keyboard_held(uint8_t key) {
    static const uint8_t others[][2] = {
        { KEY_ESCAPE, ESCAPE }, { KEY_F5, F1 + 4 }, { HELD_SHIFT, LEFT_SHIFT }, { HELD_SHIFT, RIGHT_SHIFT }, { HELD_CONTROL, CONTROL },
        { HELD_CONTROL, CONTROL | 0x80 }, { HELD_ALT, ALT }, { HELD_ALT, ALT | 0x80 },
    };
    int is_held = 0;
    for (size_t code = 0; key && code < sizeof held; code++) {
        int fits = code < sizeof plain ? plain[code] == (char)key : code >= 0x80 && code - 0x80 < sizeof two_byte_keys
            && two_byte_keys[code - 0x80] == (char)key;
        for (size_t i = 0; i < sizeof others / sizeof *others; i++)
            fits |= others[i][0] == key && others[i][1] == code;
        if (fits) {
            is_held |= held[code] || (was_held[code] && ticks + 1 - was_held[code] < TICKS_PER_SECOND / 5);
            was_held[code] = 0;
        }
    }
    return is_held;
}

void keyboard_code(uint8_t code) {
    static int shift, control, alt, caps, two_byte;
    int second = two_byte, released = code & 0x80;
    two_byte = code == 0xe0;
    code &= 0x7f;
    if (two_byte)
        return;
    held[code | (second ? 0x80 : 0)] = !released;
    if (!released)
        was_held[code | (second ? 0x80 : 0)] = ticks + 1;
    if (second) {
        char key = code < sizeof two_byte_keys ? two_byte_keys[code] : 0;
        if (code == CONTROL)
            control = !released;
        if (code == ALT)
            alt = !released;
        if (released || !key)
            return;
        if (alt && key >= KEY_UP && key <= KEY_RIGHT) {
            add(FOR_DESKTOP, "^_<>"[key - KEY_UP] | KEY_SHIFT);  // for the window at the front
            return;
        }
        if (keyboard_for == FOR_DESKTOP)
            add(FOR_DESKTOP, shift && key != '\n' && key != '/' && key != KEY_DELETE ? key | KEY_SHIFT : key);
        else if (key == KEY_PAGE_UP || key == KEY_PAGE_DOWN)
            text_scroll(terminal, (int)(terminal->rows - 1) * (key == KEY_PAGE_UP ? 1 : -1));
        else
            add(FOR_TERMINAL, key);
        return;
    }
    if (code == LEFT_SHIFT || code == RIGHT_SHIFT)
        shift = !released;
    if (code == CONTROL)
        control = !released;
    if (code == ALT)
        alt = !released;
    if (released)
        return;
    const int f = code >= F1 && code <= F10 ? code - F1 : code == F11 || code == F12 ? code - F11 + 10 : -1;
    if (f >= 0 && keyboard_for == FOR_DESKTOP)
        add(FOR_DESKTOP, f == 4 ? KEY_F5 : f == 5 ? KEY_F6 : KEY_F(f + 1));
    if (code >= sizeof plain)
        return;
    if (code == ESCAPE) {
        keyboard_escape |= keyboard_for == FOR_TERMINAL;
        add(keyboard_for, KEY_ESCAPE);
    }
    if (code == CAPS_LOCK)
        caps = !caps;
    if (code == TAB && shift && keyboard_for == FOR_DESKTOP)
        add(FOR_DESKTOP, '\t' | KEY_SHIFT);
    const int is_letter = plain[code] >= 'a' && plain[code] <= 'z';
    if (control) {
        static const char letters[][2] = {
            { 'a', KEY_ALL }, { 'c', KEY_COPY }, { 'x', KEY_CUT }, { 'v', KEY_PASTE }, { 'z', KEY_UNDO }, { 'l', KEY_LINE },
        };
        const int is_known = is_letter || plain[code] == '/' || plain[code] == '\\' || plain[code] == ']';
        char key = is_known && keyboard_for == FOR_DESKTOP ? plain[code] | KEY_SHIFT : 0;
        for (size_t i = 0; i < sizeof letters / sizeof *letters; i++)
            if (plain[code] == letters[i][0])
                key = shift && keyboard_for == FOR_DESKTOP ? letters[i][1] | KEY_SHIFT : letters[i][1];
        if (key)  // the desktop knows what's selected in the terminal, too
            add(key == KEY_ALL || key == KEY_COPY ? FOR_DESKTOP : keyboard_for, key);
        return;
    }
    if (alt) {
        if ((plain[code] >= '0' && plain[code] <= '9') || plain[code] == 'x')
            add(FOR_DESKTOP, plain[code] | KEY_SHIFT);
        else if (is_letter && keyboard_for == FOR_DESKTOP)
            add(FOR_DESKTOP, (plain[code] - 32) | KEY_SHIFT);
        return;
    }
    char c = (shift ? shifted : plain)[code];
    if (caps && (c | 32) >= 'a' && (c | 32) <= 'z')
        c ^= 32;  // swap upper and lower case
    if (c)
        add(keyboard_for, c);
}

void keyboard_type(const char *text) {
    uint64_t flags = interrupts_off();
    while (*text)
        add(FOR_TERMINAL, *text++);
    interrupts_restore(flags);
}

char keyboard_read(int whose) {
    if (taken[whose] == added[whose])
        return 0;
    char key = keys[whose][taken[whose] % sizeof keys[whose]];
    taken[whose]++;
    return key;
}
