// Programs: they run outside the kernel, where they see nothing but their own memory and have to ask RYGAN for the rest.
// Each one has a job and a window of its own. linux.c is about those that weren't made for RYGAN.
#include "limine.h"
#include "linux.h"

#define KEYS           (64 << 10)      // so many can wait for a program, because pasted text comes as keys, too
#define MOST_WIDE      65536           // no picture that one draws can be wider than this, or higher
#define MOST_CLICKS    10              // so many of them count for the files that the browser saves
#define THREAD_ADDRESS 0xc0000100      // one of the processor's special registers
#define YOUR_BROWSER   YOUR_HOME "browser"  // it's only there if you have built all of RYGAN

// The ISO comes with some programs. The Makefile has the list.
__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request programs_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
};

static struct program programs[PROGRAMS + HIDDEN];  // those without a window come last
static volatile uint32_t keys[PROGRAMS][KEYS];
static int last_result;  // of a program that ran in the terminal

// Copies the programs from the ISO to a new disk. After that, their updates come from the store, and removed ones stay away.
void programs_start(const char *only) {
    struct limine_module_response *answer = programs_request.response;
    for (uint64_t i = 0; answer && i < answer->module_count; i++)
        if (!only || same(answer->modules[i]->string, only))
            file_save(answer->modules[i]->string, answer->modules[i]->address, answer->modules[i]->size);
}

const char *program_save(const char *file, const char *data, size_t size) {
    return size > PROGRAM_PAGES * PAGE / 2 ? "That's too big for a program.\n" : file_save(file, data, size);
}

// How many pages of memory it can have. The photos of new phones are big.
size_t program_pages(const struct program *p) {
    return p->is_linux ? (size_t)-1 : p->is_painter || p->opens == PICTURES ? 4 * PROGRAM_PAGES : PROGRAM_PAGES;
}

int program_owns(struct program *p, uint64_t address, size_t bytes) {
    const int before = job_stay(1);
    const int is_its_own = space_ready(p->space, address, bytes, -1);
    job_stay(before);
    return is_its_own;
}

void program_pause(struct program *p) {
    asm volatile("fxsaveq (%0)" : : "r"(p->numbers) : "memory");
    p->kernel_stack = interrupts_swap_stack(0);
    space_use(NULL);
}

void program_go_on(struct program *p) {
    asm volatile("fxrstorq (%0)" : : "r"(p->numbers) : "memory");
    interrupts_swap_stack(p->kernel_stack);
    set_register(THREAD_ADDRESS, p->thread);
    space_use(p->space);
}

static int stops(const struct program *p) {
    const struct program *w = p->window;
    return w->stop || (w->closes_at && ticks > w->closes_at) || (w->is_hidden && w->hidden.end && ticks > w->hidden.end)
        || (w->text == terminal && keyboard_escape);
}

int program_stops(void) {
    return stops(job_program());
}

void program_check(struct program *p) {
    if (stops(p))
        program_end(NULL);
}

uint64_t program_stack_bottom(void) {
    return job_program()->stack_bottom;
}

static void say(struct program *p, const char *text) {
    if (p->is_hidden)
        hidden_write(p, text, strlen(text));
    while (!p->is_hidden && *text)
        print_to(p->text, *text++);
}

void program_title(struct program *p, const char *title, size_t length) {
    length = length < sizeof p->title ? length : sizeof p->title - 1;
    uint64_t flags = interrupts_off();
    memset(p->title, 0, sizeof p->title);
    memcpy(p->title, title, length);
    p->text->changed = 1;
    interrupts_restore(flags);
    print_log(p->title);  // the tests want to know which page or app it is
}

// The browser is too big for the bootloader, so RYGAN only reads it when someone opens it.
const char *program_find_browser(struct program *p) {
    say(p, "Opening the browser...\n");
    return file_of_rygan(IS_YOURS && file_exists(YOUR_BROWSER) ? YOUR_BROWSER : HOME "browser", &p->file, &p->size);
}

// Puts what's in the program's file into its memory. Returns why that doesn't work, or NULL.
static const char *load(struct program *p) {
    if (p->is_standard)
        return linux_load(p, &p->regs);
    if (p->size > PROGRAM_MEMORY + PROGRAM_MEMORY_SIZE - PROGRAM_START)
        return "It's too big.";
    p->space = space_new(program_pages(p));
    if (!p->space || space_map(p->space, PROGRAM_MEMORY, PROGRAM_MEMORY_SIZE, MAY_READ | MAY_WRITE | MAY_RUN, 0, NULL, 0) < 0
        || !program_owns(p, PROGRAM_MEMORY, PROGRAM_MEMORY_SIZE))
        return "There isn't enough memory for it.";
    space_use(p->space);
    memcpy((void *)PROGRAM_START, p->file, p->size);
    p->stack_bottom = PROGRAM_MEMORY;
    regs_start(&p->regs, PROGRAM_START, PROGRAM_START - 8);
    return NULL;
}

// The job of a program, from start to end.
static void work(void) {
    struct program *p = job_program();
    const char *problem = load(p);
    if (p->file)
        memory_give_back(p->file);
    if (!problem) {
        problem = program_enter(&p->regs);
        asm volatile("sti");
    }
    linux_end(p);
    job_stay(0);
    sound_end(p - programs);
    if (p->is_browser || p->is_ai)
        browser_end(p - programs);
    friends_end(p - programs);
    struct space *space = p->space;
    p->space = NULL;
    space_use(NULL);
    space_drop(space);

    if (p->is_browser || p->is_app || (p->drew && p->text == terminal))
        text_clear(p->text);
    if (!problem && (p->is_app || p->is_painter || p->is_linux || (p->is_standard && p->drew && !p->result)))
        p->stop = 1;  // closes its window
    if (!p->stop) {
        if (p->text->column || (p->hidden.size && p->hidden.output[p->hidden.size - 1] != '\n'))
            say(p, "\n");
        if (problem) {
            say(p, p->name);
            say(p, " crashed. ");
            say(p, problem);
            say(p, "\n");
            ai_crash(p->name, problem);
        }
        if (p->text != terminal && !p->is_hidden)
            say(p, "This program has ended. Esc closes its window.\n");
    }
    p->stop |= p->is_painter;
    p->ended = 1;
    job_end();
}

size_t program_words(char *to, const char *typed) {
    size_t length = 0;
    for (; *typed; typed++)
        if (*typed != ' ')
            to[length++] = *typed;
        else if (length && to[length - 1])
            length++;
    return length && to[length - 1] ? length + 1 : length;
}

enum { ORDINARY, THE_BROWSER, THE_COMPILER, THE_LINUX, THE_PAINTER };  // behind these come the kinds of files that someone opens

// Gets everything ready for a program, with a window of its own unless it's the compiler, only reads a picture, or `hidden` says
// what it has instead. Returns why that doesn't work, or NULL.
static const char *prepare(struct program **ready, const char *name, const char words[WORDS_ROOM], uint8_t *file, size_t size,
                           int kind, struct hidden *hidden) {
    static char lock;
    HOLD(lock);  // the terminal and the Apps menu may want to start one at the same time
    int number = hidden ? PROGRAMS : 0;
    const int end = !hidden ? PROGRAMS : PROGRAMS + HIDDEN - !hidden->end;
    while (number < end && programs[number].text)
        number++;
    if (number == end && hidden)
        return "Too many programs are running without a window. Stop one first.\n";
    if (number == end)
        return "Too many programs are running. Close the window of one first.\n";

    struct program *p = *ready = &programs[number];
    const int is_browser = kind == THE_BROWSER || kind == THE_PAINTER;
    static uint32_t dots[CHAR_W * CHAR_H];
    static struct text nowhere = { .at = dots, .width = CHAR_W, .columns = 1, .rows = 1, .scale = 1 };
    *p = (struct program){ .file = file, .size = size, .is_browser = is_browser, .may_use_files = 1, .is_compiler = kind == THE_COMPILER,
                           .is_painter = kind == THE_PAINTER, .opens = kind > THE_PAINTER ? kind - THE_PAINTER : NO_KIND,
                           .is_ai = kind == ORDINARY && !hidden && same(name, AI), .title = "Browser", .result = -1,
                           .is_linux = kind == THE_LINUX, .is_hidden = hidden != NULL };
    p->window = p;
    memcpy(p->name, name, strlen(name));
    if (!is_browser)
        memcpy(p->title, p->name, sizeof p->title);
    memcpy(p->words, words, sizeof p->words);
    p->is_standard = is_browser || p->is_linux || (size > 4 && !memcmp(file, "\x7f" "ELF", 4));
    p->numbers[0] = 0x7f;     // the usual way to calculate: rounding to the nearest number, without interrupting anyone
    p->numbers[1] = 0x03;
    p->numbers[24] = 0x80;
    p->numbers[25] = 0x1f;
    if (hidden) {
        hidden->program = p;
        p->hidden = *hidden;
        p->hidden.text = (struct text){ .columns = 80, .rows = 25, .ink = GREY };
    }
    struct text *text = hidden ? &p->hidden.text : p->is_compiler ? terminal : p->is_painter ? &nowhere
        : is_browser ? desktop_open(number, p->title, 104, 44, 1) : desktop_open(number, p->title, 80, 25, 0);
    if (!text)
        return "There isn't enough memory for its window.\n";
    if (is_browser && text == terminal)
        return "The browser needs the desktop.\n";
    if (p->is_linux && text == terminal)
        return "Linux needs the desktop.\n";
    p->text = text;
    console_start(p);
    return NULL;
}

// Starts a program. The file has to be in a block of memory, which is given back later. Returns why that doesn't work, or NULL.
static const char *start(const char *name, const char words[WORDS_ROOM], uint8_t *file, size_t size, int kind, struct hidden *hidden) {
    struct program *p;
    const char *problem = prepare(&p, name, words, file, size, kind, hidden);
    if (problem)
        return problem;
    if (!hidden)
        keyboard_escape = 0;
    if (!job_start(work, p)) {
        p->stop = p->ended = 1;
        if (p->text == terminal || hidden)
            p->text = NULL;
        return "There isn't enough memory for a program.\n";
    }
    if (p->text == terminal) {  // it's the compiler, or there is no desktop. So the command line has to wait
        while (!p->ended)
            job_sleep(1);
        while (!p->is_compiler && keyboard_read(FOR_TERMINAL))  // these keys were meant for the program
            ;
        last_result = p->result;
        p->text = NULL;
    }
    return NULL;
}

// Starts the program in this file. Returns why that doesn't work, or NULL.
static const char *run_file(const char *file, size_t size, const char *name, const char words[WORDS_ROOM], int kind, struct hidden *hidden) {
    const size_t room = (size + SECTOR - 1) / SECTOR * SECTOR;
    uint8_t *data = memory_take(room);
    const char *problem = data ? file_load(file, data, room, &size) : "There isn't enough memory for a program.\n";
    if (!problem)
        problem = start(name, words, data, size, kind, hidden);
    if (problem && data)
        memory_give_back(data);
    return problem;
}

int program_compiler(const char *file, const char words[WORDS_ROOM]) {
    size_t size;
    file_load(file, NULL, 0, &size);
    last_result = -1;
    const char *problem = run_file(file, size, "compiler", words, THE_COMPILER, NULL);
    print(problem ? problem : "");
    return last_result;
}

// Finds the file of the program with this name. Returns its size, or 0 if there is none.
static size_t find_file(const char *name, char file[NAME_ROOM]) {
    // Names that you type can't have a space in them, so nothing you do with files can touch a program.
    size_t size = 0;
    memset(file, 0, NAME_ROOM);
    if (*name && strlen(name) + sizeof PROGRAM_ENDING <= NAME_ROOM) {
        memcpy(file, name, strlen(name));
        memcpy(file + strlen(name), PROGRAM_ENDING, sizeof PROGRAM_ENDING);
        file_load(file, NULL, 0, &size);
    }
    return size;
}

int program_run(const char *name, const char *typed) {
    char file[NAME_ROOM];
    const size_t size = find_file(name, file);
    if (!size)
        return 0;
    char words[WORDS_ROOM] = "";
    program_words(words, typed);
    const char *problem = run_file(file, size, name, words, ORDINARY, NULL);
    print(problem ? problem : "");
    return problem ? -1 : 1;
}

const char *program_hide(struct hidden *h) {
    char file[NAME_ROOM], words[WORDS_ROOM] = "";
    program_words(words, h->line);
    const char *name = words, *others = words + strlen(words) + 1;
    const size_t size = find_file(name, file);
    if (!size)
        return NO_PROGRAM;
    char rest[WORDS_ROOM] = "";
    memcpy(rest, others, sizeof words - (others - words));
    return run_file(file, size, name, rest, ORDINARY, h);
}

int program_is_there(const char *line) {
    char file[NAME_ROOM], name[NAME_ROOM] = "";
    for (size_t i = 0; line[i] && line[i] != ' ' && i < sizeof name - 1; i++)
        name[i] = line[i];
    return find_file(name, file) != 0;
}

void programs_end(void) {
    int left = 1;
    for (const uint64_t end = ticks + 3 * TICKS_PER_SECOND; left && ticks < end; job_sleep(1)) {
        left = 0;
        for (struct program *p = programs; p < programs + PROGRAMS + HIDDEN; p++)
            if (p->text && (p->is_hidden || (p->is_linux && !p->ended)))
                left = p->stop = 1;
    }
    job_stay(1);
    tree_save();
    job_stay(0);
}

void program_done(struct program *p) {
    if (p->hidden.output)
        memory_give_back(p->hidden.output);
    p->text = NULL;
}

struct program *program_hidden(int number) {
    return programs[PROGRAMS + number].text ? &programs[PROGRAMS + number] : NULL;
}

// Finds out from the end of a file's name whether RYGAN opens it with a program of its own.
static int kind_of(const char *name) {
    static const struct { const char *ending; int kind; } endings[] = {
        { ".mp3", SONGS }, { ".flac", SONGS }, { ".wav", SONGS },
        { ".jpg", PICTURES }, { ".jpeg", PICTURES }, { ".png", PICTURES }, { ".gif", PICTURES }, { ".webp", PICTURES }, { ".bmp", PICTURES },
    };
    const size_t length = strlen(name);
    for (size_t i = 0; i < sizeof endings / sizeof *endings; i++) {
        const size_t size = strlen(endings[i].ending);
        if (length > size && begins(name + length - size, endings[i].ending))
            return endings[i].kind;
    }
    return NO_KIND;
}

int program_open(const char *name) {
    static const char *const names[KINDS] = { [SONGS] = "player", [PICTURES] = "picture" };
    static const char *const files[KINDS][2] = {
        [SONGS] = { HOME "player", YOUR_HOME "player" }, [PICTURES] = { HOME "browser", YOUR_BROWSER },  // it can do that, too
    };
    const int kind = kind_of(name);
    if (!kind)
        return 0;
    char words[WORDS_ROOM] = "";
    memcpy(words, name, strlen(name));  // that's one word, even with a space in it
    uint8_t *data = NULL;
    size_t size;
    const char *problem = !file_exists(name) ? "There is no file with that name. Type files to see them all.\n"
        : file_of_rygan(files[kind][IS_YOURS && file_exists(files[kind][1])], &data, &size);
    if (!problem && (problem = start(names[kind], words, data, size, kind + THE_PAINTER, NULL)))
        memory_give_back(data);
    if (problem)
        print(problem);
    return problem ? -1 : 1;
}

// Gives a program the next file of its kind in the folder, or the one before. From then on, it may use that one.
static int give_next(struct program *p, uint64_t to, int forward) {
    char folder[NAME_ROOM] = "";
    size_t start = strlen(p->words), count, at = 0;
    if (!program_owns(p, to, NAME_ROOM))
        program_end(NOT_ITS_MEMORY);
    struct item *items = p->opens ? memory_take(FILES * sizeof *items) : NULL;
    if (!items)
        return 0;
    while (start && p->words[start - 1] != '/')
        start--;
    memcpy(folder, p->words, start);
    count = folder_list(folder, items);
    while (at < count && !same(items[at].name, p->words + start))
        at++;
    do
        at += forward ? 1 : -1;  // before the first one, that's a huge number
    while (at < count && kind_of(items[at].name) != p->opens);
    const int is_there = at < count && start + strlen(items[at].name) < NAME_ROOM;
    if (is_there) {
        memset(p->words + start, 0, sizeof p->words - start);
        memcpy(p->words + start, items[at].name, strlen(items[at].name));
        memcpy((void *)to, p->words, NAME_ROOM);
    }
    memory_give_back(items);
    return is_there;
}

void programs_print(void) {
    int count = 0;
    for (int i = 0; i < PROGRAMS + HIDDEN; i++) {
        const struct program *p = &programs[i];
        if (!p->text || (p->is_hidden && p->ended))
            continue;
        count++;
        print_wide(p->is_hidden ? p->hidden.line : p->name, 12);
        print(p->is_hidden ? "  no window" : "Alt+");
        if (!p->is_hidden)
            print_number(6 + i);
        print("  ");
        if (!p->ended)
            print_number((p->space ? p->space->pages : 0) * PAGE / 1024);
        print(p->ended ? "has ended\n" : " KB of memory\n");
    }
    if (!count)
        print("No programs are running. To start one, type something like: run snake\n");
}

int program_close_all(const char *name) {
    int count = 0;
    for (int i = 0; i < PROGRAMS + HIDDEN; i++)
        if (programs[i].text && *name && begins(programs[i].name, name) && !programs[i].name[strlen(name)]) {
            program_close(i);
            count++;
        }
    return count;
}

void program_stop(const char *name) {
    print(program_close_all(name) ? "Stopped.\n"
                                  : "There is no program with that name. To see what's running, type: running\n");
}

const char *program_browse(const char *address) {
    char words[WORDS_ROOM] = "";
    program_words(words, address);
    browser_start();
    return start("browser", words, NULL, 0, THE_BROWSER, NULL);  // it gets its file later
}

const char *program_linux(void) {
    const char words[WORDS_ROOM] = "";
    return start("Linux", words, NULL, 0, THE_LINUX, NULL);  // its file is in the Linux folder
}

const char *program_picture(const char *file, uint32_t width, uint32_t height, int *number) {
    char size[24] = "", words[WORDS_ROOM] = "", *at = digits(size + sizeof size - 1, height, 10);
    *--at = ' ';
    program_words(words, digits(at, width, 10));
    struct program *p;
    const char *problem = prepare(&p, "picture", words, NULL, 0, THE_PAINTER, NULL);
    if (problem)
        return problem;
    browser_gets_file(p - programs, file);
    if (job_start(work, p)) {
        *number = p - programs;
        return NULL;
    }
    p->text = NULL;
    return "There isn't enough memory for a program.\n";
}

void program_add_key(struct program *p, uint32_t key) {
    if (p->added - p->taken < KEYS)  // if it hasn't read its keys for a while, new ones get lost
        keys[p - programs][p->added++ % KEYS] = key;
}

// Without this, a page or a program could fill up the disk, or open the Files app again and again.
int program_may_use_file(struct program *p) {
    const int may = p->may_use_files > 0;
    p->may_use_files -= may;
    return may;
}

static void allow_file(struct program *p) {
    p->may_use_files += p->may_use_files < MOST_CLICKS;
}

void program_key(int number, char key) {
    struct program *p = &programs[number];
    const int kind = key & 0x7f;
    if (p->is_browser && !p->ended) {
        allow_file(p);
        p->may_paste |= kind == KEY_PASTE;
        if (key == kind || kind < ' ' || (kind >= 'a' && kind <= 'z'))
            program_add_key(p, (uint8_t)key);
        return;
    }
    if (key == (char)('\t' | KEY_SHIFT))
        return;
    if (p->ended)
        p->stop |= kind == KEY_ESCAPE || kind == '\n';
    else if (p->is_game)
        program_add_key(p, kind);
    else if (p->is_standard)
        console_key(p, key);
    else if (kind == KEY_ESCAPE)
        p->stop = 1;
    else if (kind == KEY_PASTE)
        for (size_t i = 0; i < clipboard_length; i++)
            program_add_key(p, (uint8_t)clipboard[i]);
    else {
        allow_file(p);
        program_add_key(p, kind);
    }
}

void program_point(int number, int key, uint32_t x, uint32_t y) {
    struct program *p = &programs[number];
    if (!p->is_browser && (!p->is_app || key == KEY_MOVE || key == KEY_LET_GO))
        return;
    if (key == KEY_CLICK)
        allow_file(p);
    uint64_t flags = interrupts_off();
    if ((key == KEY_MOVE || key == KEY_DRAG) && p->added != p->taken && (uint8_t)keys[number][(p->added - 1) % KEYS] == key)
        p->added--;  // it's too busy to look at every place that the mouse comes by, so the last one will do
    program_add_key(p, key | x << 8 | y << 20);
    interrupts_restore(flags);
}

int program_is_browser(int number) {
    return programs[number].is_browser && !programs[number].is_painter && !programs[number].ended;
}

int program_wants_all(int number) {
    return programs[number].is_standard && !programs[number].ended;
}

int program_has_key(struct program *p) {
    for (char key; p->text == terminal && (key = keyboard_read(FOR_TERMINAL));)  // there is no desktop that passes them on
        program_key(p - programs, key);
    return p->added != p->taken;
}

uint32_t program_read_key(struct program *p) {
    return program_has_key(p) ? keys[p - programs][p->taken++ % KEYS] : 0;
}

void program_close(int number) {
    struct program *p = &programs[number];
    if (p->ended || !process_close(p))
        p->stop = 1;
}

int program_is_over(int number) {
    return programs[number].ended && programs[number].stop;
}

void program_forget(int number) {
    programs[number].text = NULL;
}

// Does what a program asked for. What it asks for may be nonsense, but it mustn't get at anything that isn't its own.
uint64_t program_asks(uint64_t a, uint64_t b, uint64_t c, uint64_t what, uint64_t d) {
    struct program *p = job_program();
    uint64_t answer = 0;
    switch (what) {
    case ASK_END:
        p->result = 0;
        program_end(NULL);
    case ASK_PRINT:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        if (p->is_hidden)
            hidden_write(p, (const char *)a, b);
        for (uint64_t i = 0; !p->is_hidden && i < b && !stops(p); i++)
            print_to(p->text, ((const char *)a)[i]);
        break;
    case ASK_PUT:
        p->drew = 1;
        if (!p->is_hidden)
            text_put(p->text, a, b, c, d);
        break;
    case ASK_CLEAR:
        if (!p->is_hidden)
            text_clear(p->text);
        break;
    case ASK_COLUMNS:
        answer = p->text->columns;
        break;
    case ASK_ROWS:
        answer = p->text->rows;
        break;
    case ASK_KEY:
        p->sees_keys = 1;
        answer = program_read_key(p);
        p->stop |= answer == KEY_ESCAPE && !p->is_browser && !p->is_game;  // it ends programs that are made for RYGAN
        break;
    case ASK_SLEEP:
        for (uint64_t end = ticks + a; ticks < end && !stops(p);)
            job_sleep(1);
        break;
    case ASK_TICKS:
        answer = ticks;
        break;
    case ASK_WINDOW:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        if (p->is_browser || p->is_hidden || p->text == terminal)  // the browser's window can fill the screen, so that needs its own size
            break;
        p->is_app = 1;
        program_title(p, (const char *)a, b);
        desktop_size(p - programs, c, d);
        break;
    case ASK_WRITE:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        p->drew = 1;
        if (!p->is_hidden)
            text_write(p->text, (uint32_t)c, c >> 32, (const char *)a, b, (uint32_t)d, d >> 32);
        break;
    case ASK_DOTS: {
        const uint64_t wide = (uint32_t)b, high = b >> 32;
        if (wide > MOST_WIDE || high > MOST_WIDE || !program_owns(p, a, wide * high * sizeof(uint32_t)))
            program_end(NOT_ITS_MEMORY);
        p->drew = 1;
        if (!p->is_hidden)
            text_dots(p->text, (int32_t)c, (int32_t)(c >> 32), (const uint32_t *)a, wide, high);
        break;
    }
    case ASK_HELD:
        p->is_game = 1;
        answer = keyboard_held(a);
        answer = answer && desktop_is_front(p - programs);
        break;
    case ASK_SOUND:
        if (b > SOUND_ROOM || !program_owns(p, a, b * 2 * sizeof(int16_t)))
            program_end(NOT_ITS_MEMORY);
        answer = sound_play(p - programs, (const int16_t *)a, b);
        break;
    case ASK_NEXT:
        answer = give_next(p, a, b != 0);
        break;
    case ASK_WAITING:
        answer = sound_waiting(p - programs);
        break;
    case ASK_RYGANS: case ASK_TELL: case ASK_HEAR: case ASK_OFFER: case ASK_TAKE:
        answer = friends_asks(p, p - programs, what, a, b, c);
        break;
    case ASK_WORDS:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        for (const char *word = p->words; b && answer < b - 1 && *word; word += strlen(word) + 1) {
            for (size_t i = 0; word[i] && answer < b - 1; i++)
                ((char *)a)[answer++] = word[i];
            if (word[strlen(word) + 1] && answer < b - 1)
                ((char *)a)[answer++] = ' ';
        }
        if (b)
            ((char *)a)[answer] = 0;
        break;
    default:
        if (p->is_ai) {
            answer = ai_asks(p, p - programs, what, a, b, c);
            break;
        }
        if (!p->is_browser)
            program_end(UNKNOWN_WISH);
        answer = browser_asks(p, p - programs, what, a, b, c);
    }
    program_check(p);
    return answer;
}
