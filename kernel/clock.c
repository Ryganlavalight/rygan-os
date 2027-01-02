// The time of day. Every PC has a clock that keeps running on a battery, and in a VM, QEMU plays that clock. It shows the
// time in Greenwich without summer time, which is called UTC. This works out what time it is where you live.
// shortcut: doesn't know clocks with 12 hours, or with local time like on many PCs with Windows. Add both for real computers
#include "kernel.h"

#define SECONDS 0   // the clock's registers
#define MINUTES 2
#define HOURS   4
#define DAY     7
#define MONTH   8
#define YEAR    9
#define FORMAT  11
#define PLAIN   4   // if this bit of FORMAT isn't set, the numbers have 4 bits for each decimal digit

#define ZONE_FILE   SETTINGS "timezone"  // your time zone is in this file
#define A_DAY       1440        // minutes
#define FEBRUARY_29 60          // that's day 60 of the year 0, and leap days are easier to count from there

// When the clocks go forward and back: at this hour, on one of the Sundays in a month, where 5 is the last one. The hours
// are in winter time. But in Europe all clocks change at the same moment, so there they are in UTC.
static const struct summer {
    int month, sunday, hour, end_month, end_sunday, end_hour, is_utc;
} america = { 3, 2, 2, 11, 1, 1, 0 }, europe = { 3, 5, 1, 10, 5, 1, 1 },
  australia = { 10, 1, 2, 4, 1, 2, 0 }, new_zealand = { 9, 5, 2, 4, 1, 2, 0 };

struct zone {
    char name[12];
    int minutes;                  // how far it's ahead of UTC in winter
    const struct summer *summer;  // NULL if the clocks never change there
    char official[20];            // what web pages call it
};
static const struct zone zones[] = {
    { "hawaii", -600, NULL, "Pacific/Honolulu" }, { "alaska", -540, &america, "America/Anchorage" },
    { "pacific", -480, &america, "America/Los_Angeles" }, { "arizona", -420, NULL, "America/Phoenix" },
    { "mountain", -420, &america, "America/Denver" }, { "central", -360, &america, "America/Chicago" },
    { "eastern", -300, &america, "America/New_York" }, { "atlantic", -240, &america, "America/Halifax" },
    { "brazil", -180, NULL, "America/Sao_Paulo" }, { "utc", 0, NULL, "UTC" }, { "london", 0, &europe, "Europe/London" },
    { "paris", 60, &europe, "Europe/Paris" }, { "athens", 120, &europe, "Europe/Athens" },
    { "moscow", 180, NULL, "Europe/Moscow" }, { "dubai", 240, NULL, "Asia/Dubai" }, { "india", 330, NULL, "Asia/Kolkata" },
    { "bangkok", 420, NULL, "Asia/Bangkok" }, { "china", 480, NULL, "Asia/Shanghai" }, { "japan", 540, NULL, "Asia/Tokyo" },
    { "sydney", 600, &australia, "Australia/Sydney" }, { "auckland", 720, &new_zealand, "Pacific/Auckland" },
};
#define ZONES (sizeof zones / sizeof *zones)

static const char months[][10] = { "January", "February", "March", "April", "May", "June", "July", "August", "September",
                                   "October", "November", "December" };
static const char weekdays[][10] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

struct moment {
    int year, month, day, hour, minute;
};

static const struct zone *volatile here;  // your time zone, or NULL if you haven't picked one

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

// How many days it is since the year 0.
static uint32_t day_number(int year, int month, int day) {
    year -= month < 3;  // this way, a leap day comes at the end of a year
    return year * 365 + year / 4 - year / 100 + year / 400 + (153 * (month + (month < 3 ? 9 : -3)) + 2) / 5 + day
        + FEBRUARY_29 - 1;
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
    return day_number(2000 + number(year), number(month), number(day));  // the clock only has the year's last two digits
}

static int weekday(uint32_t day) {  // 0 is Sunday
    return (day + 6) % 7;
}

// The other way round: turns the minutes since the year 0 into a date and a time.
static struct moment moment_at(int64_t minutes) {
    const int day = minutes / A_DAY - FEBRUARY_29;
    struct moment m = { .hour = minutes % A_DAY / 60, .minute = minutes % 60 };
    m.year = day / 146097 * 400;  // 400 years always have so many days
    int left = day % 146097, years = (left - left / 1460 + left / 36524 - left / 146096) / 365;
    left -= years * 365 + years / 4 - years / 100;
    const int month = (5 * left + 2) / 153;  // from March on
    m.day = left - (153 * month + 2) / 5 + 1;
    m.month = month < 10 ? month + 3 : month - 9;
    m.year += years + (m.month < 3);
    return m;
}

static uint32_t find_sunday(int year, int month, int which) {
    uint32_t day = day_number(year, month, 1);
    day += (7 - weekday(day)) % 7 + 7 * (which - 1);
    return day < day_number(year, month + 1, 1) ? day : day - 7;  // no clock changes in December, so there is a next month
}

// How many minutes this time zone is ahead of UTC at a moment, which is in UTC.
static int minutes_ahead(const struct zone *zone, int64_t utc) {
    const struct summer *s = zone->summer;
    if (!s)
        return zone->minutes;
    const int year = moment_at(utc + zone->minutes).year;
    const int64_t now = utc + (s->is_utc ? 0 : zone->minutes);
    const int64_t start = (int64_t)find_sunday(year, s->month, s->sunday) * A_DAY + s->hour * 60;
    const int64_t end = (int64_t)find_sunday(year, s->end_month, s->end_sunday) * A_DAY + s->end_hour * 60;
    // In the south, summer goes on past the end of the year.
    int is_summer = start < end ? now >= start && now < end : now >= start || now < end;
    return zone->minutes + 60 * is_summer;
}

#define DAYS_TO_1970 719528  // from the year 0

static int64_t utc_now(void) {
    uint32_t seconds, day = clock_date(&seconds);
    return (int64_t)day * A_DAY + seconds / 60;
}

// From the clock that programs see. It can be a part of a second behind, and a program that starts at noon shouldn't see 11:59.
int64_t clock_minutes(void) {
    const int64_t utc = (int64_t)DAYS_TO_1970 * A_DAY + time_now() / 60000000000;
    return utc + (here ? minutes_ahead(here, utc) : 0);
}

static struct moment now_in(const struct zone *zone) {
    int64_t utc = utc_now();
    return moment_at(utc + (zone ? minutes_ahead(zone, utc) : 0));
}

static const char *write_time(char text[9], struct moment m) {
    memcpy(text + 2, ":00 AM", 7);
    text[3] += m.minute / 10;
    text[4] += m.minute % 10;
    text[6] = m.hour < 12 ? 'A' : 'P';
    return digits(text + 2, (m.hour + 11) % 12 + 1, 10);
}

uint64_t clock_now(void) {
    uint32_t seconds, days = clock_date(&seconds);
    return (days - DAYS_TO_1970) * 86400ull + seconds;
}

uint64_t clock_of(int year, int month, int day) {
    return (day_number(year, month, day) - DAYS_TO_1970) * 86400ull;
}

const char *clock_time(char text[9]) {
    return write_time(text, now_in(here));
}

static struct moment moment_of(uint64_t when) {
    const int64_t utc = (int64_t)DAYS_TO_1970 * A_DAY + when / 60;
    return moment_at(utc + (here ? minutes_ahead(here, utc) : 0));
}

void clock_say(char text[CLOCK_DAY], uint64_t when) {
    const struct moment m = moment_of(when);
    char number[5] = { 0 }, time[9];
    const int is_now = m.year == now_in(here).year;
    const char *day = digits(number + 2, m.day, 10), *end = is_now ? write_time(time, m) : digits(time + 4, m.year, 10);
    memset(text, 0, CLOCK_DAY);
    memcpy(text, months[m.month - 1], 3);
    text[3] = ' ';
    memcpy(text + 4, day, strlen(day));
    memcpy(text + strlen(text), ", ", 2);
    memcpy(text + strlen(text), end, is_now ? strlen(end) : 4);
}

uint32_t clock_for_zip(uint64_t when) {
    const struct moment m = moment_of(when);
    return m.year < 1980 ? 1 << 21 | 1 << 16  // the first day that they know
        : (uint32_t)(m.year - 1980) << 25 | m.month << 21 | m.day << 16 | m.hour << 11 | m.minute << 5 | when % 60 / 2;
}

// Reads something like +5:45. Returns 0 if it isn't that.
static int read_minutes(const char *text, int *minutes) {
    const int sign = *text == '-' ? -1 : 1;
    int parts[2] = { 0 }, digits = 0;
    if (*text != '-' && *text != '+')
        return 0;
    for (int part = 0; *++text;) {
        if (*text == ':' && !part && digits) {
            part++;
            digits = 0;
        } else if (*text >= '0' && *text <= '9' && ++digits < 3) {
            parts[part] = parts[part] * 10 + *text - '0';
        } else {
            return 0;
        }
    }
    *minutes = sign * (parts[0] * 60 + parts[1]);
    return digits && parts[0] <= 14 && parts[1] < 60;
}

// Goes by the time in this zone from now on. Returns 0 if there is none with that name.
static int use_zone(const char *name) {
    static struct zone other;
    int minutes;
    for (size_t i = 0; i < ZONES; i++)
        if (begins(name, zones[i].name) && !name[strlen(zones[i].name)]) {
            here = &zones[i];
            return 1;
        }
    if (!read_minutes(name, &minutes))
        return 0;
    other = (struct zone){ .minutes = minutes };
    memcpy(other.name, name, strlen(name));
    here = &other;
    return 1;
}

const char *clock_zone(size_t number) {
    return number < ZONES ? zones[number].name : NULL;
}

int clock_is_zone(size_t number) {
    return here == &zones[number];
}

const char *clock_zone_time(size_t number, char text[9]) {
    return write_time(text, now_in(&zones[number]));
}

static const char *save_zone(void) {
    char line[sizeof here->name + 1];
    memcpy(line, here->name, sizeof here->name);
    line[strlen(line)] = '\n';
    return file_save(ZONE_FILE, line, strlen(here->name) + 1);
}

const char *clock_use_zone(size_t number) {
    here = &zones[number];
    return save_zone();
}

void clock_start(void) {
    char name[SECTOR + 1] = "";
    size_t size, length = 0;
    if (!file_load(ZONE_FILE, name, SECTOR, &size))
        while (name[length] > ' ')
            length++;
    name[length] = 0;
    if (!use_zone(name))
        print("Clock: it shows UTC. To set your time zone, type: timezone\n");
}

void clock_print(void) {
    const struct moment m = now_in(here);
    char text[9];
    print("It's ");
    print(write_time(text, m));
    print(" on ");
    print(weekdays[weekday(day_number(m.year, m.month, m.day))]);
    print(", ");
    print(months[m.month - 1]);
    print(" ");
    print_number(m.day);
    print(", ");
    print_number(m.year);
    print(here ? ".\n" : ", in UTC. To set your time zone, type: timezone\n");
}

// Shows what time it is in every zone, so you can pick yours without knowing its name.
static void print_zones(void) {
    const size_t rows = (ZONES + 2) / 3;
    print("Find the line with your time, and type its name like this: timezone central\n");
    for (size_t i = 0; i < rows * 3; i++) {
        const size_t zone = i / 3 + i % 3 * rows;
        char text[9];
        if (zone < ZONES) {
            print("  ");
            print_wide(zones[zone].name, 11);
            print_wide(write_time(text, now_in(&zones[zone])), 11);
        }
        if (i % 3 == 2)
            print("\n");
    }
    print("If yours isn't there, type how far it's ahead of UTC, like: timezone +5:45\n");
}

void clock_set_zone(const char *name) {
    char text[9];
    if (!*name) {
        print_zones();
        return;
    }
    if (!use_zone(name)) {
        print("RYGAN doesn't know that time zone. Type timezone to see them all.\n");
        return;
    }
    print("It's ");
    print(clock_time(text));
    print(" here now.\n");
    const char *problem = save_zone();
    if (problem) {
        print("RYGAN can't remember that. ");
        print(problem);
    }
}

// The browser gets TZ=America/Chicago, because it knows all places with their summer time, or TZ=-05:45. All others get what the
// C library understands, like TZ=<-05:45>+05:45, where the first part is only a name, and that counts how far UTC is ahead, not how far you are.
void clock_setting(char text[CLOCK_SETTING], int is_browser) {
    const int ahead = here ? minutes_ahead(here, utc_now()) : 0, minutes = ahead < 0 ? -ahead : ahead;
    const char *official = here ? here->official : "UTC";
    memcpy(text, "TZ=", 4);
    text += 3;
    if (is_browser && *official) {
        memcpy(text, official, strlen(official) + 1);
        return;
    }
    char hours[] = "<+00:00>+00:00";
    hours[1] = ahead < 0 ? '-' : '+';
    hours[8] = ahead > 0 ? '-' : '+';
    for (int i = 2; i < 10; i += 7) {
        hours[i] += minutes / 600;
        hours[i + 1] += minutes / 60 % 10;
        hours[i + 3] += minutes % 60 / 10;
        hours[i + 4] += minutes % 10;
    }
    hours[7] = is_browser ? 0 : '>';
    if (is_browser)
        memcpy(text, hours + 1, 7);
    else
        memcpy(text, here ? hours : "UTC0", here ? sizeof hours : 5);
}

void clock_print_calendar(const char *month_name, int year) {
    const struct moment today = now_in(here);
    int month = 0;
    for (const char *c = month_name; *c >= '0' && *c <= '9' && month < 100; c++)
        month = month * 10 + *c - '0';
    for (int i = 0; i < 12 && month_name[0] && month_name[1] && month_name[2]; i++)
        if ((month_name[0] | 32) == (months[i][0] | 32) && (month_name[1] | 32) == months[i][1]
            && (month_name[2] | 32) == months[i][2])
            month = i + 1;
    if (!*month_name)
        month = today.month;
    if (!year)
        year = today.year;
    if (month < 1 || month > 12 || year < 1583 || year > 9999) {  // before that, the calendar was another one
        print("Type a month and a year, like: calendar july 2027\n");
        return;
    }
    const uint32_t first = day_number(year, month, 1);
    const uint32_t next = month < 12 ? day_number(year, month + 1, 1) : day_number(year + 1, 1, 1);
    for (size_t i = strlen(months[month - 1]); i < 15; i += 2)
        print(" ");
    print(months[month - 1]);
    print(" ");
    print_number(year);
    print("\nSu Mo Tu We Th Fr Sa\n");
    for (int i = 0; i < weekday(first); i++)
        print("   ");
    for (uint32_t day = first; day < next; day++) {
        char text[3] = "  ";
        digits(text + 2, day - first + 1, 10);
        print_in(day == day_number(today.year, today.month, today.day) ? LIT : terminal->ink, text);
        print(weekday(day) == 6 || day + 1 == next ? "\n" : " ");
    }
}
