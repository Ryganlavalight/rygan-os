// Standard programs: most open-source programs for the command line only need a C library, and that only needs a system that
// answers like Linux does. This gives the answers for the questions that musl, a small C library, asks for them. So programs
// that were built with it, for example with `musl-gcc -static`, run without any change. A program only gets at the files that
// you name, behind its own name or when it asks you for one. console.c has what they can do with their window.
// shortcut: no folders, no threads, no programs that start others, add what's missing when a program needs it
#include "program.h"

#define STACK_SIZE    (1 << 20)
#define SAVES         "saves/"
#define BROWSER_STACK (8 << 20)  // scripts of websites call each other very deeply
#define EIO          -5             // these are Linux's numbers for what can go wrong
#define EBADF        -9
#define ENOMEM       -12
#define EACCES       -13
#define EFAULT       -14
#define EEXIST       -17
#define EINVAL       -22
#define EMFILE       -24
#define ENOTTY       -25
#define ESPIPE       -29
#define ENOENT       -2
#define ENOSYS       -38
#define FOREVER      ((uint64_t)-1)

enum { TO_WRITE = 1, TO_READ_AND_WRITE = 2, CREATE = 0100, MUST_BE_NEW = 0200, EMPTY = 01000, APPEND = 02000, NO_WAIT = 04000 };  // to
                                    // open a file
enum { IS_WINDOW = 020620, IS_FOLDER = 040755, IS_FILE = 0100644 };

// What's at the start of a program's file. There is more, but it doesn't matter here.
struct elf {
    uint8_t magic[4], bits, order, unused[10];
    uint16_t type, processor;
    uint32_t version;
    uint64_t entry, parts_at, unused_too;
    uint32_t flags;
    uint16_t header_size, part_size, parts;
};
struct part {
    uint32_t type, flags;
    uint64_t at, address, unused, size, memory_size, align;
};
enum { TO_LOAD = 1, FIXED_PLACE = 2, X86_64 = 62 };

const char *linux_load(struct program *p, uint64_t *code, uint64_t *stack) {
    static const char broken[] = "Its file is damaged, or not for RYGAN. It has to be a static program for 64-bit x86.";
    static const char too_little[] = "There isn't enough memory for it.";
    const struct elf *elf = (const struct elf *)p->file;
    if (p->size < sizeof *elf || elf->bits != 2 || elf->type != FIXED_PLACE || elf->processor != X86_64
        || elf->part_size != sizeof(struct part) || elf->parts_at > p->size || elf->parts_at % 8
        || elf->parts > (p->size - elf->parts_at) / sizeof(struct part) || elf->entry >= PROGRAM_TOP)
        return broken;
    const struct part *parts = (const struct part *)(p->file + elf->parts_at);
    uint64_t parts_address = 0;
    for (const struct part *part = parts; part < parts + elf->parts; part++) {
        if (part->type != TO_LOAD)
            continue;
        if (part->at > p->size || part->size > p->size - part->at || part->size > part->memory_size
            || part->address >= MAP_START || part->memory_size > MAP_START - part->address)
            return broken;
        if (!program_map(p, part->address, part->memory_size))
            return part->address < PAGE ? broken : too_little;
        memcpy((void *)part->address, p->file + part->at, part->size);
        if (elf->parts_at >= part->at && elf->parts_at < part->at + part->size)
            parts_address = part->address + elf->parts_at - part->at;
        uint64_t end = (part->address + part->memory_size + PAGE - 1) / PAGE * PAGE;
        p->heap_start = end > p->heap_start ? end : p->heap_start;
    }
    p->heap_end = p->heap_start;
    p->map_next = MAP_START;
    for (int i = 0; i < 3; i++)  // its window: 0 is for reading, 1 for writing and 2 for messages
        p->open[i] = p->files;
    p->files->numbers = 4;       // one more than that, so it always stays the window
    const uint64_t stack_size = p->is_browser ? BROWSER_STACK : STACK_SIZE;
    p->stack_bottom = PROGRAM_TOP - stack_size;
    if (!program_map(p, p->stack_bottom, stack_size))
        return too_little;

    // At the top of the stack, the C library finds the words you typed and some settings: the time zone, what kind of console
    // the window is, and where your files are. Below that is a list of where they are.
    static const char console[] = "TERM=linux", home[] = "HOME=/";
    char *text = (char *)PROGRAM_TOP - sizeof p->name - sizeof p->words, *word = text + strlen(p->name) + 1;
    char *settings = text - sizeof console - sizeof home, *zone = settings - CLOCK_SETTING;
    memcpy(settings, console, sizeof console);
    memcpy(settings + sizeof console, home, sizeof home);
    clock_setting(zone, p->is_browser);
    memcpy(text, p->name, strlen(p->name));
    memcpy(word, p->words, sizeof p->words);
    uint64_t *random = (uint64_t *)((uint64_t)zone / 16 * 16) - 2, places[1 + WORDS_ROOM / 2], count = 0;
    random[0] = cycles() * 0x9e3779b97f4a7c15;
    random[1] = random[0] ^ ticks;
    places[count++] = (uint64_t)text;
    for (; *word; word += strlen(word) + 1)
        places[count++] = (uint64_t)word;
    const uint64_t facts[] = { 0, (uint64_t)zone, (uint64_t)settings, (uint64_t)settings + sizeof console, 0,  // the words end with a 0
        3, parts_address, 4, sizeof(struct part), 5, elf->parts, 6, PAGE, 25, (uint64_t)random, 0, 0 };
    uint64_t *list = random - (1 + count + sizeof facts / 8);
    list = (uint64_t *)((uint64_t)list / 16 * 16);
    list[0] = count;
    memcpy(list + 1, places, count * 8);
    memcpy(list + 1 + count, facts, sizeof facts);
    *code = elf->entry;
    *stack = (uint64_t)list;
    return NULL;
}

static struct open_file *file_of(struct program *p, uint64_t number) {
    return number < PROGRAM_FILES ? p->open[number] : NULL;
}

// Copies a name out of the program's memory. Returns 0 if it's not in there, or too long for a file. All files are in the
// folder / for the program, and that one has an empty name here.
static int copy_name(struct program *p, char to[NAME_ROOM], uint64_t from) {
    for (;; from++) {
        const char *at = (const char *)from;
        if (!program_owns(p, from, 1) || (*at != '/' && (*at != '.' || !program_owns(p, from + 1, 1) || (at[1] && at[1] != '/'))))
            break;
    }
    for (size_t i = 0; i < NAME_ROOM; i++) {
        if (!program_owns(p, from + i, 1))
            return 0;
        to[i] = ((const char *)from)[i];
        if (!to[i]) {
            shorten(to);
            return 1;
        }
    }
    return 0;
}

// Whether you typed this file's name: behind the program's own, or as the last thing in its window. That may also be a new end
// for a name that it knows already. Each program also has a folder of its own, like saves/doom/, for what it wants to keep.
static int may_use(struct program *p, const char *name) {
    if (p->is_browser)  // what you type there are addresses, and web pages can be nasty
        return 0;
    if (starts(name, SAVES) && starts(name + sizeof SAVES - 1, p->name) && name[sizeof SAVES - 1 + strlen(p->name)] == '/')
        return 1;
    const char *typed = p->console.entered;
    const size_t length = strlen(name), cut = p->console.entered_cut;
    int is_known = length && ends_with(typed, name);
    char *word = p->words;
    for (; *word; word += strlen(word) + 1) {
        const size_t size = strlen(word), kept = size > cut ? size - cut : 0;
        if (same(word, name))
            return 1;
        is_known |= length && kept <= length && !memcmp(word, name, kept) && same(typed, name + kept);
    }
    if (is_known && length + 2 <= (size_t)(p->words + WORDS_ROOM - word))
        memcpy(word, name, length);  // from now on, that one is known, too. Behind it are only zeros
    return is_known;
}

static int64_t open(struct program *p, uint64_t from, int how) {
    char name[NAME_ROOM];
    struct open_file *file = p->files;
    int number = 0;
    if (!copy_name(p, name, from))
        return ENOENT;
    const int is_noise = starts(name, "dev/random") || starts(name, "dev/urandom");  // not a real file
    if (is_noise)
        how = 0;
    int exists = is_noise || file_exists(name), will_write = how & 3;
    if (!is_noise && !may_use(p, name) && !(p->is_compiler && (!will_write || compiler_may_write(name))))
        return exists ? EACCES : ENOENT;
    if (!exists && !(how & CREATE))
        return ENOENT;
    if (exists && how & CREATE && how & MUST_BE_NEW)
        return EEXIST;
    while (number < PROGRAM_FILES && p->open[number])
        number++;
    if (number == PROGRAM_FILES)
        return EMFILE;
    while (file->numbers)  // there are enough, because each of them has a number
        file++;
    size_t size = 0;
    if (is_noise)
        size = PAGE;
    else if (!(how & EMPTY))
        file_load(name, NULL, 0, &size);
    size_t room = (size / PAGE + 1) * PAGE;
    if (memory_left < room + (32 << 20))
        return ENOMEM;
    uint8_t *data = memory_take(room);
    if (!data)
        return ENOMEM;
    if (is_noise) {
        secure_fill(data, size);
    } else if (size && file_load(name, data, room, &size)) {
        memory_give_back(data);
        return EIO;
    }
    *file = (struct open_file){ .numbers = 1, .data = data, .size = size, .room = room, .may_write = will_write,
                                .appends = how & APPEND, .changed = !exists || how & EMPTY };
    memcpy(file->name, name, sizeof name);
    p->open[number] = file;
    return number;
}

// Says what something is and how big, the way that the C library expects it.
static int64_t describe(struct program *p, uint64_t to, uint64_t kind, uint64_t size) {
    const uint64_t facts[18] = { [2] = 1, [3] = kind, [6] = size, [7] = PAGE, [8] = (size + SECTOR - 1) / SECTOR };
    if (!program_owns(p, to, sizeof facts))
        return EFAULT;
    memcpy((void *)to, facts, sizeof facts);
    return 0;
}

static int64_t look_at(struct program *p, uint64_t from, uint64_t to) {
    char name[NAME_ROOM];
    size_t size;
    if (!copy_name(p, name, from))
        return ENOENT;
    if (!*name)
        return describe(p, to, IS_FOLDER, 0);
    if (!file_exists(name))
        return ENOENT;
    file_load(name, NULL, 0, &size);
    return may_use(p, name) || p->is_compiler ? describe(p, to, IS_FILE, size) : EACCES;
}

static int64_t look_at_open(struct program *p, uint64_t number, uint64_t to) {
    const struct open_file *file = file_of(p, number);
    return !file ? EBADF : file == p->files ? describe(p, to, IS_WINDOW, 0) : describe(p, to, IS_FILE, file->size);
}

// Brings what a program has written into a file to the disk.
static int64_t save(struct open_file *file) {
    const char *(*how)(const char *, const char *, size_t) = starts(file->name, OWN) ? file_build : file_save;
    if (file->changed && how(file->name, (const char *)file->data, file->size))
        return EIO;
    file->changed = 0;
    return 0;
}

static int64_t close(struct program *p, uint64_t number) {
    struct open_file *file = file_of(p, number);
    if (!file)
        return EBADF;
    p->open[number] = NULL;
    if (--file->numbers)
        return 0;
    const int64_t answer = save(file);
    memory_give_back(file->data);
    return answer;
}

void linux_end(struct program *p) {
    for (int i = 0; i < PROGRAM_FILES; i++) {
        if (p->is_compiler && p->open[i])  // it closes what's done, so you have stopped it while it was writing this. The old one
            p->open[i]->changed = 0;       // stays
        close(p, i);
    }
    if (p->is_standard)
        console_end(p);
}

// Lets another number stand for the same file.
static int64_t copy_number(struct program *p, uint64_t from, uint64_t to) {
    struct open_file *file = file_of(p, from);
    if (!file || to >= PROGRAM_FILES)
        return EBADF;
    file->numbers++;
    close(p, to);
    p->open[to] = file;
    return to;
}

static int64_t read(struct program *p, uint64_t number, uint64_t to, size_t size) {
    struct open_file *file = file_of(p, number);
    if (!program_owns(p, to, size))
        return EFAULT;
    if (!file)
        return EBADF;
    if (file == p->files && p->is_hidden)
        return hidden_read(p, (uint8_t *)to, size);
    if (file == p->files)
        return size ? console_read(p, (uint8_t *)to, size, !file->never_waits) : 0;
    size_t left = file->at < file->size ? file->size - file->at : 0;
    size = size < left ? size : left;
    memcpy((void *)to, file->data + file->at, size);
    file->at += size;
    return size;
}

// Makes sure that there is room for so many bytes.
static int64_t make_room(struct open_file *file, size_t size) {
    size_t room = file->room;
    if (size > (uint64_t)disk_sectors * SECTOR)
        return ENOMEM;
    while (room < size)
        room *= 2;
    if (room == file->room)
        return 0;
    uint8_t *bigger = memory_left > room + (32 << 20) ? memory_take(room) : NULL;
    if (!bigger)
        return ENOMEM;
    memcpy(bigger, file->data, file->size);
    memory_give_back(file->data);
    file->data = bigger;
    file->room = room;
    return 0;
}

static int64_t write(struct program *p, uint64_t number, uint64_t from, size_t size) {
    struct open_file *file = file_of(p, number);
    if (!program_owns(p, from, size))
        return EFAULT;
    if (file && file == p->files && p->is_hidden)
        return hidden_write(p, (const char *)from, size);
    if (file && file == p->files) {
        for (size_t i = 0; i < size; i++) {
            if (!p->is_compiler || !compiler_is_quiet)
                console_print(p, ((const char *)from)[i]);
            if (p->is_compiler)
                compiler_says(((const char *)from)[i]);
            program_check(p);
        }
        return size;
    }
    if (!file || !file->may_write)
        return EBADF;
    if (file->appends)
        file->at = file->size;
    const size_t end = file->at + size;
    if (end < size || make_room(file, end))
        return ENOMEM;
    memcpy(file->data + file->at, (const void *)from, size);
    file->at = end;
    file->size = end > file->size ? end : file->size;
    file->changed = 1;
    return size;
}

// Makes a file this long. What's behind that is gone, and new parts are empty.
static int64_t set_size(struct program *p, uint64_t number, size_t size) {
    struct open_file *file = file_of(p, number);
    if (!file || !file->may_write)
        return EINVAL;
    if (make_room(file, size))
        return ENOMEM;
    memset(file->data + size, 0, size < file->size ? file->size - size : 0);
    file->size = size;
    file->changed = 1;
    return 0;
}

// Reads or writes several pieces after each other.
static int64_t many(struct program *p, int64_t (*one)(struct program *, uint64_t, uint64_t, size_t), uint64_t number,
                    uint64_t list, uint64_t count) {
    int64_t all = 0;
    if (count > 1024 || !program_owns(p, list, count * 16))
        return EINVAL;
    for (const uint64_t *piece = (const uint64_t *)list; count--; piece += 2) {
        if (!piece[1])
            continue;
        int64_t size = one(p, number, piece[0], piece[1]);
        if (size < 0)
            return all ? all : size;
        all += size;
        if ((uint64_t)size < piece[1])
            break;
    }
    return all;
}

static int64_t seek(struct open_file *file, int64_t to, uint64_t from) {
    if (!file || !file->data)  // a window doesn't have places
        return ESPIPE;
    to += from == 1 ? (int64_t)file->at : from == 2 ? (int64_t)file->size : 0;
    if (from > 2 || to < 0 || to > (int64_t)1 << 40)
        return EINVAL;
    file->at = to;
    return to;
}

static int64_t map(struct program *p, uint64_t address, size_t size, uint64_t flags) {
    enum { AT_THIS_PLACE = 0x10, WITHOUT_FILE = 0x20 };
    if (!size || size > PROGRAM_TOP || !(flags & WITHOUT_FILE))
        return EINVAL;
    size = (size + PAGE - 1) / PAGE * PAGE;
    if (!(flags & AT_THIS_PLACE)) {
        address = p->map_next;
        p->map_next += size + PAGE;  // these addresses never get used again. There are enough
    } else {
        program_unmap(p, address, size);
    }
    if (address % PAGE || address + size > p->stack_bottom || !program_map(p, address, size)) {
        program_unmap(p, address, size);
        return ENOMEM;
    }
    return address;
}

static uint64_t move_heap(struct program *p, uint64_t end) {
    if (end < p->heap_start || end > MAP_START)
        return p->heap_end;
    uint64_t old = (p->heap_end + PAGE - 1) / PAGE * PAGE, new = (end + PAGE - 1) / PAGE * PAGE;
    if (new > old && !program_map(p, old, new - old)) {
        program_unmap(p, old, new - old);
        return p->heap_end;
    }
    if (new < old)
        program_unmap(p, new, old - new);
    return p->heap_end = end;
}

// The time as seconds and billionths of a second.
static int64_t tell_time(struct program *p, int since_start, uint64_t to, int per_second) {
    if (!program_owns(p, to, 16))
        return EFAULT;
    uint64_t *time = (uint64_t *)to;
    time[0] = since_start ? ticks / TICKS_PER_SECOND : clock_now();
    time[1] = since_start ? ticks % TICKS_PER_SECOND * (per_second / TICKS_PER_SECOND) : 0;
    return 0;
}

static int64_t wait_until(struct program *p, uint64_t end) {
    for (; ticks < end; program_check(p))
        job_sleep(1);
    return 0;
}

static int64_t wait(struct program *p, uint64_t from, uint32_t per_second) {
    if (!program_owns(p, from, 16))
        return EFAULT;
    const uint64_t *time = (const uint64_t *)from;
    const uint32_t per_tick = per_second / TICKS_PER_SECOND;
    if (time[0] >> 32 || time[1] >= per_second)
        return EINVAL;
    return wait_until(p, ticks + time[0] * TICKS_PER_SECOND + (time[1] + per_tick - 1) / per_tick);
}

// Waits until the program can go on with one of these files, and returns how many there are. Only keys make it wait.
static int64_t wait_for_files(struct program *p, uint64_t list, uint64_t count, uint64_t end) {
    enum { TO_READ = 1, TO_WRITE_TO = 4, UNKNOWN = 0x20 };
    struct { int number; int16_t wants, has; } *file = (void *)list;
    if (count > PROGRAM_FILES || (count && !program_owns(p, list, count * sizeof *file)))
        return EINVAL;
    for (;; job_sleep(1)) {
        int64_t ready = 0;
        program_check(p);
        for (uint64_t i = 0; i < count; i++) {
            const struct open_file *f = file_of(p, file[i].number);
            file[i].has = file[i].number < 0 ? 0 : !f ? UNKNOWN
                : file[i].wants & (TO_WRITE_TO | (f != p->files || p->is_hidden || console_has_keys(p) ? TO_READ : 0));
            ready += file[i].has != 0;
        }
        if (ready || ticks >= end)
            return ready;
    }
}

static int64_t tell_folder(struct program *p, uint64_t to, size_t room) {
    if (!program_owns(p, to, 2) || room < 2)
        return EFAULT;
    memcpy((void *)to, "/", 2);
    return 2;
}

static int64_t rename(struct program *p, uint64_t from, uint64_t to) {
    char old[NAME_ROOM], new[NAME_ROOM];
    if (!copy_name(p, old, from) || !copy_name(p, new, to))
        return ENOENT;
    return !may_use(p, old) || !may_use(p, new) ? EACCES : file_move(old, new, 0) ? ENOENT : 0;
}

static int64_t delete(struct program *p, uint64_t from) {
    char name[NAME_ROOM];
    if (!copy_name(p, name, from) || !file_exists(name))
        return ENOENT;
    return !may_use(p, name) ? EACCES : file_delete(name, 0) ? EIO : 0;
}

static int64_t fill_with_noise(struct program *p, uint64_t to, size_t size) {
    if (!program_owns(p, to, size))
        return EFAULT;
    secure_fill((uint8_t *)to, size);
    return size;
}

// The only setting of a file that matters is whether reading waits for keys.
static int64_t change_file(struct program *p, uint64_t number, uint64_t what, uint64_t to) {
    enum { COPY_NUMBER = 0, TELL = 3, CHANGE = 4, COPY_NUMBER_TOO = 1030 };
    struct open_file *file = file_of(p, number);
    if (!file)
        return EBADF;
    if (what == COPY_NUMBER || what == COPY_NUMBER_TOO)
        return EINVAL;
    if (what == CHANGE)
        file->never_waits = to & NO_WAIT;
    return what == TELL ? TO_READ_AND_WRITE | file->never_waits : 0;
}

static int64_t may_open(struct program *p, uint64_t from) {
    char name[NAME_ROOM];
    return !copy_name(p, name, from) || (*name && !file_exists(name)) ? ENOENT : !*name || may_use(p, name) ? 0 : EACCES;
}

// Nobody sends a program signals, so they're all as they were at the start.
static int64_t tell_signal(struct program *p, uint64_t to) {
    if (to && !program_owns(p, to, 32))
        return EFAULT;
    if (to)
        memset((void *)to, 0, 32);
    return 0;
}

// The numbers are Linux's.
int64_t linux_asks(const uint64_t with[6], uint64_t what) {
    struct program *p = job_program();
    const uint64_t a = with[5], b = with[4], c = with[3], d = with[2], e = with[1];
    int64_t answer = ENOSYS;
    program_check(p);
    switch (what) {
    case 0: answer = read(p, a, b, c); break;
    case 1: answer = write(p, a, b, c); break;
    case 2: answer = open(p, a, b); break;
    case 3: answer = close(p, a); break;
    case 4: case 6: answer = look_at(p, a, b); break;
    case 5: answer = look_at_open(p, a, b); break;
    case 7:
        answer = wait_for_files(p, a, b, (int)c < 0 ? FOREVER : ticks + ((c & 0x7fffffff) * TICKS_PER_SECOND + 999) / 1000);
        break;
    case 8: answer = seek(file_of(p, a), b, c); break;
    case 9: answer = map(p, a, b, d); break;
    case 11: program_unmap(p, a, b); answer = 0; break;
    case 12: answer = move_heap(p, a); break;
    case 13: answer = tell_signal(p, c); break;
    case 16: answer = file_of(p, a) == p->files && (a || !p->is_hidden) ? console_asks(p, b, c) : ENOTTY; break;
    case 19: answer = many(p, read, a, b, c); break;
    case 20: answer = many(p, write, a, b, c); break;
    case 21: answer = may_open(p, a); break;
    case 23:  // waits for files, too. Without any, that's just a pause
        if (!a && e)
            answer = wait(p, e, 1000000);
        break;
    case 24: job_sleep(0); answer = 0; break;
    case 33: answer = copy_number(p, a, b); break;
    case 35: answer = wait(p, a, 1000000000); break;
    case 60: case 231:
        p->result = a & 0xff;
        program_end(NULL);
    case 72: answer = change_file(p, a, b, c); break;
    case 74: answer = file_of(p, a) ? save(file_of(p, a)) : EBADF; break;
    case 77: answer = set_size(p, a, b); break;
    case 79: answer = tell_folder(p, a, b); break;
    case 82: answer = rename(p, a, b); break;
    case 87: answer = delete(p, a); break;
    case 89: answer = EINVAL; break;  // there are no links to other files
    case 96: answer = tell_time(p, 0, a, 1000000); break;
    case 158:  // where the C library keeps what belongs to a thread
        if (a != 0x1002 || b >= PROGRAM_TOP) {
            answer = EINVAL;
            break;
        }
        p->thread = b;
        set_register(0xc0000100, b);
        answer = 0;
        break;
    case 200: case 234: program_end("It noticed that something went wrong, and gave up.");
    case 228: answer = tell_time(p, a != 0, b, 1000000000); break;
    case 230: answer = b ? EINVAL : wait(p, c, 1000000000); break;
    case 257: answer = open(p, b, c); break;
    case 262: answer = look_at(p, b, c); break;
    case 271:
        if (!c)
            answer = wait_for_files(p, a, b, FOREVER);
        break;
    case 318: answer = fill_with_noise(p, a, b); break;
    case 10: case 14: case 95:  // protecting memory, holding back signals, and who may use new files: it's fine to ignore these
    case 102: case 104: case 107: case 108:  // the numbers of whoever started it
        answer = 0;
        break;
    case 39: case 186: case 218:  // the numbers of the program and its thread
        answer = 1;
        break;
    }
    return answer;
}
