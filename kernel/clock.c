// The time of day, from the clock that every PC keeps running on a battery. In a VM, QEMU plays that clock.
// shortcut: shows the time as the clock has it, add time zones when that's not enough, and 12-hour clocks if RYGAN ever runs outside QEMU
#include "kernel.h"

#define MINUTES 2   // the clock's registers
#define HOURS   4
#define DAY     7
#define MONTH   8
#define YEAR    9
#define FORMAT  11
#define PLAIN   4   // if this bit of FORMAT isn't set, the numbers have 4 bits for each decimal digit

static int read(uint8_t what) {
    outb(0x70, what);
    return inb(0x71);
}

static int number(int value) {
    return read(FORMAT) & PLAIN ? value : (value >> 4) * 10 + (value & 15);
}

uint32_t clock_date(uint32_t *seconds) {
    int day, month, year, hours, minutes;
    do {
        minutes = read(MINUTES);
        hours = read(HOURS);
        day = read(DAY);
        month = read(MONTH);
        year = read(YEAR);
    } while (minutes != read(MINUTES));
    *seconds = number(hours) * 3600 + number(minutes) * 60;
    day = number(day);
    month = number(month);
    year = 2000 + number(year);  // the clock only has the last two digits
    year -= month < 3;           // this way, a leap day comes at the end of a year
    return year * 365 + year / 4 - year / 100 + year / 400 + (153 * (month + (month < 3 ? 9 : -3)) + 2) / 5 + day + 59;
}

const char *clock_time(char text[9]) {
    int hours, minutes;
    do {
        hours = read(HOURS);
        minutes = read(MINUTES);
    } while (hours != read(HOURS) || minutes != read(MINUTES));  // it may have been halfway to the next minute
    hours = number(hours);
    minutes = number(minutes);
    text[8] = 0;
    text[7] = 'M';
    text[6] = hours < 12 ? 'A' : 'P';
    text[5] = ' ';
    text[4] = '0' + minutes % 10;
    text[3] = '0' + minutes / 10;
    text[2] = ':';
    return digits(text + 2, (hours + 11) % 12 + 1, 10);
}
