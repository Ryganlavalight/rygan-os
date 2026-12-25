// The time of day, from the clock that every PC keeps running on a battery. In a VM, QEMU plays that clock.
// shortcut: shows the time as the clock has it, add time zones when that's not enough, and 12-hour clocks if RYGAN ever runs outside QEMU
#include "kernel.h"

#define MINUTES 2   // the clock's registers
#define HOURS   4
#define FORMAT  11
#define PLAIN   4   // if this bit of FORMAT isn't set, the numbers have 4 bits for each decimal digit

static int read(uint8_t what) {
    outb(0x70, what);
    return inb(0x71);
}

const char *clock_time(char text[9]) {
    int hours, minutes;
    do {
        hours = read(HOURS);
        minutes = read(MINUTES);
    } while (hours != read(HOURS) || minutes != read(MINUTES));  // it may have been halfway to the next minute
    if (!(read(FORMAT) & PLAIN)) {
        hours = (hours >> 4) * 10 + (hours & 15);
        minutes = (minutes >> 4) * 10 + (minutes & 15);
    }
    text[8] = 0;
    text[7] = 'M';
    text[6] = hours < 12 ? 'A' : 'P';
    text[5] = ' ';
    text[4] = '0' + minutes % 10;
    text[3] = '0' + minutes / 10;
    text[2] = ':';
    return digits(text + 2, (hours + 11) % 12 + 1, 10);
}
