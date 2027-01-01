// The controller for a keyboard and a mouse with round plugs. Only old PCs have those, but most laptops still have the controller,
// for their own keyboard and touchpad.
#include "kernel.h"

#define DATA   0x60
#define STATE  0x64      // what's written here is for the controller itself
#define FULL   1         // there's a byte for us
#define BUSY   2         // the last one from us is still waiting
#define MOUSE  0x20      // the byte is from the mouse
#define YES    0xfa      // both say this to everything that they understand

static int works;        // 1 if the controller is there and ready
static volatile int has_answered;  // whether the keyboard has said YES
static int size = 3;     // how many bytes the mouse sends each time. With a wheel, it's one more

static int wait_until(uint8_t bit, int is_set) {  // 0 if that takes too long
    for (const uint64_t end = ticks + 5; ticks < end;)
        if (!!(inb(STATE) & bit) == is_set)
            return 1;
    return 0;
}

static void tell(uint16_t port, uint8_t what) {
    wait_until(BUSY, 0);
    outb(port, what);
}

static int hear(void) {  // -1 if nothing comes
    return wait_until(FULL, 1) ? inb(DATA) : -1;
}

static int tell_mouse(uint8_t what) {  // returns its answer
    tell(STATE, 0xd4);
    tell(DATA, what);
    for (int tries = 0; tries < 10 && wait_until(FULL, 1); tries++) {
        const int is_from_mouse = inb(STATE) & MOUSE, data = inb(DATA);
        if (is_from_mouse)
            return data;
    }
    return -1;
}

static void set_up_mouse(void) {
    static const uint8_t wheel[] = { 0xf6, 0xf3, 200, 0xf3, 100, 0xf3, 80 };  // that's how to ask whether it has one
    for (size_t i = 0; i < sizeof wheel; i++)
        if (tell_mouse(wheel[i]) != YES)
            return;  // there is no mouse
    if (tell_mouse(0xf2) == YES && hear() == 3)
        size = 4;
    tell_mouse(0xf4);  // from now on, it tells when it moves
}

void ps2_start(int with_mouse) {
    if (inb(STATE) == 0xff)  // nobody is there
        return;
    tell(STATE, 0xad);  // both have to be quiet for a moment
    tell(STATE, 0xa7);
    for (int i = 0; i < 100 && inb(STATE) & FULL; i++)
        inb(DATA);
    tell(STATE, 0x20);
    const int rules = hear();
    if (rules >= 0) {
        tell(STATE, 0x60);
        tell(DATA, (rules | 0x43) & ~0x30);  // both may send, and the keys have the numbers that keyboard.c knows
    }
    tell(STATE, 0xae);
    static const uint8_t keyboard[] = { 0xed, 0, 0xf4 };  // all its lights are off, and it tells about its keys
    for (size_t i = 0; i < sizeof keyboard; i++) {
        tell(DATA, keyboard[i]);
        hear();
    }
    tell(STATE, 0xa8);
    if (with_mouse)
        set_up_mouse();
    works = 1;
}

// How far the mouse has moved comes in 2 or 3 bytes, after one with the buttons and with what didn't fit in the others.
static void take_from_mouse(uint8_t data) {
    static uint8_t packet[4];
    static int count;
    static uint64_t last;
    if (ticks > last + 5)  // the rest of the last ones got lost
        count = 0;
    last = ticks;
    packet[count++] = data;
    if (!(packet[0] & 8))  // the first one always has this bit
        count = 0;
    if (count < size)
        return;
    count = 0;
    if (!(packet[0] & 0xc0))  // these would mean that it was too far to count
        mouse_moved(packet[1] - (packet[0] << 4 & 0x100), (packet[0] << 3 & 0x100) - packet[2], packet[0] & 1,
                    size == 4 ? (int8_t)packet[3] : 0);
}

int ps2_read(void) {
    const uint8_t state = works ? inb(STATE) : 0;
    if (!(state & FULL))
        return 0;
    const uint8_t data = inb(DATA);
    if (state & MOUSE)
        take_from_mouse(data);
    else if (data == YES)
        has_answered = 1;
    else
        keyboard_code(data);
    return 1;
}

// The firmware of many PCs makes a USB keyboard look like an old one at first. So this is only right after usb.c has taken that over.
int ps2_has_keyboard(void) {
    has_answered = 0;
    if (works)
        tell(DATA, 0xf4);
    job_sleep(TICKS_PER_SECOND / 10);
    return has_answered;
}
