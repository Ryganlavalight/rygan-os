// The time of day, from the clock that every PC keeps running on a battery. In a VM, QEMU plays that clock.
// shortcut: shows the time as the clock has it, add time zones when that's not enough, and 12-hour clocks if RYGAN ever runs outside QEMU
#include "kernel.h"

#define SECONDS 0   // the clock's registers
#define MINUTES 2
#define HOURS   4
#define DAY     7
#define MONTH   8
#define YEAR    9
#define FORMAT  11
#define PLAIN   4   // if this bit of FORMAT isn't set, the numbers have 4 bits for each decimal digit

static int read(uint8_t what) {
    uint64_t flags = interrupts_off();  // or another job could ask for something else in between
    outb(0x70, what);
    int value = inb(0x71);
    interrupts_restore(flags);
    return value;
}

static int number(int value) {
    return read(FORMAT) & PLAIN ? value : (value >> 4) * 10 + (value & 15);
}

uint32_t clock_date(uint32_t *seconds) {
    int day, month, year, hours, minutes, second;
    do {
        second = read(SECONDS);
        minutes = read(MINUTES);
        hours = read(HOURS);
        day = read(DAY);
        month = read(MONTH);
        year = read(YEAR);
    } while (second != read(SECONDS));  // it may have been halfway to the next one
    *seconds = number(hours) * 3600 + number(minutes) * 60 + number(second);
    day = number(day);
    month = number(month);
    year = 2000 + number(year);  // the clock only has the last two digits
    year -= month < 3;           // this way, a leap day comes at the end of a year
    return year * 365 + year / 4 - year / 100 + year / 400 + (153 * (month + (month < 3 ? 9 : -3)) + 2) / 5 + day + 59;
}

uint64_t clock_now(void) {
    const uint32_t days_to_1970 = 719528;  // from the year 0
    uint32_t seconds, days = clock_date(&seconds);
    return (days - days_to_1970) * 86400ull + seconds;
}

const char *clock_time(char text[9]) {
    int hours, minutes;
    do {
        hours = read(HOURS);
        minutes = read(MINUTES);
    } while (hours != read(HOURS) || minutes != read(MINUTES));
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
