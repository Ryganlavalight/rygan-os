// Programs in the background: they have no window, and RYGAN can start them by itself, at a time or when it starts. What they
// print goes into a file.
// shortcut: goes by the clock on the wall. So on the night when summer time begins, one for 2:30 doesn't start, and in the one when it
// ends, it starts twice. Count in UTC if that ever matters
#include "program.h"

#define LIST       SETTINGS "schedule"  // each line has the time, and then what to start
#define OUTPUT     "output/"            // the folder with what they print
#define A_DAY      1440                 // minutes
#define SAVE_AFTER (10 * TICKS_PER_SECOND)  // while it still runs. At its end, it happens right away

struct when {
    int at_start;     // when RYGAN starts,
    int every;        // or every so many minutes, counted from midnight on,
    int minute;       // or at this minute of the day if that's 0
};

// Reads a number. Returns what comes after it, or NULL if there is none.
static const char *read_number(const char *text, int *number) {
    const char *start = text;
    for (*number = 0; *text >= '0' && *text <= '9' && *number < 10000; text++)
        *number = *number * 10 + *text - '0';
    return text == start ? NULL : text;
}

static int is(const char *text, const char *word) {  // capitals don't matter
    return begins(text, word) && !text[strlen(word)];
}

// Reads something like start, hour, 10min, 19:30 or 7:30pm. Returns 0 if it's none of these.
static int read_when(const char *word, struct when *when) {
    int number, minutes;
    *when = (struct when){ .at_start = is(word, "start"), .every = is(word, "hour") ? 60 : 0 };
    if (when->at_start || when->every)
        return 1;
    word = read_number(word, &number);
    if (word && is(word, "min") && number > 0 && number <= A_DAY) {
        when->every = number;
        return 1;
    }
    if (!word || *word != ':' || word[1] < '0' || word[1] > '5' || word[2] < '0' || word[2] > '9')
        return 0;
    word = read_number(word + 1, &minutes);
    const int is_morning = is(word, "am"), is_later = is(word, "pm");
    if (is_morning || is_later ? !number || number > 12 : *word || number > 23)
        return 0;
    number = is_morning || is_later ? number % 12 + 12 * is_later : number;
    when->minute = number * 60 + minutes;
    return minutes < 60;
}

static int is_due(const struct when *when, int minute) {
    return !when->at_start && (when->every ? minute % when->every == 0 : minute == when->minute);
}

// The name of the file is made of all its words, because there may be several programs in Python, for example.
static void name_output(const char *line, char name[NAME_ROOM]) {
    size_t length = sizeof OUTPUT - 1;
    memset(name, 0, NAME_ROOM);
    memcpy(name, OUTPUT, length);
    for (; *line && length < NAME_ROOM - 2; line++)
        if (*line != ' ' || (line[1] && line[1] != ' '))
            name[length++] = *line == ' ' || *line == '/' ? '-' : *line;
}

static void save_output(struct program *p) {
    char name[NAME_ROOM];
    struct hidden *h = &p->hidden;
    name_output(h->line, name);
    HOLD(h->lock);
    h->is_new = 0;
    if (h->size)
        file_save(name, h->output, h->size);
    else
        file_delete(name, 0);  // what it printed the last time would be confusing
}

static const char *start(const char *line) {
    static char lock;
    static struct hidden h;
    HOLD(lock);
    for (int i = 0; i < HIDDEN; i++) {
        struct program *p = program_hidden(i);
        if (p && !p->hidden.end && same(p->hidden.line, line))
            return "It's still running. To end it, type stop and its name.\n";
    }
    h = (struct hidden){ 0 };
    memcpy(h.line, line, strlen(line));
    return program_hide(&h);
}

// Starts what's in the list for this minute of the day, or for the start of RYGAN if that's -1.
static void start_all(int minute) {
    static char text[LIST_ROOM], line[LINE_SIZE];
    const char *at = text;
    if (list_load(LIST, text))
        return;
    while (list_next(&at, line)) {
        struct when when;
        char *what = line;
        while (*what && *what != ' ')
            what++;
        while (*what == ' ')
            *what++ = 0;
        if (!read_when(line, &when) || !(minute < 0 ? when.at_start : is_due(&when, minute)))
            continue;
        const char *problem = start(what);
        if (!problem || begins(problem, "It's still"))
            continue;
        char name[NAME_ROOM];  // nobody is at the terminal, so that's the place to say it
        name_output(what, name);
        file_save(name, problem, strlen(problem));
    }
}

static void look_after_programs(void) {
    static uint64_t saved_at[HIDDEN];
    for (int i = 0; i < HIDDEN; i++) {
        struct program *p = program_hidden(i);
        if (!p || p->hidden.end)  // those with an end belong to pages.c
            continue;
        const int ended = p->ended;
        if (ended || (p->hidden.is_new && ticks > saved_at[i] + SAVE_AFTER)) {
            save_output(p);
            saved_at[i] = ticks;
        }
        if (ended)
            program_done(p);
    }
}

static void work(void) {
    int64_t last = clock_minutes();
    start_all(-1);
    for (;; job_sleep(TICKS_PER_SECOND / 10)) {
        look_after_programs();
        const int64_t now = clock_minutes();
        if (now < last || now > last + 10)  // someone has set the clock, or the VM was asleep
            last = now - 1;
        while (last < now)
            start_all(++last % A_DAY);
    }
}

void background_start(void) {
    job_start(work, NULL);
}

static void print_output(const char *line) {
    char name[NAME_ROOM];
    name_output(line, name);
    print("What it prints goes into the file ");
    print(name);
    print("\n");
}

void background_run(const char *line) {
    if (!*line) {
        print("Type background and a program, like: background python log.py diary\n");
        return;
    }
    const char *problem = start(line);
    print(problem ? problem : "It runs without a window. ");
    if (!problem)
        print_output(line);
}

void background_schedule(const char *when, const char *line) {
    struct when w;
    int number;
    if (!*when) {
        list_print(LIST, "RYGAN doesn't start anything by itself yet. To change that, type something like:\n"
                         "schedule hour python log.py diary\n"
                         "In place of hour, there can be 10min, a time like 7:30pm, or start for when RYGAN starts.\n");
        return;
    }
    if (is(when, "remove")) {
        const char *rest = read_number(line, &number), *problem = list_remove(LIST, rest && !*rest ? number : 0);
        print(problem ? problem : "Removed.\n");
        return;
    }
    if (!read_when(when, &w) || !*line) {
        print("Type when, and then the program: schedule hour python log.py diary\n"
              "In place of hour, there can be 10min, a time like 7:30pm, or start for when RYGAN starts.\n");
        return;
    }
    const char *problem = program_is_there(line) ? list_add(LIST, when, line) : NO_PROGRAM;
    if (problem) {
        print(problem);
        return;
    }
    print("From now on, RYGAN starts that by itself. ");
    print_output(line);
    if (!w.at_start)
        clock_print();
}
