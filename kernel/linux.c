// Standard programs: most open-source programs for the command line only need a C library, and that only needs a system that
// answers like Linux does. This gives the answers for the questions that musl, a small C library, asks for them. So programs
// that were built with it, for example with `musl-gcc -static`, run without any change. A program only gets at the files that
// you name behind its own name.
// shortcut: no folders, no threads, no programs that start others, add what's missing when a program needs it
#include "program.h"

#define STACK_SIZE   (1 << 20)
#define BROWSER_STACK (8 << 20)  // scripts of websites call each other very deeply
#define FIRST_FILE   3              // 0 is the keyboard, 1 and 2 are the window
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

enum { TO_WRITE = 1, TO_READ_AND_WRITE = 2, CREATE = 0100, MUST_BE_NEW = 0200, EMPTY = 01000, APPEND = 02000 };  // to open a file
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
    const uint64_t stack_size = p->is_browser ? BROWSER_STACK : STACK_SIZE;
    p->stack_bottom = PROGRAM_TOP - stack_size;
    if (!program_map(p, p->stack_bottom, stack_size))
        return too_little;

    // At the top of the stack, the C library finds the words you typed and the time zone, and below that a list of where
    // they are.
    char *text = (char *)PROGRAM_TOP - sizeof p->name - sizeof p->words, *word = text + strlen(p->name) + 1;
    char *zone = text - CLOCK_SETTING;
    clock_setting(zone, p->is_browser);
    memcpy(text, p->name, strlen(p->name));
    memcpy(word, p->words, sizeof p->words);
    uint64_t *random = (uint64_t *)((uint64_t)zone / 16 * 16) - 2, places[1 + WORDS_ROOM / 2], count = 0;
    random[0] = cycles() * 0x9e3779b97f4a7c15;
    random[1] = random[0] ^ ticks;
    places[count++] = (uint64_t)text;
    for (; *word; word += strlen(word) + 1)
        places[count++] = (uint64_t)word;
    const uint64_t facts[] = { 0, (uint64_t)zone, 0,  // the end of the words, and the only setting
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

// Terminals understand codes that start with Esc and [, then have numbers, and end with a letter. These are the usual ones:
// J clears the window, H moves the cursor and m sets the colour.
static void end_code(struct program *p, char letter) {
    static const uint32_t colors[] = { DARK, RED, LIT, YELLOW, BLUE, PURPLE, CYAN, GREY };
    struct text *text = p->text;
    int a = p->code[0], b = p->code[1];
    if (letter == 'J' && a == 2) {
        text_clear(text);
    } else if (letter == 'H') {
        size_t row = a > 0 ? a - 1 : 0, column = b > 0 ? b - 1 : 0;
        row = row < text->rows ? row : text->rows - 1;
        column = column < text->columns ? column : text->columns - 1;
        text_move(text, (int)(row * text->columns + column) - (int)(text->row * text->columns + text->column));
    } else if (letter == 'm') {
        for (int i = 0; i <= p->codes && i < 2; i++) {
            int code = p->code[i];
            if (!code || code == 39)
                text->ink = GREY;
            if (code >= 30 && code < 38)
                text->ink = colors[code - 30];
            if (code >= 90 && code < 98)
                text->ink = code == 97 ? WHITE : colors[code - 90];
        }
    }
}

static void print_out(struct program *p, char c) {
    enum { TEXT, AFTER_ESCAPE, IN_CODE };
    if (p->code_state == AFTER_ESCAPE) {
        p->code_state = c == '[' ? IN_CODE : TEXT;
        p->code[0] = p->code[1] = p->codes = 0;
    } else if (p->code_state == IN_CODE) {
        if (c >= '0' && c <= '9') {
            if (p->codes < 2 && p->code[p->codes] < 1000)
                p->code[p->codes] = p->code[p->codes] * 10 + c - '0';
        } else if (c == ';') {
            p->codes++;
        } else if (c >= '@') {
            end_code(p, c);
            p->code_state = TEXT;
        }
    } else if (c == '\x1b') {
        p->code_state = AFTER_ESCAPE;
    } else if (c == '\b') {
        if (p->text->column)
            text_move(p->text, -1);
    } else if (c != '\a') {
        print_to(p->text, c);
    }
}

// Lets you type a line, and gives the program as much of it as it wants.
static int64_t read_line(struct program *p, char *to, size_t room) {
    if (p->line_at == p->line_length) {
        p->line_at = p->line_length = 0;
        for (uint8_t key = 0; key != '\n'; program_check(p)) {
            key = program_read_key(p);
            if (!key) {
                job_sleep(1);
            } else if (key == '\b' && p->line_length) {
                p->line_length--;
                text_move(p->text, -1);
                text_put(p->text, p->text->column, p->text->row, ' ', GREY);
            } else if (key == '\n' || (key >= ' ' && p->line_length < sizeof p->line - 1)) {
                p->line[p->line_length++] = key;
                print_to(p->text, key);
            }
        }
    }
    size_t left = p->line_length - p->line_at, size = left < room ? left : room;
    memcpy(to, p->line + p->line_at, size);
    p->line_at += size;
    return size;
}

static struct open_file *file_of(struct program *p, uint64_t number) {
    number -= FIRST_FILE;
    return number < PROGRAM_FILES && *p->files[number].name ? &p->files[number] : NULL;
}

// Copies a name out of the program's memory. Returns 0 if it's not in there, or too long for a file. All files are in the
// folder / for the program, and that one has an empty name here.
static int copy_name(struct program *p, char to[NAME_ROOM], uint64_t from) {
    while (program_owns(p, from, 1) && *(const char *)from == '/')
        from++;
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

// Whether you typed this file's name behind the program's own.
static int may_use(struct program *p, const char *name) {
    if (p->is_browser)  // what you type there are addresses, and web pages can be nasty
        return 0;
    for (const char *word = p->words; *word; word += strlen(word) + 1)
        if (strlen(word) == strlen(name) && !memcmp(word, name, strlen(name)))
            return 1;
    return 0;
}

// shortcut: fine for games, but not for secrets
static void make_noise(uint8_t *to, size_t size) {
    static uint64_t random;
    while (size--) {
        random = (random ^ cycles()) * 0x9e3779b97f4a7c15;
        *to++ = random >> 56;
    }
}

static int64_t open(struct program *p, uint64_t from, int how) {
    char name[NAME_ROOM];
    struct open_file *file = p->files;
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
    while (file < p->files + PROGRAM_FILES && *file->name)
        file++;
    if (file == p->files + PROGRAM_FILES)
        return EMFILE;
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
        make_noise(data, size);
    } else if (size && file_load(name, data, room, &size)) {
        memory_give_back(data);
        return EIO;
    }
    *file = (struct open_file){ .data = data, .size = size, .room = room, .may_write = will_write, .appends = how & APPEND,
                                .changed = !exists || how & EMPTY };
    memcpy(file->name, name, sizeof name);
    return file - p->files + FIRST_FILE;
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
    return number < FIRST_FILE ? describe(p, to, IS_WINDOW, 0) : file ? describe(p, to, IS_FILE, file->size) : EBADF;
}

static int64_t close(struct open_file *file) {
    const char *(*save)(const char *, const char *, size_t) = starts(file->name, OWN) ? file_build : file_save;
    const char *problem = file->changed ? save(file->name, (const char *)file->data, file->size) : NULL;
    memory_give_back(file->data);
    *file->name = 0;
    return problem ? EIO : 0;
}

void linux_close_files(struct program *p) {
    for (struct open_file *file = p->files; file < p->files + PROGRAM_FILES; file++)
        if (*file->name) {
            if (p->is_compiler)  // it closes what's done, so you have stopped it while it was writing this. The old one stays
                file->changed = 0;
            close(file);
        }
}

static int64_t read(struct program *p, uint64_t number, uint64_t to, size_t size) {
    struct open_file *file = file_of(p, number);
    if (!program_owns(p, to, size))
        return EFAULT;
    if (!number)
        return size ? read_line(p, (char *)to, size) : 0;
    if (!file)
        return EBADF;
    size_t left = file->at < file->size ? file->size - file->at : 0;
    size = size < left ? size : left;
    memcpy((void *)to, file->data + file->at, size);
    file->at += size;
    return size;
}

static int64_t write(struct program *p, uint64_t number, uint64_t from, size_t size) {
    struct open_file *file = file_of(p, number);
    if (!program_owns(p, from, size))
        return EFAULT;
    if (number == 1 || number == 2) {
        for (size_t i = 0; i < size; i++) {
            print_out(p, ((const char *)from)[i]);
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
    size_t end = file->at + size, room = file->room;
    if (end < size || end > (uint64_t)disk_sectors * SECTOR)
        return ENOMEM;
    while (room < end)
        room *= 2;
    if (room > file->room) {
        uint8_t *bigger = memory_left > room + (32 << 20) ? memory_take(room) : NULL;
        if (!bigger)
            return ENOMEM;
        memcpy(bigger, file->data, file->size);
        memory_give_back(file->data);
        file->data = bigger;
        file->room = room;
    }
    memcpy(file->data + file->at, (const void *)from, size);
    file->at = end;
    file->size = end > file->size ? end : file->size;
    file->changed = 1;
    return size;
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
    if (!file)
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
    make_noise((uint8_t *)to, size);
    return size;
}

// The size of the window, which is also how the C library finds out that something is a window.
static int64_t tell_size(struct program *p, uint64_t number, uint64_t what, uint64_t to) {
    if (number > 2 || what != 0x5413)
        return ENOTTY;
    if (!program_owns(p, to, 8))
        return EFAULT;
    memcpy((void *)to, (uint16_t[]){ p->text->rows, p->text->columns, 0, 0 }, 8);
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
    case 3: answer = file_of(p, a) ? close(file_of(p, a)) : EBADF; break;
    case 4: case 6: answer = look_at(p, a, b); break;
    case 5: answer = look_at_open(p, a, b); break;
    case 7:  // waits for files. Without any, that's just a pause, like in 23
        if (!b)
            answer = wait_until(p, ticks + (int)c * TICKS_PER_SECOND / 1000);
        break;
    case 8: answer = seek(file_of(p, a), b, c); break;
    case 9: answer = map(p, a, b, d); break;
    case 11: program_unmap(p, a, b); answer = 0; break;
    case 12: answer = move_heap(p, a); break;
    case 16: answer = tell_size(p, a, b, c); break;
    case 19: answer = many(p, read, a, b, c); break;
    case 20: answer = many(p, write, a, b, c); break;
    case 23:
        if (!a && e)
            answer = wait(p, e, 1000000);
        break;
    case 24: job_sleep(0); answer = 0; break;
    case 35: answer = wait(p, a, 1000000000); break;
    case 60: case 231:
        p->result = a & 0xff;
        program_end(NULL);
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
    case 318: answer = fill_with_noise(p, a, b); break;
    case 10: case 13: case 14: case 72:  // protecting memory, signals and settings of files: it's fine to ignore these
        answer = 0;
        break;
    case 39: case 186: case 218:  // the numbers of the program and its thread
        answer = 1;
        break;
    }
    return answer;
}
