// Processes: programs that run, as Linux sees them. One can make a copy of itself, and the copy can turn into another program.
// That's how all Linux programs start others. A process can also have several threads, which share all that it has.
#include "linux.h"

#define STACK_SIZE   (8 << 20)
#define MOST_WORDS   (256 << 10)      // bytes of words and settings that a program can start with
#define FIXED_PLACE  0x400000         // where programs go that can be anywhere
#define WARNING_TIME (3 * TICKS_PER_SECOND)

struct process *processes;
static struct program *threads;       // of all of them
static int last_pid = 1;

static const char too_little[] = "There isn't enough memory for it.";
static const char broken[] = "Its file is damaged, or not for RYGAN. It has to be a program for 64-bit x86.";

struct process *process_find(int pid) {
    struct process *c = processes;
    while (c && c->pid != pid)
        c = c->next;
    return c;
}

int processes_in_tree(void) {
    for (const struct process *c = processes; c; c = c->next)
        if (c->window && c->window->is_linux)
            return 1;
    return 0;
}

static int new_pid(void) {
    do
        last_pid = last_pid < 32767 ? last_pid + 1 : 2;
    while (process_find(last_pid));
    return last_pid;
}

static void drop(struct process *c) {
    for (struct process **place = &processes; *place; place = &(*place)->next)
        if (*place == c) {
            *place = c->next;
            break;
        }
    memory_give_back(c);
}

// The keys go to a group of processes, and it has to know when the window gets another size.
static void look_at_window(struct program *w) {
    const size_t columns = w->text->columns, rows = w->text->rows;
    if (w->columns == columns && w->rows == rows)
        return;
    w->columns = columns;
    w->rows = rows;
    signal_group(w->group, SIGWINCH, w);
}

void process_tick(struct program *p) {
    struct process *c = p->process;
    if (c->alarm && ticks >= c->alarm) {
        c->alarm = c->alarm_every ? ticks + c->alarm_every : 0;
        signal_send(c, SIGALRM);
    }
    look_at_window(p->window);
}

int is_over(const struct program *p) {
    return p->process->ends || (p->process->alone && p->process->alone != p);
}

int must_stop(struct program *p) {
    process_tick(p);
    return is_over(p) || program_stops() || signal_waiting(p);
}

void process_end(struct process *c, int result) {
    if (!c->ends)
        c->result = result;
    c->ends = 1;
    job_wake();
}

int process_close(struct program *w) {
    if (!w->process || w->closes_at || w->is_browser || w->is_compiler)
        return 0;
    w->closes_at = ticks + WARNING_TIME;
    signal_group(0, SIGHUP, w);
    signal_group(0, SIGCONT, w);
    return 1;
}

// Starting a program.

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
enum { TO_LOAD = 1, LOADER = 3, FIXED = 2, MOVABLE = 3, X86_64 = 62, MOST_PARTS = 32 };

struct start {                        // what the C library and its loader want to know about a program
    uint64_t entry, parts_at, parts, base, end;
};

// Writes into the memory of a program that isn't the current one, or empties it.
static int fill(struct space *space, uint64_t address, const void *from, uint64_t size) {
    for (uint64_t done = 0, some; done < size; done += some) {
        const uint64_t at = address + done;
        some = PAGE - at % PAGE < size - done ? PAGE - at % PAGE : size - done;
        if (space_fault(space, at, 1) != 1)
            return 0;
        uint8_t *to = memory_window + space_place(space, at);
        if (from)
            memcpy(to, (const uint8_t *)from + done, some);
        else
            memset(to, 0, some);
    }
    return 1;
}

// Shows a program's file in its memory, the way that it's meant to be there. Another program may have to load it, and its name
// goes to `loader` then.
static int64_t load(struct space *space, struct node *file, struct start *start, char *loader) {
    struct elf elf;
    struct part parts[MOST_PARTS];
    uint64_t low = -1, high = 0;
    if (node_read(file, 0, &elf, sizeof elf) != sizeof elf || memcmp(elf.magic, "\x7f" "ELF", 4) || elf.bits != 2 || elf.processor != X86_64
        || (elf.type != FIXED && elf.type != MOVABLE) || elf.part_size != sizeof *parts || elf.parts > MOST_PARTS
        || node_read(file, elf.parts_at, parts, elf.parts * sizeof *parts) != (int64_t)(elf.parts * sizeof *parts))
        return ENOEXEC;
    for (const struct part *part = parts; part < parts + elf.parts; part++) {
        if (part->type == LOADER && loader) {
            if (part->size > NAME_MOST || node_read(file, part->at, loader, part->size) != (int64_t)part->size)
                return ENOEXEC;
        }
        if (part->type != TO_LOAD)
            continue;
        if (part->size > part->memory_size || part->at + part->size > file->size || part->address >= MAP_START || part->memory_size > MAP_START)
            return ENOEXEC;
        low = part->address / PAGE * PAGE < low ? part->address / PAGE * PAGE : low;
        high = part->address + part->memory_size > high ? part->address + part->memory_size : high;
    }
    if (high <= low)
        return ENOEXEC;
    uint64_t base = 0;
    if (elf.type == MOVABLE && loader) {
        base = FIXED_PLACE - low;
    } else if (elf.type == MOVABLE) {
        const int64_t place = space_map(space, 0, high - low, 0, 0, NULL, 0);
        if (place < 0)
            return place;
        base = place - low;
    }
    start->entry = base + elf.entry;
    start->parts = elf.parts;
    start->base = base;
    start->end = base + high;
    for (const struct part *part = parts; part < parts + elf.parts; part++) {
        if (part->type != TO_LOAD)
            continue;
        const uint64_t address = base + part->address, into = address % PAGE, first = address - into, file_end = address + part->size;
        const uint64_t file_pages = (into + part->size + PAGE - 1) / PAGE * PAGE, all_pages = (into + part->memory_size + PAGE - 1) / PAGE * PAGE;
        const int rights = (part->flags & 4 ? MAY_READ : 0) | (part->flags & 2 ? MAY_WRITE : 0) | (part->flags & 1 ? MAY_RUN : 0);
        int64_t place = 0;
        if (elf.parts_at >= part->at && elf.parts_at < part->at + part->size)
            start->parts_at = address + elf.parts_at - part->at;
        if (part->size && part->at % PAGE == into) {
            place = space_map(space, first, file_pages, rights, 0, file, part->at - into);
            if (place >= 0 && all_pages > file_pages)
                place = space_map(space, first + file_pages, all_pages - file_pages, rights, 0, NULL, 0);
            if (place >= 0 && rights & MAY_WRITE && file_end % PAGE && !fill(space, file_end, NULL, PAGE - file_end % PAGE))
                place = ENOMEM;
        } else if (part->memory_size) {  // the file isn't made for this, so its parts have to be copied
            place = space_map(space, first, all_pages, rights | MAY_WRITE, 0, NULL, 0);
            uint8_t *page = place >= 0 ? memory_take(PAGE) : NULL;
            for (uint64_t at = 0; page && at < part->size && place >= 0; at += PAGE) {
                const int64_t size = node_read(file, part->at + at, page, part->size - at < PAGE ? part->size - at : PAGE);
                if (size < 0 || !fill(space, address + at, page, size))
                    place = ENOMEM;
            }
            if (page)
                memory_give_back(page);
            else
                place = place < 0 ? place : ENOMEM;
        }
        if (place < 0)
            return place;
    }
    return 0;
}

// The words and the settings of a program, each with a 0 after it.
struct words {
    char *text;
    size_t size, count, settings;     // there are so many words, and then so many settings
};

// Puts them on the stack, with what else the C library wants to find there. Returns where that is, or 0.
static uint64_t fill_stack(struct space *space, const struct words *words, const struct start *program, uint64_t loader_base, const char *path) {
    const size_t path_size = strlen(path) + 1, pointers = words->count + words->settings + 2;
    const uint64_t text = PROGRAM_TOP - 16 - words->size, name = text - path_size, random = (name - 16 - 8) / 16 * 16;
    uint64_t noise[2];
    secure_fill(noise, sizeof noise);
    uint32_t a = 1, d;
    asm volatile("cpuid" : "+a"(a), "=d"(d) : : "rbx", "rcx");
    const uint64_t facts[] = {
        3, program->parts_at, 4, sizeof(struct part), 5, program->parts, 6, PAGE, 7, loader_base, 8, 0, 9, program->entry, 11, 0, 12, 0, 13, 0, 14, 0,
        16, d, 17, TICKS_PER_SECOND, 15, random + 16, 23, 0, 25, random, 31, name, 0, 0,
    };
    const size_t size = (1 + pointers) * 8 + sizeof facts;
    const uint64_t at = (random - size) / 16 * 16;
    uint64_t *list = at > PROGRAM_TOP - STACK_SIZE + (1 << 20) ? memory_take(size) : NULL;
    if (!list)
        return 0;
    uint64_t *next = list;
    *next++ = words->count;
    const char *word = words->text;
    for (size_t i = 0; i < words->count + words->settings; i++) {
        if (i == words->count)
            *next++ = 0;
        *next++ = text + (word - words->text);
        word += strlen(word) + 1;
    }
    memcpy(list + 1 + pointers, facts, sizeof facts);
    const int works = fill(space, at, list, size) && fill(space, text, words->text, words->size) && fill(space, name, path, path_size)
        && fill(space, random, noise, sizeof noise) && fill(space, random + 16, "x86_64", 7);
    memory_give_back(list);
    return works ? at : 0;
}

// Makes the memory for a program in this file, with everything that it starts with.
static int64_t make_space(struct node *file, const struct words *words, const char *path, size_t most, struct space **made,
                          struct regs *regs) {
    char loader[NAME_MOST + 1] = "";
    struct start program = { 0 }, library = { 0 };
    struct space *space = *made = space_new(most);
    if (!space)
        return ENOMEM;
    int64_t problem = load(space, file, &program, loader);
    if (!problem && *loader) {
        struct place place;
        problem = tree_root ? tree_find(tree_root, loader, 0, &place) : ENOENT;
        if (!problem) {
            problem = load(space, place.node, &library, NULL);
            place_end(&place);
        }
    }
    space->heap_start = space->heap_end = (program.end + PAGE - 1) / PAGE * PAGE;
    if (!problem) {
        const int64_t stack = space_map(space, PROGRAM_TOP - STACK_SIZE, STACK_SIZE, MAY_READ | MAY_WRITE, 0, NULL, 0);
        problem = stack < 0 ? stack : 0;
    }
    const uint64_t top = problem ? 0 : fill_stack(space, words, &program, library.base, path);
    if (!top) {
        space_drop(space);
        *made = NULL;
        return problem ? problem : ENOMEM;
    }
    regs_start(regs, *loader ? library.entry : program.entry, top);
    return 0;
}

// Copies a list of words from a program. Without a place for them, it only counts.
static int64_t take_words(struct program *p, uint64_t list, struct words *words, size_t *count) {
    for (*count = 0; list; list += 8, ++*count) {
        if (!gets(p, list, 8))
            return EFAULT;
        uint64_t from = *(const uint64_t *)list;
        if (!from)
            break;
        for (;;) {
            if (!gets(p, from, 1))
                return EFAULT;
            const size_t left = PAGE - from % PAGE;
            size_t size = 0;
            while (size < left && ((const char *)from)[size])
                size++;
            const int ends = size < left;
            if (words->size + size + 1 > MOST_WORDS)
                return E2BIG;
            if (words->text)
                memcpy(words->text + words->size, (const void *)from, size + ends);
            words->size += size + ends;
            from += size;
            if (ends)
                break;
        }
    }
    return 0;
}

static void set_name(struct process *c, const char *path) {
    const char *name = path;
    for (const char *at = path; *at; at++)
        if (*at == '/' && at[1])
            name = at + 1;
    memset(c->name, 0, sizeof c->name);
    memcpy(c->name, name, strlen(name) < sizeof c->name ? strlen(name) : sizeof c->name - 1);
}

// The process is this program from now on. The words belong to it, and so does where the file really is, or NULL.
static void become(struct program *p, struct space *space, struct node *file, struct words *words, const char *path, char *place) {
    struct process *c = p->process;
    struct space *old = c->space;
    c->space = p->space = space;
    space_use(space);
    space_drop(old);
    file->users++;
    node_drop(c->file);
    c->file = file;
    if (c->words)
        memory_give_back(c->words);
    c->words = words->text;
    c->words_size = 0;
    for (size_t i = 0; i < words->count; i++)
        c->words_size += strlen(c->words + c->words_size) + 1;
    set_name(c, path);
    memory_give_back_small(c->path);
    c->path = place;
    for (int i = 1; i <= SIGNALS; i++)
        if (c->actions[i].handler != 1)
            c->actions[i] = (struct action){ 0 };
    p->thread = p->clears = p->signal_stack_size = 0;
    set_register(0xc0000100, 0);
    memset(p->numbers, 0, sizeof p->numbers);
    p->numbers[0] = 0x7f;  // the usual way to calculate: rounding to the nearest number, without interrupting anyone
    p->numbers[1] = 0x03;
    p->numbers[24] = 0x80;
    p->numbers[25] = 0x1f;
    asm volatile("fxrstorq (%0)" : : "r"(p->numbers) : "memory");
    c->has_started = 1;
    job_wake();
}

static int64_t execute(struct program *p, int folder, uint64_t path_at, uint64_t list, uint64_t settings, struct regs *regs) {
    struct process *c = p->process;
    struct place place;
    struct words words = { 0 };
    char *path = memory_take(2 * PAGE), *head = path + PAGE;
    if (!path)
        return ENOMEM;
    int64_t problem = copy_text(p, path, path_at, PAGE) ? 0 : EFAULT;
    if (!problem)
        problem = take_words(p, list, &words, &words.count);
    if (!problem)
        problem = take_words(p, settings, &words, &words.settings);
    const size_t room = words.size + 4 * PAGE;  // a script gets up to 4 more words for each program that runs it
    words.text = problem ? NULL : memory_take(room);
    size_t at = 4 * PAGE;             // they come first, and grow towards the start
    if (!problem && !words.text)
        problem = ENOMEM;
    if (!problem) {
        struct words copy = { .text = words.text + at };
        take_words(p, list, &copy, &copy.count);
        take_words(p, settings, &copy, &copy.settings);
        if (copy.size != words.size)
            problem = EFAULT;
    }
    struct node *file = NULL, *from = NULL;
    char *real = NULL;
    if (!problem)
        problem = start_from(p, folder, &from);
    for (int depth = 0; !problem; depth++) {
        problem = depth == 5 ? ELOOP : tree_find(from, path, 0, &place);
        if (problem)
            break;
        file = place.node;
        file->users++;
        memory_give_back_small(real);
        real = full_path(&place);
        place_end(&place);
        if ((file->mode & KIND) != PLAIN_FILE || !(file->mode & 0111))
            problem = EACCES;
        memset(head, 0, PAGE);
        if (!problem)
            node_read(file, 0, head, 256);
        if (problem || head[0] != '#' || head[1] != '!')
            break;
        // The first line of a script says which program runs it, and maybe one more word. Then comes the name of the script, in
        // place of the first word.
        node_drop(file);
        file = NULL;
        char *name = head + 2, *end, *more;
        while (*name == ' ' || *name == '\t')
            name++;
        for (end = name; *end && *end != ' ' && *end != '\t' && *end != '\n';)
            end++;
        for (more = end; *more == ' ' || *more == '\t';)
            more++;
        size_t more_size = 0;
        while (more[more_size] && more[more_size] != '\n')
            more_size++;
        while (more_size && (more[more_size - 1] == ' ' || more[more_size - 1] == '\r'))
            more_size--;
        const int has_more = more_size && end != more;
        *end = 0;
        more[more_size] = 0;
        if (words.count) {
            const size_t size = strlen(words.text + at) + 1;
            at += size;
            words.size -= size;
            words.count--;
        }
        const char *new[] = { path, has_more ? more : NULL, name };
        for (int i = 0; i < 3; i++) {
            const size_t size = new[i] ? strlen(new[i]) + 1 : 0;
            if (size > at || !*name) {
                problem = *name ? E2BIG : ENOEXEC;
                break;
            }
            at -= size;
            memcpy(words.text + at, new[i], size);
            words.size += size;
            words.count += size != 0;
        }
        memmove(path, name, strlen(name) + 1);
    }
    struct space *space = NULL;
    if (!problem) {
        memmove(words.text, words.text + at, words.size);
        problem = make_space(file, &words, path, -1, &space, regs);
    }
    if (!problem && c->threads > 1) {  // only this thread goes on
        c->alone = p;
        job_wake();
        while (c->threads > 1)
            job_wait();
        c->alone = NULL;
    }
    if (!problem) {
        become(p, space, file, &words, path, real);
        table_close(c->table, 1);
    } else {
        if (words.text)
            memory_give_back(words.text);
        memory_give_back_small(real);
    }
    node_drop(file);
    memory_give_back(path);
    return problem;
}

// Starting another one.

static void thread_add(struct program *p) {
    p->next = threads;
    threads = p;
    p->process->threads++;
}

static void thread_take_out(struct program *p) {
    struct program **place = &threads;
    while (*place != p)
        place = &(*place)->next;
    *place = p->next;
    p->process->threads--;
}

static int wake(uint64_t place, int most) {
    int count = 0;
    for (struct program *p = threads; p && count < most && place; p = p->next)
        if (p->waits_for == place) {
            p->waits_for = 0;
            count++;
        }
    if (count)
        job_wake();
    return count;
}

// The process is over. Its parent may still ask for its result.
static void leave(struct process *c) {
    table_drop(c->table);
    space_drop(c->space);
    node_drop(c->folder);
    node_drop(c->file);
    memory_give_back_small(c->path);
    if (c->words)
        memory_give_back(c->words);
    c->table = NULL;
    c->space = NULL;
    c->folder = c->file = NULL;
    c->path = c->words = NULL;
    for (struct process *other = processes, *next; other; other = next) {
        next = other->next;
        if (other->parent != c)
            continue;
        other->parent = NULL;
        if (other->is_done)
            drop(other);
    }
    c->is_done = c->has_started = 1;
    c->has_news = 0;
    struct process *parent = c->parent;
    const struct action *action = parent ? &parent->actions[SIGCHLD] : NULL;
    if (parent)
        signal_send(parent, SIGCHLD);
    if (!parent || action->handler == 1 || (action->handler && action->flags & 2))  // it doesn't want to know the result
        drop(c);
    job_wake();
}

void linux_end(struct program *p) {
    struct process *c = p->process;
    if (!c)
        return;
    job_stay(1);
    if (p->clears && sets(p, p->clears, 4)) {
        *(uint32_t *)p->clears = 0;
        wake(space_place(p->space, p->clears), 1);
    }
    const int has_window = p->window == p;
    int someone_ended_it = 0;
    while (has_window && c->threads > 1)  // the others may go on without this one
        job_wait();
    if (has_window) {
        p->result = c->result & 0x7f || !c->ends ? -1 : c->result >> 8 & 0xff;
        const int signal = c->result & 0x7f;
        someone_ended_it = signal == SIGINT || signal == SIGHUP || signal == SIGTERM || signal == SIGKILL;
    }
    thread_take_out(p);
    p->process = NULL;
    p->space = NULL;
    space_use(NULL);
    if (!c->threads)
        leave(c);
    while (has_window) {  // what it has started can't stay without a window
        int left = 0;
        for (struct process *other = processes, *next; other; other = next) {
            next = other->next;
            if (other->window != p)
                continue;
            left++;
            if (!p->closes_at)  // otherwise they may still save something
                signal_send(other, SIGKILL);
            other->parent = NULL;
            if (other->is_done)
                drop(other);
        }
        if (!left)
            break;
        job_wait();
    }
    p->stop |= has_window && (p->closes_at || someone_ended_it);
    job_stay(0);
}

// The job of a thread that isn't the first one in its window.
static void work(void) {
    struct program *p = job_program();
    if (p->tells && sets(p, p->tells, 4))
        *(uint32_t *)p->tells = p->tid;
    program_enter(&p->regs);
    asm volatile("sti");
    linux_end(p);
    interrupts_off();  // because the job's turn can't end any more once this is gone
    memory_give_back(p);
    job_end();
}

static struct process *process_new(struct program *p, struct process *parent) {
    struct process *c = memory_take(sizeof *c);
    if (!c)
        return NULL;
    if (parent)
        *c = *parent;
    c->threads = c->is_done = c->ends = c->result = c->has_news = c->has_started = 0;
    c->signals = c->alarm = c->used = c->used_by_children = 0;
    c->space = NULL;
    c->table = NULL;
    c->alone = NULL;
    c->words = c->path = NULL;
    c->pid = new_pid();
    c->parent = parent;
    c->window = p->window;
    c->began = ticks;
    return c;
}

static int64_t start_copy(struct program *p, uint64_t flags, uint64_t stack, uint64_t tell_me, uint64_t tell_it, uint64_t storage,
                          const struct regs *regs) {
    enum { SAME_MEMORY = 0x100, SAME_FILES = 0x400, PARENT_WAITS = 0x4000, SAME_PARENT = 0x8000, IS_THREAD = 0x10000, HAS_STORAGE = 0x80000,
           TELL_PARENT = 0x100000, CLEAR = 0x200000, TELL_CHILD = 0x1000000 };
    struct process *c = p->process, *new = c;
    if (flags & TELL_PARENT && !sets(p, tell_me, 4))
        return EFAULT;
    if (!p->is_linux)  // shortcut: programs from RYGAN's store can't start others or have threads, because nobody could stop them
        return ENOSYS;
    struct program *t = memory_take(sizeof *t);
    if (!t)
        return ENOMEM;
    if (!(flags & IS_THREAD)) {
        new = process_new(p, c);
        if (new) {
            if (flags & SAME_PARENT)
                new->parent = c->parent;
            new->space = flags & SAME_MEMORY ? c->space : space_copy(c->space);
            if (flags & SAME_MEMORY)
                c->space->users++;
            new->table = new->space ? table_copy(c->table) : NULL;
            new->words = memory_take(c->words_size + 1);
            new->path = c->path ? memory_take_small(strlen(c->path) + 1) : NULL;
        }
        if (!new || !new->space || !new->table || !new->words) {
            if (new) {
                space_drop(new->space);
                table_drop(new->table);
                if (new->words)
                    memory_give_back(new->words);
                memory_give_back_small(new->path);
                memory_give_back(new);
            }
            memory_give_back(t);
            return ENOMEM;
        }
        memcpy(new->words, c->words, c->words_size);
        if (new->path)
            memcpy(new->path, c->path, strlen(c->path));
        new->folder->users++;
        new->file->users++;
    }
    asm volatile("fxsaveq (%0)" : : "r"(t->numbers) : "memory");
    t->window = p->window;
    t->text = p->window->text;
    t->is_standard = t->is_linux = 1;
    t->process = new;
    t->space = new->space;
    t->tid = flags & IS_THREAD ? new_pid() : new->pid;
    t->holds = p->holds;
    t->thread = flags & HAS_STORAGE ? storage : p->thread;
    t->clears = flags & CLEAR ? tell_it : 0;
    t->tells = flags & TELL_CHILD ? tell_it : 0;
    t->regs = *regs;
    t->regs.rax = 0;
    if (stack)
        t->regs.stack = stack;
    if (!(flags & IS_THREAD)) {
        new->next = processes;
        processes = new;
    }
    thread_add(t);
    const int tid = t->tid;
    if (!job_start(work, t)) {
        thread_take_out(t);
        if (!new->threads)
            leave(new);
        memory_give_back(t);
        return ENOMEM;
    }
    if (flags & TELL_PARENT)
        *(uint32_t *)tell_me = tid;
    while (flags & PARENT_WAITS) {  // until the new one has its own memory
        const struct process *child = process_find(tid);
        if (!child || child->has_started || c->ends)
            break;
        job_wait();
    }
    return tid;
}

static int64_t wait_for(struct program *p, int pid, uint64_t to, uint64_t how, uint64_t usage) {
    enum { DONT_WAIT = 1, IF_STOPPED = 2, IF_GOES_ON = 8 };
    struct process *c = p->process;
    if ((to && !sets(p, to, 4)) || (usage && !sets(p, usage, 144)))
        return EFAULT;
    for (;;) {
        int found = 0;
        for (struct process *child = processes; child; child = child->next) {
            if (child->parent != c || (pid > 0 && child->pid != pid) || (pid == 0 && child->group != c->group) || (pid < -1 && child->group != -pid))
                continue;
            found = 1;
            const int is_news = (child->has_news == 1 && how & IF_STOPPED) || (child->has_news == 2 && how & IF_GOES_ON);
            if (!child->is_done && !is_news)
                continue;
            const int number = child->pid;
            if (to)
                *(uint32_t *)to = child->is_done ? child->result : child->has_news == 1 ? child->is_stopped << 8 | 0x7f : 0xffff;
            if (usage) {
                memset((void *)usage, 0, 144);
                *(uint64_t *)usage = child->used / TICKS_PER_SECOND;
                ((uint64_t *)usage)[1] = child->used % TICKS_PER_SECOND * (1000000 / TICKS_PER_SECOND);
            }
            child->has_news = 0;
            if (child->is_done) {
                c->used_by_children += child->used + child->used_by_children;
                drop(child);
            }
            return number;
        }
        if (!found)
            return ECHILD;
        if (how & DONT_WAIT)
            return 0;
        if (wait_step(p, FOREVER))
            return EINTR;
    }
}

static int64_t kill(struct program *p, int pid, int signal) {
    int found = 0;
    if (signal < 0 || signal > SIGNALS)
        return EINVAL;
    for (struct process *c = processes; c; c = c->next)
        if (c->window && c->window->is_linux == p->is_linux
            && (pid > 0 ? c->pid == pid : pid == 0 ? c->group == p->process->group : pid == -1 ? c != p->process : c->group == -pid)) {
            signal_send(c, signal);
            found = 1;
        }
    return found ? 0 : ESRCH;
}

static int64_t kill_thread(int tid, int signal) {
    if (signal < 0 || signal > SIGNALS)
        return EINVAL;
    for (struct program *p = threads; p; p = p->next)
        if (p->tid == tid) {
            if (signal)
                signal_thread(p, signal);
            return 0;
        }
    return ESRCH;
}

// Threads that wait for each other do that with a number in their memory. This waits until someone says that it has changed.
static int64_t futex(struct program *p, const uint64_t *a) {
    enum { WAIT, WAKE, REQUEUE = 3, COMPARE_REQUEUE, WAKE_AND_CHANGE, WAIT_SET = 9, WAKE_SET = 10, REAL_CLOCK = 256 };
    const int what = a[1] & 127;
    if (!sets(p, a[0], 4) || a[0] % 4)
        return a[0] % 4 ? EINVAL : EFAULT;
    const uint64_t place = space_place(p->space, a[0]);
    if (what == WAKE || what == WAKE_SET)
        return wake(place, a[2]);
    if (what == REQUEUE || what == COMPARE_REQUEUE) {
        if (!sets(p, a[4], 4))
            return EFAULT;
        if (what == COMPARE_REQUEUE && *(volatile uint32_t *)a[0] != (uint32_t)a[5])
            return EAGAIN;
        int count = wake(place, a[2]);
        const uint64_t other = space_place(p->space, a[4]);
        uint64_t moved = 0;
        for (struct program *t = threads; t && moved < a[3]; t = t->next)
            if (t->waits_for == place) {
                t->waits_for = other;
                moved++;
            }
        return count + moved;
    }
    if (what != WAIT && what != WAIT_SET)
        return ENOSYS;
    uint64_t end = FOREVER;
    if (a[3]) {
        if (!gets(p, a[3], 16))
            return EFAULT;
        const uint64_t *time = (const uint64_t *)a[3], tick = 1000000000 / TICKS_PER_SECOND;
        const uint64_t when = time[0] > 1ull << 33 ? FOREVER : (time[0] * 1000000000 + time[1] + tick - 1) / tick;
        const uint64_t now = a[1] & REAL_CLOCK ? time_now() / tick : ticks;
        end = when == FOREVER ? FOREVER : what == WAIT ? ticks + when : when > now ? ticks + when - now : ticks;
    }
    if (*(volatile uint32_t *)a[0] != (uint32_t)a[2])
        return EAGAIN;
    p->waits_for = place;
    int64_t problem = 0;
    while (p->waits_for && !problem)
        problem = wait_step(p, end);
    const int was_woken = !p->waits_for;
    p->waits_for = 0;
    return was_woken ? 0 : problem;
}

static int64_t set_group(struct process *c, int pid, int group) {
    struct process *of = pid ? process_find(pid) : c;
    if (!of || (of != c && of->parent != c))
        return ESRCH;
    if (group < 0)
        return EINVAL;
    of->group = group ? group : of->pid;
    return 0;
}

static int64_t set_timer(struct program *p, uint64_t from, uint64_t to) {
    struct process *c = p->process;
    const uint64_t tick = 1000000 / TICKS_PER_SECOND, left = c->alarm > ticks ? c->alarm - ticks : 0;
    const uint64_t before[] = { c->alarm_every / TICKS_PER_SECOND, c->alarm_every % TICKS_PER_SECOND * tick, left / TICKS_PER_SECOND,
                                left % TICKS_PER_SECOND * tick };
    if (from && !gets(p, from, 32))
        return EFAULT;
    if (from) {
        const uint64_t *time = (const uint64_t *)from;
        const uint64_t first = time[2] * TICKS_PER_SECOND + (time[3] + tick - 1) / tick;
        c->alarm_every = time[0] * TICKS_PER_SECOND + (time[1] + tick - 1) / tick;
        c->alarm = first ? ticks + first : 0;
    }
    return to ? give(p, to, before, sizeof before) : 0;
}

int64_t process_ask(struct program *p, uint64_t what, const uint64_t *a, struct regs *regs) {
    struct process *c = p->process, *other;
    switch (what) {
    case 36: return a[0] ? EINVAL : set_timer(p, 0, a[1]);
    case 37: {
        const uint64_t left = c->alarm > ticks ? (c->alarm - ticks + TICKS_PER_SECOND - 1) / TICKS_PER_SECOND : 0;
        c->alarm = a[0] ? ticks + (uint32_t)a[0] * TICKS_PER_SECOND : 0;
        c->alarm_every = 0;
        return left;
    }
    case 38: return a[0] ? EINVAL : set_timer(p, a[1], a[2]);
    case 39: return c->pid;
    case 56: return start_copy(p, a[0], a[1], a[2], a[3], a[4], regs);
    case 57: return start_copy(p, 0, 0, 0, 0, 0, regs);
    case 58: return start_copy(p, 0x4100, 0, 0, 0, 0, regs);
    case 59: return p->is_linux ? execute(p, -100, a[0], a[1], a[2], regs) : ENOSYS;
    case 60:
        if (c->threads == 1)
            process_end(c, (a[0] & 0xff) << 8);
        program_end(NULL);
    case 61: return wait_for(p, a[0], a[1], a[2], a[3]);
    case 62: return kill(p, a[0], a[1]);
    case 109: return set_group(c, a[0], a[1]);
    case 110: return c->parent ? c->parent->pid : 0;
    case 111: return c->group;
    case 112:
        c->session = c->group = c->pid;
        return c->pid;
    case 121: case 124:
        other = a[0] ? process_find(a[0]) : c;
        return !other ? ESRCH : what == 121 ? other->group : other->session;
    case 186: return p->tid;
    case 200: return kill_thread(a[0], a[1]);
    case 202: return futex(p, a);
    case 218:
        p->clears = a[0];
        return p->tid;
    case 231:
        process_end(c, (a[0] & 0xff) << 8);
        return 0;
    case 234: return kill_thread(a[1], a[2]);
    }
    return ENOSYS;
}

static void add_word(struct words *words, const char *word) {
    memcpy(words->text + words->size, word, strlen(word) + 1);
    words->size += strlen(word) + 1;
}

const char *linux_load(struct program *p, struct regs *regs) {
    static struct node *browser;      // all windows of the browser share its file
    struct words words = { .text = memory_take(PAGE) };
    struct process *c = process_new(p, NULL);
    struct place place = { 0 };
    struct node *file = NULL;
    const char *problem = p->is_linux ? tree_start() : NULL, *path = p->is_linux ? "/bin/sh" : p->name;
    char zone[CLOCK_SETTING], *real = NULL;
    job_stay(1);
    if (!words.text || !c)
        problem = too_little;
    if (!problem && p->is_browser && !browser)
        problem = program_find_browser(p);
    if (!problem && p->is_linux && tree_find(tree_root, path, 0, &place))
        problem = "The file linux/bin/sh is missing. If you delete the folder linux, you get a new one.";
    if (!problem && p->is_linux) {
        file = place.node;
        file->users++;
        real = full_path(&place);
    } else if (!problem && p->is_browser && browser) {
        file = browser;
        file->users++;
    } else if (!problem) {
        file = node_new(PLAIN_FILE | 0755, 1);
        if (!file || node_write(file, 0, p->file, p->size) != (int64_t)p->size)
            problem = too_little;
        if (!problem && p->is_browser && !browser) {
            browser = file;
            file->users++;
        }
    }
    place_end(&place);
    if (!problem) {
        add_word(&words, p->is_linux ? "-sh" : p->name);  // with a - at its start, a shell reads its settings first
        words.count = 1;
        for (const char *word = p->words; *word && !p->is_linux; word += strlen(word) + 1, words.count++)
            add_word(&words, word);
        static const char *const settings[] = { "TERM=linux", "HOME=/root", "USER=root", "LOGNAME=root", "SHELL=/bin/sh", "LANG=C.UTF-8" };
        for (size_t i = 0; i < sizeof settings / sizeof *settings && p->is_linux; i++, words.settings++)
            add_word(&words, settings[i]);
        if (!p->is_linux) {
            add_word(&words, "TERM=linux");
            add_word(&words, "HOME=/");
            words.settings = 2;
        }
        memset(zone, 0, sizeof zone);
        clock_setting(zone, p->is_browser);
        add_word(&words, zone);
        words.settings++;
        const int64_t wrong = make_space(file, &words, path, p->is_linux ? (size_t)-1 : PROGRAM_PAGES, &p->space, regs);
        problem = !wrong ? NULL : wrong == ENOMEM ? too_little : broken;
    }
    if (!problem) {
        c->table = table_copy(NULL);
        problem = c->table ? NULL : too_little;
    }
    if (problem) {
        if (c)
            memory_give_back(c);
        if (words.text)
            memory_give_back(words.text);
        space_drop(p->space);
        p->space = NULL;
        node_drop(file);
        job_stay(0);
        return problem;
    }
    struct space *space = p->space;
    c->mask = 022;
    c->group = c->session = p->group = p->tid = c->pid;
    c->next = processes;
    processes = c;
    p->process = c;
    p->columns = p->text->columns;
    p->rows = p->text->rows;
    p->stack_bottom = PROGRAM_TOP - STACK_SIZE;
    thread_add(p);
    if (p->is_linux) {
        if (tree_find(tree_root, "/root", 0, &place)) {
            place.node = tree_root;
            place.node->users++;
        }
        c->folder = place.node;
        place.node = NULL;
        place_end(&place);
    }
    become(p, space, file, &words, path, real);
    node_drop(file);
    job_stay(0);
    return NULL;
}
