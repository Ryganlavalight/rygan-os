// What programs have open: files, folders, pipes to other programs, and their window. A program knows each of them by a number.
// This is about everything that it can do with one, and with names in the Linux folder.
// shortcut: nobody can lock a file, so two programs that write into the same one have to take care of that themselves
#include "linux.h"

#define PIPE_ROOM   65536
#define TICK        (1000000000 / TICKS_PER_SECOND)  // in billionths of a second
#define HERE        -100              // in place of a folder's number: where the process is

#define SAVES "saves/"

struct pipe {
    uint8_t *data;
    size_t at, size;                  // what's in there starts at `at`
    int readers, writers;             // so many handles there are,
    uint32_t had_reader, had_writer;  // and so many there were so far
};

static const struct kind file_kind, pipe_kind, letters_kind, window_kind, event_kind, poll_kind;
static void forget_in_polls(const struct handle *h);

// Numbers.

struct handle *handle_new(const struct kind *kind, int flags) {
    struct handle *h = memory_take_small(sizeof *h);
    if (!h)
        return NULL;
    h->kind = kind;
    h->users = 1;
    h->flags = flags & ~(O_CREATE | O_NEW | O_EMPTY | O_CLOSES | O_NO_TTY);
    h->may_read = (flags & 3) != O_WRITE;
    h->may_write = (flags & 3) != 0;
    return h;
}

struct handle *handle_of(struct program *p, uint64_t number) {
    return number < HANDLES ? p->process->table->at[number] : NULL;
}

void handle_drop(struct handle *h) {
    if (!h || --h->users)
        return;
    forget_in_polls(h);
    if (h->kind->close)
        h->kind->close(h);
    node_drop(h->node);
    memory_give_back_small(h->path);
    memory_give_back_small(h);
}

int64_t handle_add(struct program *p, struct handle *h, int from, int closes) {
    struct table *table = p->process->table;
    int number = from;
    while (number < HANDLES && table->at[number])
        number++;
    if (number == HANDLES) {
        handle_drop(h);
        return EMFILE;
    }
    table->at[number] = h;
    table->closes[number] = closes != 0;
    return number;
}

struct handle *window_handle(void) {
    struct handle *h = handle_new(&window_kind, O_BOTH);
    if (!h)
        return NULL;
    struct place place = { 0 };
    if (job_program() && job_program()->is_linux && !tree_find(tree_root, "/dev/tty1", 0, &place)) {  // programs compare the two
        h->node = place.node;
        h->node->users++;
    } else if ((h->node = node_new(LETTERS | 0620, 1))) {
        h->node->device = CONSOLE;
    }
    place_end(&place);
    h->path = memory_take_small(sizeof "/dev/tty1");
    if (h->path)
        memcpy(h->path, "/dev/tty1", sizeof "/dev/tty1");
    if (h->node && h->path)
        return h;
    handle_drop(h);
    return NULL;
}

struct table *table_copy(struct table *from) {
    struct table *table = memory_take_small(sizeof *table);
    if (!table)
        return NULL;
    if (from)
        *table = *from;
    table->users = 1;
    for (int i = 0; i < HANDLES; i++)
        if (table->at[i])
            table->at[i]->users++;
    struct handle *window = from ? NULL : window_handle();
    for (int i = 0; i < 3 && window; i++)
        table->at[i] = window;
    if (window)
        window->users = 3;
    if (!from && !window) {
        memory_give_back_small(table);
        return NULL;
    }
    return table;
}

void table_close(struct table *table, int is_new_program) {
    for (int i = 0; i < HANDLES; i++) {
        struct handle *h = table->at[i];
        if (!h || (is_new_program && !table->closes[i]))
            continue;
        table->at[i] = NULL;
        table->closes[i] = 0;
        handle_drop(h);
    }
}

void table_drop(struct table *table) {
    if (!table || --table->users)
        return;
    table_close(table, 0);
    memory_give_back_small(table);
}

int64_t wait_step(struct program *p, uint64_t until) {
    if (must_stop(p))
        return EINTR;
    if (ticks >= until)
        return ETIMEDOUT;
    job_wait();
    return must_stop(p) ? EINTR : 0;
}

// Files.

static int64_t read_file(struct program *p, struct handle *h, void *to, size_t size, int waits) {
    (void)p, (void)waits;
    const int64_t done = node_read(h->node, h->at, to, size);
    if (done > 0)
        h->at += done;
    return done;
}

static int64_t write_file(struct program *p, struct handle *h, const void *from, size_t size, int waits) {
    (void)p, (void)waits;
    if (h->flags & O_APPEND)
        h->at = h->node->size;
    const int64_t done = node_write(h->node, h->at, from, size);
    if (done > 0)
        h->at += done;
    return done;
}

static int always_ready(struct program *p, struct handle *h) {
    (void)p, (void)h;
    return CAN_READ | CAN_WRITE;
}

// A file of RYGAN's that a program has opened by its name goes back to the disk.
static int64_t save_named(struct node *node) {
    if (!node->text || !node->has_changed)
        return 0;
    const size_t size = node->size;
    char *data = memory_take(size + 1);
    if (!data)
        return ENOMEM;
    const char *(*how)(const char *, const char *, size_t) = starts(node->text, OWN) ? file_build : file_save;
    const int works = node_read(node, 0, data, size) == (int64_t)size && !how(node->text, data, size);
    memory_give_back(data);
    node->has_changed = !works;
    return works ? 0 : EIO;
}

static void close_file(struct handle *h) {
    if (h->node && h->node->users == 1 && !h->node->links)
        save_named(h->node);
}

static const struct kind file_kind = { read_file, write_file, always_ready, close_file };

// Pipes.

static struct pipe *pipe_of(struct node *node) {
    if (node->pipe)
        return node->pipe;
    struct pipe *pipe = memory_take_small(sizeof *pipe);
    if (!pipe)
        return NULL;
    pipe->data = memory_take(PIPE_ROOM);
    if (!pipe->data) {
        memory_give_back_small(pipe);
        return NULL;
    }
    return node->pipe = pipe;
}

static int64_t read_pipe(struct program *p, struct handle *h, void *to, size_t size, int waits) {
    struct pipe *pipe = h->node->pipe;
    while (!pipe->size && size) {
        if (!pipe->writers)
            return 0;
        if (!waits)
            return EAGAIN;
        if (wait_step(p, FOREVER))
            return EINTR;
    }
    size = size < pipe->size ? size : pipe->size;
    const size_t first = PIPE_ROOM - pipe->at < size ? PIPE_ROOM - pipe->at : size;
    memcpy(to, pipe->data + pipe->at, first);
    memcpy((uint8_t *)to + first, pipe->data, size - first);
    pipe->at = (pipe->at + size) % PIPE_ROOM;
    pipe->size -= size;
    job_wake();
    return size;
}

static int64_t write_pipe(struct program *p, struct handle *h, const void *from, size_t size, int waits) {
    struct pipe *pipe = h->node->pipe;
    size_t done = 0;
    while (done < size) {
        const size_t left = size - done, free = PIPE_ROOM - pipe->size;
        if (!pipe->readers) {
            signal_thread(p, SIGPIPE);
            return EPIPE;
        }
        if (!free || (size <= PAGE && free < size)) {  // short pieces always stay in one piece
            if (!waits)
                return done ? (int64_t)done : EAGAIN;
            if (wait_step(p, FOREVER))
                return done ? (int64_t)done : EINTR;
            continue;
        }
        const size_t end = (pipe->at + pipe->size) % PIPE_ROOM, some = left < free ? left : free;
        const size_t first = PIPE_ROOM - end < some ? PIPE_ROOM - end : some;
        memcpy(pipe->data + end, (const uint8_t *)from + done, first);
        memcpy(pipe->data, (const uint8_t *)from + done + first, some - first);
        pipe->size += some;
        done += some;
        job_wake();
    }
    return size;
}

static int pipe_ready(struct program *p, struct handle *h) {
    (void)p;
    const struct pipe *pipe = h->node->pipe;
    int ready = 0;
    if (h->may_read)
        ready |= (pipe->size ? CAN_READ : 0) | (!pipe->writers && pipe->had_writer ? HAS_ENDED : 0);
    if (h->may_write)
        ready |= (PIPE_ROOM - pipe->size >= PAGE ? CAN_WRITE : 0) | (!pipe->readers ? HAS_ERROR : 0);
    return ready;
}

static void close_pipe(struct handle *h) {
    struct pipe *pipe = h->node->pipe;
    if (!pipe)
        return;
    pipe->readers -= h->may_read;
    pipe->writers -= h->may_write;
    job_wake();
    if (pipe->readers + pipe->writers)
        return;
    memory_give_back(pipe->data);
    memory_give_back_small(pipe);
    h->node->pipe = NULL;
}

static const struct kind pipe_kind = { read_pipe, write_pipe, pipe_ready, close_pipe };

static void join_pipe(struct handle *h) {
    h->node->pipe->readers += h->may_read;
    h->node->pipe->writers += h->may_write;
    h->node->pipe->had_reader += h->may_read;
    h->node->pipe->had_writer += h->may_write;
    job_wake();
}

int pipe_pair(struct handle **out, struct handle **in, int how) {
    struct node *node = node_new(PIPE | 0600, 1);
    struct handle *ends[2] = { handle_new(&pipe_kind, how), handle_new(&pipe_kind, O_WRITE | how) };
    if (!node || !ends[0] || !ends[1] || !pipe_of(node)) {
        node_drop(node);
        for (int i = 0; i < 2; i++)
            memory_give_back_small(ends[i]);
        return 0;
    }
    node->users = 2;
    for (int i = 0; i < 2; i++) {
        ends[i]->node = node;
        join_pipe(ends[i]);
    }
    *out = ends[0];
    *in = ends[1];
    return 1;
}

static int64_t make_pipe(struct program *p, uint64_t to, int how) {
    struct handle *ends[2];
    if (!pipe_pair(&ends[0], &ends[1], how))
        return ENOMEM;
    int numbers[2] = { 0 };
    int64_t problem = 0;
    for (int i = 0; i < 2; i++) {
        const int64_t number = handle_add(p, ends[i], 0, how & O_CLOSES);
        numbers[i] = number;
        problem = number < 0 ? number : problem;
    }
    if (!problem)
        problem = give(p, to, numbers, sizeof numbers);
    return problem;
}

// The window, and the small things in /dev.

static int64_t read_window(struct program *p, struct handle *h, void *to, size_t size, int waits) {
    (void)h;
    struct program *w = p->window;
    if (w->is_hidden)
        return hidden_read(w, to, size);
    while (w->group != p->process->group && p->is_linux) {  // only those at the front get keys
        if (is_over(p))
            return EINTR;
        if (!waits)
            return EAGAIN;
        signal_group(p->process->group, SIGTTIN, w);
        if (wait_step(p, FOREVER))
            return EINTR;
    }
    return size ? console_read(p, to, size, waits) : 0;
}

static int64_t write_window(struct program *p, struct handle *h, const void *from, size_t size, int waits) {
    (void)h, (void)waits;
    struct program *w = p->window;
    if (w->is_hidden)
        return hidden_write(w, from, size);
    for (size_t i = 0; i < size; i++) {
        if (!p->is_compiler || !compiler_is_quiet)
            console_print(w, ((const char *)from)[i]);
        if (p->is_compiler)
            compiler_says(((const char *)from)[i]);
    }
    return size;
}

static int window_ready(struct program *p, struct handle *h) {
    (void)h;
    return CAN_WRITE | (p->window->is_hidden || console_has_keys(p->window) ? CAN_READ : 0);
}

static const struct kind window_kind = { read_window, write_window, window_ready, NULL };

static int64_t read_letters(struct program *p, struct handle *h, void *to, size_t size, int waits) {
    (void)p, (void)waits;
    const uint32_t device = h->node->device;
    if (device == DEVICE(1, 3))
        return 0;
    if (device == DEVICE(1, 8) || device == DEVICE(1, 9))
        secure_fill(to, size);
    else
        memset(to, 0, size);
    return size;
}

static int64_t write_letters(struct program *p, struct handle *h, const void *from, size_t size, int waits) {
    (void)p, (void)from, (void)waits;
    return h->node->device == DEVICE(1, 7) ? ENOSPC : (int64_t)size;
}

static const struct kind letters_kind = { read_letters, write_letters, always_ready, NULL };

// Events: a number that programs add to, and that others wait for.
struct event {
    uint64_t number;
    int is_counted;                   // each read takes only 1 away
};

static int64_t read_event(struct program *p, struct handle *h, void *to, size_t size, int waits) {
    struct event *e = h->thing;
    if (size < 8)
        return EINVAL;
    while (!e->number) {
        if (!waits)
            return EAGAIN;
        if (wait_step(p, FOREVER))
            return EINTR;
    }
    const uint64_t number = e->is_counted ? 1 : e->number;
    memcpy(to, &number, 8);
    e->number -= number;
    job_wake();
    return 8;
}

static int64_t write_event(struct program *p, struct handle *h, const void *from, size_t size, int waits) {
    (void)p, (void)waits;
    struct event *e = h->thing;
    uint64_t number;
    if (size < 8)
        return EINVAL;
    memcpy(&number, from, 8);
    if (e->number + number < number)
        return EAGAIN;
    e->number += number;
    job_wake();
    return 8;
}

static int event_ready(struct program *p, struct handle *h) {
    (void)p;
    return CAN_WRITE | (((struct event *)h->thing)->number ? CAN_READ : 0);
}

static void close_event(struct handle *h) {
    memory_give_back_small(h->thing);
}

static const struct kind event_kind = { read_event, write_event, event_ready, close_event };

static int64_t make_event(struct program *p, uint64_t number, int how) {
    struct handle *h = handle_new(&event_kind, O_BOTH | (how & O_NO_WAIT));
    struct event *e = h ? memory_take_small(sizeof *e) : NULL;
    if (!e) {
        memory_give_back_small(h);
        return ENOMEM;
    }
    e->number = (uint32_t)number;
    e->is_counted = how & 1;
    h->thing = e;
    return handle_add(p, h, 0, how & O_CLOSES);
}

// Waiting for several things at once. There are three ways to ask for that.

static int ready_now(struct program *p, int number) {
    struct handle *h = handle_of(p, number);
    return !h ? IS_CLOSED : h->kind && h->kind->ready ? h->kind->ready(p, h) : CAN_READ | CAN_WRITE;
}

static uint64_t end_of(const uint64_t *time, uint64_t per_second) {  // seconds, and parts of one
    const uint64_t tick = per_second / TICKS_PER_SECOND;
    return time[0] >> 33 ? FOREVER : ticks + time[0] * TICKS_PER_SECOND + (time[1] + tick - 1) / tick;
}

static int64_t poll(struct program *p, uint64_t list, uint64_t count, uint64_t end) {
    struct {
        int number;
        int16_t wants, has;
    } *item = (void *)list;
    if (count > HANDLES * 4)
        return EINVAL;
    if (count && !sets(p, list, count * sizeof *item))
        return EFAULT;
    for (;;) {
        int64_t ready = 0;
        for (uint64_t i = 0; i < count; i++) {
            item[i].has = item[i].number < 0 ? 0 : ready_now(p, item[i].number) & (item[i].wants | HAS_ERROR | HAS_ENDED | IS_CLOSED);
            ready += item[i].has != 0;
        }
        if (ready || ticks >= end)
            return ready;
        const int64_t problem = wait_step(p, end);
        if (problem == EINTR)
            return EINTR;
    }
}

static int64_t select(struct program *p, uint64_t count, const uint64_t sets_at[3], uint64_t end) {
    static const int kinds[] = { CAN_READ | HAS_ENDED | HAS_ERROR, CAN_WRITE | HAS_ERROR, 0 };
    uint64_t wants[3][HANDLES / 64] = { 0 }, has[3][HANDLES / 64];
    count = count < HANDLES ? count : HANDLES;
    const size_t size = (count + 63) / 64 * 8;
    for (int i = 0; i < 3; i++) {
        if (sets_at[i] && !sets(p, sets_at[i], size))
            return EFAULT;
        if (sets_at[i])
            memcpy(wants[i], (const void *)sets_at[i], size);
    }
    for (;;) {
        int64_t ready = 0;
        memset(has, 0, sizeof has);
        for (int i = 0; i < 3; i++)
            for (uint64_t n = 0; n < count; n++)
                if (wants[i][n / 64] >> n % 64 & 1) {
                    const int now = ready_now(p, n);
                    if (now & IS_CLOSED)
                        return EBADF;
                    if (now & kinds[i]) {
                        has[i][n / 64] |= 1ull << n % 64;
                        ready++;
                    }
                }
        const int64_t problem = ready || ticks >= end ? 0 : wait_step(p, end);
        if (problem == EINTR)
            return EINTR;
        if (!ready && ticks < end)
            continue;
        for (int i = 0; i < 3; i++)
            if (sets_at[i])
                memcpy((void *)sets_at[i], has[i], size);
        return ready;
    }
}

// shortcut: this tells a program each time that something is ready, even if it only wants to know about changes. That only costs time
#define WATCHED 120
struct watch {
    struct watch *next;               // all of them
    struct {
        int number;
        struct handle *h;             // NULL if this place is free
        uint32_t wants;
        uint64_t note;
    } item[WATCHED];
};
static struct watch *watches;

static void forget_in_polls(const struct handle *h) {
    for (struct watch *w = watches; w; w = w->next)
        for (int i = 0; i < WATCHED; i++)
            if (w->item[i].h == h)
                w->item[i].h = NULL;
}

static int watch_ready(struct program *p, struct handle *h) {
    const struct watch *w = h->thing;
    for (int i = 0; i < WATCHED; i++) {
        struct handle *of = w->item[i].h;
        if (of && of->kind != &poll_kind && of->kind->ready && of->kind->ready(p, of) & (w->item[i].wants | HAS_ERROR | HAS_ENDED))
            return CAN_READ;
    }
    return 0;
}

static void close_watch(struct handle *h) {
    struct watch **place = &watches;
    while (*place != h->thing)
        place = &(*place)->next;
    *place = (*place)->next;
    memory_give_back(h->thing);
}

static const struct kind poll_kind = { NULL, NULL, watch_ready, close_watch };

static int64_t make_watch(struct program *p, int how) {
    struct handle *h = handle_new(&poll_kind, O_BOTH);
    struct watch *w = h ? memory_take(sizeof *w) : NULL;
    if (!w) {
        memory_give_back_small(h);
        return ENOMEM;
    }
    w->next = watches;
    watches = w;
    h->thing = w;
    return handle_add(p, h, 0, how & O_CLOSES);
}

struct news {
    uint32_t what;
    uint64_t note;
} __attribute__((packed));

static int64_t change_watch(struct program *p, int watch, int what, int number, uint64_t from) {
    enum { ADD = 1, REMOVE, CHANGE };
    struct handle *h = handle_of(p, watch), *of = handle_of(p, number);
    if (!h || !of)
        return EBADF;
    if (h->kind != &poll_kind || of == h)
        return EINVAL;
    if (of->kind == &file_kind)
        return EPERM;
    if (what != REMOVE && !gets(p, from, sizeof(struct news)))
        return EFAULT;
    struct watch *w = h->thing;
    int place = 0;
    while (place < WATCHED && (w->item[place].h != of || w->item[place].number != number))
        place++;
    if (what == ADD ? place < WATCHED : place == WATCHED)
        return what == ADD ? EEXIST : ENOENT;
    if (what == REMOVE) {
        w->item[place].h = NULL;
        return 0;
    }
    for (place = what == ADD ? 0 : place; what == ADD && place < WATCHED && w->item[place].h;)
        place++;
    if (place == WATCHED)
        return ENOSPC;
    const struct news *news = (const struct news *)from;
    w->item[place].h = of;
    w->item[place].number = number;
    w->item[place].wants = news->what;
    w->item[place].note = news->note;
    return 0;
}

static int64_t watch(struct program *p, int number, uint64_t to, int most, uint64_t end) {
    enum { ONLY_ONCE = 1 << 30 };
    struct handle *h = handle_of(p, number);
    if (!h || h->kind != &poll_kind)
        return h ? EINVAL : EBADF;
    if (most <= 0 || !sets(p, to, (size_t)most * sizeof(struct news)))
        return most <= 0 ? EINVAL : EFAULT;
    struct watch *w = h->thing;
    struct news *news = (struct news *)to;
    h->users++;
    int64_t count = 0;
    for (;;) {
        for (int i = 0; i < WATCHED && count < most; i++) {
            struct handle *of = w->item[i].h;
            const uint32_t wants = w->item[i].wants;
            const uint32_t has = of && wants & 0xffff && of->kind->ready ? of->kind->ready(p, of) & (wants | HAS_ERROR | HAS_ENDED) : 0;
            if (!has)
                continue;
            news[count].what = has;
            news[count++].note = w->item[i].note;
            if (wants & ONLY_ONCE)
                w->item[i].wants &= ~0xffffu;
        }
        if (count || ticks >= end)
            break;
        if (wait_step(p, end) == EINTR) {
            count = EINTR;
            break;
        }
    }
    handle_drop(h);
    return count;
}

// Names.

int64_t start_from(struct program *p, int folder, struct node **node) {
    if (folder == HERE) {
        *node = p->process->folder;
        return 0;
    }
    const struct handle *h = handle_of(p, folder);
    if (!h)
        return EBADF;
    *node = h->node;
    return h->node && (h->node->mode & KIND) == FOLDER ? 0 : ENOTDIR;
}

// Copies a path out of the program's memory. It stays there until the next call.
static char *path_from(struct program *p, uint64_t from, int64_t *problem) {
    static char path[PATH_ROOM];      // nobody else gets a turn while someone uses it
    *problem = copy_text(p, path, from, sizeof path) ? 0 : gets(p, from, 1) ? ENAMETOOLONG : EFAULT;
    return path;
}

int64_t find_path(struct program *p, int folder, uint64_t path, int how, struct place *to) {
    struct node *from = p->process->folder;
    int64_t problem;
    memset(to, 0, sizeof *to);
    const char *text = path_from(p, path, &problem);
    if (!problem && *text != '/')
        problem = start_from(p, folder, &from);
    return problem ? problem : tree_find(from, text, how, to);
}

char *path_of(const struct node *folder, char *start, char *end) {
    char *at = end;
    *at = 0;
    for (; folder != tree_root && folder->parent; folder = folder->parent) {
        const struct entry *entry = folder->parent->first;
        while (entry && entry->node != folder)
            entry = entry->next;
        const size_t length = entry ? entry->length : 0;
        if (!length || at - start < (long)length + 1)
            break;
        at -= length;
        memcpy(at, entry->name, length);
        *--at = '/';
    }
    if (!*at)
        *--at = '/';
    return at;
}

char *full_path(const struct place *place) {
    static char text[PATH_ROOM];
    const int is_folder = (place->node->mode & KIND) == FOLDER;
    char *end = text + sizeof text - 1;
    *end = 0;
    if (!is_folder) {
        end -= strlen(place->name);
        memcpy(end, place->name, strlen(place->name));
        end--;
    }
    char *at = path_of(is_folder ? place->node : place->folder, text + 1, end);
    if (!is_folder) {
        if (end - at == 1)
            at = end;  // it's in the outermost folder
        *end = '/';
    }
    char *path = memory_take_small(text + sizeof text - at);
    if (path)
        memcpy(path, at, text + sizeof text - at);
    return path;
}

static int64_t open_node(struct program *p, struct node *node, int how, char *path) {
    const int kind = node->mode & KIND, device = node->device;
    struct handle *h = kind == LETTERS && (device == TTY || device == CONSOLE) ? window_handle()
        : handle_new(how & O_PATH ? &file_kind : kind == PIPE ? &pipe_kind : kind == LETTERS ? &letters_kind : &file_kind, how);
    if (!h)
        return ENOMEM;
    h->flags = how & ~(O_CREATE | O_NEW | O_EMPTY | O_CLOSES | O_NO_TTY);
    if (!h->node) {
        h->node = node;
        h->path = path;
        node->users++;
    } else {
        memory_give_back_small(path);
    }
    if (kind == PIPE && !(how & O_PATH)) {
        if (!pipe_of(node)) {
            h->may_read = h->may_write = 0;
            h->kind = &file_kind;
            handle_drop(h);
            return ENOMEM;
        }
        join_pipe(h);
        struct pipe *pipe = node->pipe;
        if (how & O_NO_WAIT && h->may_write && !h->may_read && !pipe->readers) {
            handle_drop(h);
            return ENXIO;
        }
        const uint32_t readers = pipe->had_reader, writers = pipe->had_writer;  // the other one may already be done when this wakes up
        while (!(how & O_NO_WAIT) && (h->may_write ? !pipe->readers && pipe->had_reader == readers
                                      : !pipe->writers && pipe->had_writer == writers))
            if (wait_step(p, FOREVER)) {
                handle_drop(h);
                return EINTR;
            }
    }
    return handle_add(p, h, 0, how & O_CLOSES);
}

// Programs from RYGAN's store don't see the Linux folder. They only get at files that you name, behind the program's own name or
// when it asks you for one. All files are in the folder / for them, and that one has an empty name here.
static int copy_name(struct program *p, char to[NAME_ROOM], uint64_t from) {
    int64_t problem;
    const char *at = path_from(p, from, &problem);
    while (*at == '/' || (*at == '.' && (!at[1] || at[1] == '/')))
        at++;
    if (problem || strlen(at) >= NAME_ROOM)
        return 0;
    memcpy(to, at, strlen(at) + 1);
    shorten(to);
    return 1;
}

// Whether you typed this file's name: behind the program's own, or as the last thing in its window. That may also be a new end
// for a name that it knows already. An editor whose window goes away can save what you wrote under the same name with .save
// behind it. Each program also has a folder of its own, like saves/doom/, for what it wants to keep.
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
        if (same(word, name) || (p->closes_at && !memcmp(name, word, size < length ? size : length) && same(name + size, ".save")))
            return 1;
        is_known |= length && kept <= length && !memcmp(word, name, kept) && same(typed, name + kept);
    }
    if (is_known && length + 2 <= (size_t)(p->words + WORDS_ROOM - word))
        memcpy(word, name, length);  // from now on, that one is known, too. Behind it are only zeros
    return is_known;
}

static int64_t open_named(struct program *p, uint64_t from, int how) {
    char name[NAME_ROOM];
    if (!copy_name(p, name, from))
        return ENOENT;
    const int is_noise = same(name, "dev/random") || same(name, "dev/urandom"), is_window = same(name, "dev/tty");  // not real files
    if (is_noise || is_window) {
        struct node *node = node_new(LETTERS | 0666, 1);
        if (!node)
            return ENOMEM;
        node->device = is_window ? TTY : DEVICE(1, 9);
        const int64_t number = open_node(p, node, how & ~O_CREATE, NULL);
        node_drop(node);
        return number;
    }
    const int exists = file_exists(name), will_write = how & 3;
    if (!may_use(p, name) && !(p->is_compiler && (!will_write || compiler_may_write(name))))
        return exists ? EACCES : ENOENT;
    if (!exists && !(how & O_CREATE))
        return ENOENT;
    if (exists && how & O_CREATE && how & O_NEW)
        return EEXIST;
    size_t size = 0;
    if (!(how & O_EMPTY))
        file_load(name, NULL, 0, &size);
    struct node *node = memory_left < 2 * size + (32 << 20) ? NULL : node_new(PLAIN_FILE | 0644, 1);
    const size_t room = (size / SECTOR + 1) * SECTOR;
    uint8_t *data = node && size ? memory_take(room) : NULL;
    int64_t problem = !node || (size && !data) ? ENOMEM : size && file_load(name, data, room, &size) ? EIO : 0;
    if (!problem && size && node_write(node, 0, data, size) != (int64_t)size)
        problem = ENOMEM;
    if (data)
        memory_give_back(data);
    if (!problem) {
        node->text = memory_take_small(strlen(name) + 1);
        problem = node->text ? 0 : ENOMEM;
    }
    if (!problem) {
        memcpy(node->text, name, strlen(name));
        node->has_changed = !exists || how & O_EMPTY;
        problem = open_node(p, node, how, NULL);
        if (problem < 0)
            node->has_changed = 0;
    }
    node_drop(node);
    return problem;
}

int64_t linux_open(struct program *p, int folder, uint64_t path, int how, uint32_t mode) {
    enum { WITHOUT_NAME = 020000000 };
    struct place place;
    if (!p->is_linux)
        return open_named(p, path, how);
    if (how & WITHOUT_NAME)
        return EOPNOTSUPP;
    int64_t problem = find_path(p, folder, path, (how & O_CREATE ? NEEDS_PARENT : 0) | (how & O_NO_LINK || (how & O_CREATE && how & O_NEW) ? TO_THE_LINK : 0), &place);
    const int kind = problem || !place.node ? 0 : place.node->mode & KIND;
    if (!problem && !place.node)
        problem = place.wants_folder ? EISDIR : place.folder->what ? EACCES
            : node_make(&place, PLAIN_FILE | (mode & 07777 & ~p->process->mask), &place.node);
    else if (!problem)
        problem = how & O_CREATE && how & O_NEW ? EEXIST : kind == LINK && !(how & O_PATH) ? ELOOP : how & O_FOLDER && kind != FOLDER ? ENOTDIR
            : kind == FOLDER && how & 3 && !(how & O_PATH) ? EISDIR : kind == SOCKET && !(how & O_PATH) ? ENXIO : 0;
    if (!problem && how & O_EMPTY && kind == PLAIN_FILE)
        problem = node_size(place.node, 0);
    if (!problem)
        problem = open_node(p, place.node, how, full_path(&place));
    place_end(&place);
    return problem;
}

// Facts about files.

static int64_t describe(struct program *p, const struct node *node, uint64_t to) {
    const uint64_t second = 1000000000;
    const uint64_t links = node->links + ((node->mode & KIND) == FOLDER);
    const uint64_t facts[18] = {
        node->is_temporary ? 2 : 1, node->number, links ? links : 1, node->mode | (uint64_t)node->owner << 32, node->group, node->device, node->size, PAGE,
        (node->mode & KIND) == PLAIN_FILE ? (node->size + SECTOR - 1) / SECTOR : 0, node->read_at / second, node->read_at % second,
        node->written_at / second, node->written_at % second, node->changed_at / second, node->changed_at % second,
    };
    return give(p, to, facts, sizeof facts);
}

static int64_t describe_named(struct program *p, uint64_t from, uint64_t to) {
    char name[NAME_ROOM];
    size_t size = 0;
    if (!copy_name(p, name, from) || (*name && !file_exists(name)))
        return ENOENT;
    if (*name && !may_use(p, name) && !p->is_compiler)
        return EACCES;
    if (*name)
        file_load(name, NULL, 0, &size);
    const struct node node = { .mode = *name ? PLAIN_FILE | 0644 : FOLDER | 0755, .size = size, .number = 1, .links = 1 };
    return describe(p, &node, to);
}

static int64_t look_at(struct program *p, int folder, uint64_t path, uint64_t to, int how) {
    enum { NO_LINK = 0x100, EMPTY_PATH = 0x1000 };
    struct place place;
    if (!p->is_linux)
        return describe_named(p, path, to);
    if (how & EMPTY_PATH && gets(p, path, 1) && !*(const char *)path) {
        const struct handle *h = handle_of(p, folder);
        return folder == HERE ? describe(p, p->process->folder, to) : !h ? EBADF : describe(p, h->node, to);
    }
    int64_t problem = find_path(p, folder, path, how & NO_LINK ? TO_THE_LINK : 0, &place);
    if (!problem)
        problem = describe(p, place.node, to);
    place_end(&place);
    return problem;
}

static int64_t look_at_open(struct program *p, uint64_t number, uint64_t to) {
    const struct handle *h = handle_of(p, number);
    const struct node unnamed = { .mode = 0600, .links = 1, .number = 1, .is_temporary = 1 };
    return h ? describe(p, h->node ? h->node : &unnamed, to) : EBADF;
}

static int64_t list_folder(struct program *p, struct handle *h, uint64_t to, size_t room) {
    struct line {
        uint64_t number, next;
        uint16_t size;
        uint8_t kind;
        char name[];
    } __attribute__((packed));
    size_t done = 0;
    if (!h->node || (h->node->mode & KIND) != FOLDER)
        return ENOTDIR;
    if (!sets(p, to, room))
        return EFAULT;
    const struct entry *entry = h->node->first;
    for (;;) {
        char name[NAME_MOST + 1] = ".";
        uint32_t mode = FOLDER;
        uint64_t number = h->node->number, next = h->at + 1;
        if (h->at == 1) {
            name[1] = '.';
        } else if (h->at > 1 && h->node->what) {
            if (!proc_list(h->node, h->at - 2, name, &mode))
                break;
            number = next;
        } else if (h->at > 1) {
            while (entry && entry->number + 1 < h->at)
                entry = entry->next;
            if (!entry)
                break;
            memcpy(name, entry->name, entry->length + 1);
            mode = entry->node->mode;
            number = entry->node->number;
            next = entry->number + 2;
        }
        const size_t length = strlen(name), size = (sizeof(struct line) + length + 1 + 7) / 8 * 8;
        if (done + size > room)
            return done ? (int64_t)done : EINVAL;
        struct line *line = (struct line *)(to + done);
        line->number = number;
        line->next = next;
        line->size = size;
        line->kind = mode >> 12 & 15;
        memcpy(line->name, name, length + 1);
        done += size;
        h->at = next;
    }
    return done;
}

static int64_t read_link(struct program *p, int folder, uint64_t path, uint64_t to, size_t room) {
    struct place place;
    if (!p->is_linux)
        return EINVAL;
    int64_t problem = find_path(p, folder, path, TO_THE_LINK, &place);
    if (!problem && (place.node->mode & KIND) != LINK)
        problem = EINVAL;
    if (!problem) {
        const size_t length = strlen(place.node->text), size = length < room ? length : room;
        problem = give(p, to, place.node->text, size);
        problem = problem ? problem : (int64_t)size;
    }
    place_end(&place);
    return problem;
}

static int64_t may_open(struct program *p, int folder, uint64_t path, int wants) {
    enum { TO_RUN = 1 };
    struct place place;
    if (!p->is_linux) {
        char name[NAME_ROOM];
        return !copy_name(p, name, path) || (*name && !file_exists(name)) ? ENOENT : !*name || may_use(p, name) ? 0 : EACCES;
    }
    int64_t problem = find_path(p, folder, path, 0, &place);
    if (!problem && wants & TO_RUN && (place.node->mode & KIND) != FOLDER && !(place.node->mode & 0111))
        problem = EACCES;
    place_end(&place);
    return problem;
}

// Changes of names.

static int64_t make(struct program *p, int folder, uint64_t path, uint32_t mode, uint32_t device) {
    struct place place;
    struct node *node;
    if (!p->is_linux)
        return EACCES;
    int64_t problem = find_path(p, folder, path, NEEDS_PARENT | TO_THE_LINK, &place);
    if (!problem)
        problem = place.node ? EEXIST : place.folder->what ? EACCES : node_make(&place, mode & ~(p->process->mask & 0777), &node);
    if (!problem) {
        node->device = device;
        node_drop(node);
    }
    place_end(&place);
    return problem;
}

static int64_t make_link(struct program *p, uint64_t target, int folder, uint64_t path) {
    struct place place;
    struct node *node;
    int64_t problem;
    if (!p->is_linux)
        return EACCES;
    const char *text = path_from(p, target, &problem);
    const size_t length = problem ? 0 : strlen(text);
    char *copy = length ? memory_take_small(length + 1) : NULL;
    if (!copy)
        return problem ? problem : length ? ENOMEM : ENOENT;
    memcpy(copy, text, length);
    problem = find_path(p, folder, path, NEEDS_PARENT | TO_THE_LINK, &place);
    if (!problem)
        problem = place.node ? EEXIST : place.folder->what ? EACCES : node_make(&place, LINK | 0777, &node);
    if (!problem) {
        node->text = copy;
        node->size = length;
        node_drop(node);
    } else {
        memory_give_back_small(copy);
    }
    place_end(&place);
    return problem;
}

static int64_t add_link(struct program *p, int from, uint64_t old, int folder, uint64_t path, int how) {
    enum { FOLLOWS = 0x400, EMPTY_PATH = 0x1000 };
    struct place place, to = { 0 };
    if (!p->is_linux)
        return EACCES;
    int64_t problem = 0;
    memset(&place, 0, sizeof place);
    if (how & EMPTY_PATH && gets(p, old, 1) && !*(const char *)old) {
        const struct handle *h = handle_of(p, from);
        if (!h || !h->node)
            return EBADF;
        place.node = h->node;
        place.node->users++;
    } else {
        problem = find_path(p, from, old, how & FOLLOWS ? 0 : TO_THE_LINK, &place);
    }
    if (!problem)
        problem = find_path(p, folder, path, NEEDS_PARENT | TO_THE_LINK, &to);
    if (!problem)
        problem = to.node ? EEXIST : to.folder->what ? EACCES : (place.node->mode & KIND) == FOLDER ? EPERM : place.node->is_temporary ? EXDEV
            : node_link(to.folder, to.name, place.node);
    place_end(&place);
    place_end(&to);
    return problem;
}

static int64_t delete(struct program *p, int folder, uint64_t path, int is_folder) {
    struct place place;
    if (!p->is_linux) {
        char name[NAME_ROOM];
        if (!copy_name(p, name, path) || !file_exists(name))
            return ENOENT;
        return !may_use(p, name) ? EACCES : file_delete(name, 0) ? EIO : 0;
    }
    int64_t problem = find_path(p, folder, path, TO_THE_LINK, &place);
    if (!problem)
        problem = place.node == tree_root || same(place.name, ".") ? EBUSY : same(place.name, "..") ? ENOTEMPTY : place.folder->what || place.node->what ? EPERM
            : is_folder && (place.node->mode & KIND) != FOLDER ? ENOTDIR : !is_folder && (place.node->mode & KIND) == FOLDER ? EISDIR
            : place.node->first ? ENOTEMPTY : node_unlink(place.folder, place.name);
    place_end(&place);
    return problem;
}

static int64_t rename(struct program *p, int from, uint64_t old, int folder, uint64_t path, int how) {
    enum { KEEP_OTHER = 1 };
    struct place place, to = { 0 };
    if (!p->is_linux) {
        char name[NAME_ROOM], new[NAME_ROOM];
        if (!copy_name(p, name, old) || !copy_name(p, new, path))
            return ENOENT;
        return !may_use(p, name) || !may_use(p, new) ? EACCES : file_move(name, new, 0) ? ENOENT : 0;
    }
    if (how & ~KEEP_OTHER)
        return EINVAL;
    int64_t problem = find_path(p, from, old, TO_THE_LINK, &place);
    if (!problem)
        problem = find_path(p, folder, path, NEEDS_PARENT | TO_THE_LINK, &to);
    if (!problem && (place.node->what || to.folder->what || same(place.name, ".") || same(place.name, "..")))
        problem = EBUSY;
    const int is_folder = !problem && (place.node->mode & KIND) == FOLDER;
    for (const struct node *node = to.folder; is_folder && !problem && node && node != tree_root; node = node->parent)
        if (node == place.node)
            problem = EINVAL;
    if (!problem && to.node == place.node) {
        place_end(&place);
        place_end(&to);
        return 0;
    }
    if (!problem && to.node)
        problem = how & KEEP_OTHER ? EEXIST : is_folder && (to.node->mode & KIND) != FOLDER ? ENOTDIR : !is_folder && (to.node->mode & KIND) == FOLDER ? EISDIR
            : to.node->first ? ENOTEMPTY : node_unlink(to.folder, to.name);
    if (!problem && !to.folder->links && to.folder != tree_root)
        problem = ENOENT;
    if (!problem)
        problem = node_link(to.folder, to.name, place.node);
    if (!problem) {
        node_unlink(place.folder, place.name);
        if (is_folder)
            place.node->parent = to.folder;
    }
    place_end(&place);
    place_end(&to);
    return problem;
}

// What's known about a file, other than what's in it.

static struct node *node_at(struct program *p, int folder, uint64_t path, int how, int64_t *problem) {  // with one user more
    enum { NO_LINK = 0x100, EMPTY_PATH = 0x1000 };
    struct place place;
    if (!path || (how & EMPTY_PATH && gets(p, path, 1) && !*(const char *)path)) {
        const struct handle *h = handle_of(p, folder);
        *problem = h && h->node ? 0 : EBADF;
        if (*problem)
            return NULL;
        h->node->users++;
        return h->node;
    }
    *problem = p->is_linux ? find_path(p, folder, path, how & NO_LINK ? TO_THE_LINK : 0, &place) : EACCES;
    if (*problem)
        return NULL;
    place.node->users++;
    struct node *node = place.node;
    place_end(&place);
    return node;
}

static int64_t change_mode(struct program *p, int folder, uint64_t path, uint32_t mode) {
    int64_t problem;
    struct node *node = node_at(p, folder, path, 0, &problem);
    if (!node)
        return p->is_linux ? problem : 0;
    node->mode = (node->mode & KIND) | (mode & 07777);
    node_touch(node, 0);
    node_drop(node);
    return 0;
}

static int64_t change_owner(struct program *p, int folder, uint64_t path, uint32_t owner, uint32_t group, int how) {
    int64_t problem;
    struct node *node = node_at(p, folder, path, how, &problem);
    if (!node)
        return p->is_linux ? problem : 0;
    node->owner = owner == (uint32_t)-1 ? node->owner : owner;
    node->group = group == (uint32_t)-1 ? node->group : group;
    node_touch(node, 0);
    node_drop(node);
    return 0;
}

static int64_t change_times(struct program *p, int folder, uint64_t path, uint64_t times, uint64_t per_second, int how) {
    enum { NOW = 0x3fffffff, AS_IT_IS = 0x3ffffffe };
    int64_t problem;
    if (times && !gets(p, times, 32))
        return EFAULT;
    struct node *node = node_at(p, folder, path, how, &problem);
    if (!node)
        return p->is_linux ? problem : 0;
    const uint64_t now = time_now();
    for (int i = 0; i < 2; i++) {
        const uint64_t *time = times ? (const uint64_t *)times + 2 * i : NULL;
        uint64_t *to = i ? &node->written_at : &node->read_at;
        const int is_exact = per_second == 1000000000;
        if (!time || (is_exact && time[1] == NOW))
            *to = now;
        else if (!is_exact || time[1] != AS_IT_IS)
            *to = time[0] * 1000000000 + time[1] * (1000000000 / per_second);
    }
    node_touch(node, 0);
    node_drop(node);
    return 0;
}

static int64_t tell_space(struct program *p, uint64_t to) {
    uint64_t all, left;
    tree_space(&all, &left);
    const uint64_t facts[15] = { 0xef53, PAGE, all, left, left, 1 << 20, 1 << 19, 1, NAME_MOST, PAGE };
    return give(p, to, facts, sizeof facts);
}

static int64_t tell_folder(struct program *p, uint64_t to, size_t room) {
    static char text[PATH_ROOM];
    const char *at = p->is_linux ? path_of(p->process->folder, text + 1, text + sizeof text - 1) : "/";
    const size_t size = strlen(at) + 1;
    if (size > room)
        return ERANGE;
    const int64_t problem = give(p, to, at, size);
    return problem ? problem : (int64_t)size;
}

static int64_t go_to(struct program *p, struct node *node) {
    if (!node || (node->mode & KIND) != FOLDER)
        return ENOTDIR;
    node->users++;
    node_drop(p->process->folder);
    p->process->folder = node;
    return 0;
}

// Reading and writing.

static int64_t read(struct program *p, uint64_t number, uint64_t to, uint64_t size) {
    struct handle *h = handle_of(p, number);
    if (!h || !h->may_read || h->flags & O_PATH)
        return EBADF;
    if (h->node && (h->node->mode & KIND) == FOLDER)
        return EISDIR;
    if (!h->kind->read)
        return EINVAL;
    if (h->kind == &file_kind) {
        const uint64_t left = h->at < h->node->size ? h->node->size - h->at : 0;
        size = size < left ? size : left;
    }
    size = size < 1 << 30 ? size : 1 << 30;
    if (size && !sets(p, to, size))
        return EFAULT;
    h->users++;
    const int64_t answer = h->kind->read(p, h, (void *)to, size, !(h->flags & O_NO_WAIT));
    handle_drop(h);
    return answer;
}

static int64_t write(struct program *p, uint64_t number, uint64_t from, uint64_t size) {
    struct handle *h = handle_of(p, number);
    if (!h || !h->may_write || h->flags & O_PATH)
        return EBADF;
    if (!h->kind->write)
        return EINVAL;
    size = size < 1 << 30 ? size : 1 << 30;
    if (size && !gets(p, from, size))
        return EFAULT;
    h->users++;
    const int64_t answer = h->kind->write(p, h, (const void *)from, size, !(h->flags & O_NO_WAIT));
    handle_drop(h);
    return answer;
}

// Reads or writes several pieces after each other.
static int64_t many(struct program *p, int64_t (*one)(struct program *, uint64_t, uint64_t, uint64_t), uint64_t number, uint64_t list, uint64_t count) {
    int64_t all = 0;
    if (count > 1024)
        return EINVAL;
    if (count && !gets(p, list, count * 16))
        return EFAULT;
    for (const uint64_t *piece = (const uint64_t *)list; count--; piece += 2) {
        if (!piece[1])
            continue;
        const struct handle *h = handle_of(p, number);
        if (all && one == read && h && h->kind != &file_kind && h->kind->ready && !(h->kind->ready(p, (struct handle *)h) & CAN_READ))
            break;  // it has something already, so it doesn't wait for more
        const int64_t size = one(p, number, piece[0], piece[1]);
        if (size < 0)
            return all ? all : size;
        all += size;
        if ((uint64_t)size < piece[1])
            break;
    }
    return all;
}

// The same at a certain place in a file.
static int64_t at_place(struct program *p, int writes, int is_list, const uint64_t *a) {
    struct handle *h = handle_of(p, a[0]);
    if (!h)
        return EBADF;
    if (h->kind != &file_kind)
        return ESPIPE;
    if ((int64_t)a[3] < 0)
        return EINVAL;
    const uint64_t before = h->at;
    const int flags = h->flags;
    h->at = a[3];
    h->flags &= ~O_APPEND;
    h->users++;
    const int64_t answer = is_list ? many(p, writes ? write : read, a[0], a[1], a[2]) : (writes ? write : read)(p, a[0], a[1], a[2]);
    h->at = before;
    h->flags = flags;
    handle_drop(h);
    return answer;
}

static int64_t send_file(struct program *p, uint64_t to, uint64_t from, uint64_t place, uint64_t size) {
    struct handle *in = handle_of(p, from), *out = handle_of(p, to);
    if (!in || !out || !in->may_read || !out->may_write)
        return EBADF;
    if (in->kind != &file_kind || !out->kind->write || (place && !sets(p, place, 8)))
        return in->kind != &file_kind || !out->kind->write ? EINVAL : EFAULT;
    uint8_t *data = memory_take(16 * PAGE);
    if (!data)
        return ENOMEM;
    in->users++;
    out->users++;
    uint64_t at = place ? *(const uint64_t *)place : in->at, done = 0;
    int64_t problem = 0;
    while (done < size) {
        const int64_t some = node_read(in->node, at, data, size - done < 16 * PAGE ? size - done : 16 * PAGE);
        if (some <= 0) {
            problem = some;
            break;
        }
        const int64_t sent = out->kind->write(p, out, data, some, !(out->flags & O_NO_WAIT));
        if (sent <= 0) {
            problem = sent;
            break;
        }
        at += sent;
        done += sent;
        if (sent < some)
            break;
    }
    if (place)
        give(p, place, &at, 8);
    else
        in->at = at;
    handle_drop(in);
    handle_drop(out);
    memory_give_back(data);
    return done ? (int64_t)done : problem;
}

static int64_t seek(struct program *p, uint64_t number, int64_t to, uint64_t from) {
    struct handle *h = handle_of(p, number);
    if (!h)
        return EBADF;
    if (h->kind != &file_kind)  // a window doesn't have places
        return h->kind == &letters_kind ? 0 : ESPIPE;
    if (from == 3 || from == 4)  // the next part with something in it, or without. Files don't have any of those
        return (uint64_t)to >= h->node->size ? ENXIO : (int64_t)(h->at = from == 3 ? (uint64_t)to : h->node->size);
    to += from == 1 ? (int64_t)h->at : from == 2 ? (int64_t)h->node->size : 0;
    if (from > 2 || to < 0)
        return EINVAL;
    return h->at = to;
}

static int64_t set_size(struct program *p, uint64_t number, uint64_t size) {
    struct handle *h = handle_of(p, number);
    return !h ? EBADF : h->kind != &file_kind || !h->may_write || (h->node->mode & KIND) != PLAIN_FILE ? EINVAL : node_size(h->node, size);
}

static int64_t change_handle(struct program *p, uint64_t number, uint64_t what, uint64_t to) {
    enum { COPY = 0, TELL_CLOSES, SET_CLOSES, TELL, CHANGE, TELL_LOCK, LOCK, LOCK_AND_WAIT, SET_OWNER, TELL_OWNER, TELL_LOCK_TOO = 36, LOCK_TOO, LOCK_TOO_AND_WAIT,
           COPY_CLOSES = 1030, SET_ROOM, TELL_ROOM, SEAL, TELL_SEALS };
    struct table *table = p->process->table;
    struct handle *h = handle_of(p, number);
    if (!h)
        return EBADF;
    switch (what) {
    case COPY: case COPY_CLOSES:
        if (to >= HANDLES)
            return EINVAL;
        h->users++;
        return handle_add(p, h, to, what == COPY_CLOSES);
    case TELL_CLOSES: return table->closes[number];
    case SET_CLOSES:
        table->closes[number] = to & 1;
        return 0;
    case TELL: return h->flags;
    case CHANGE:
        h->flags = (h->flags & ~(O_APPEND | O_NO_WAIT)) | (to & (O_APPEND | O_NO_WAIT));
        return 0;
    case TELL_LOCK: case TELL_LOCK_TOO:
        if (!sets(p, to, 2))
            return EFAULT;
        *(uint16_t *)to = 2;          // nobody has locked it
        return 0;
    case LOCK: case LOCK_AND_WAIT: case LOCK_TOO: case LOCK_TOO_AND_WAIT: case SET_OWNER: case SEAL: case TELL_SEALS: case TELL_OWNER: return 0;
    case SET_ROOM: case TELL_ROOM: return PIPE_ROOM;
    }
    return EINVAL;
}

static int64_t copy_number(struct program *p, uint64_t from, uint64_t to, int closes) {
    struct table *table = p->process->table;
    struct handle *h = handle_of(p, from);
    if (!h || to >= HANDLES)
        return EBADF;
    if (from == to)
        return to;
    struct handle *before = table->at[to];
    h->users++;
    table->at[to] = h;
    table->closes[to] = closes != 0;
    handle_drop(before);
    return to;
}

static int64_t close(struct program *p, uint64_t number) {
    struct handle *h = handle_of(p, number);
    if (!h)
        return EBADF;
    p->process->table->at[number] = NULL;
    p->process->table->closes[number] = 0;
    int64_t problem = 0;
    if (h->users == 1 && h->kind == &file_kind && h->node->users == 1 && h->node->text)
        problem = save_named(h->node);
    handle_drop(h);
    return problem;
}

static int64_t control(struct program *p, uint64_t number, uint64_t what, uint64_t to) {
    enum { HAS = 0x541b, NO_WAIT = 0x5421, STAYS = 0x5450, CLOSES = 0x5451 };
    struct handle *h = handle_of(p, number);
    if (!h)
        return EBADF;
    if (what == STAYS || what == CLOSES) {
        p->process->table->closes[number] = what == CLOSES;
        return 0;
    }
    if (what == NO_WAIT) {
        if (!gets(p, to, 4))
            return EFAULT;
        h->flags = *(const int *)to ? h->flags | O_NO_WAIT : h->flags & ~O_NO_WAIT;
        return 0;
    }
    if (what == HAS) {
        const int size = h->kind == &pipe_kind ? (int)h->node->pipe->size : h->kind == &file_kind ? (int)(h->node->size - h->at)
            : ready_now(p, number) & CAN_READ;
        return give(p, to, &size, sizeof size);
    }
    if (h->kind != &window_kind || (p->window->is_hidden && !number))
        return ENOTTY;
    return console_asks(p, what, to);
}

static int64_t map(struct program *p, const uint64_t *a) {
    enum { SHARED = 1, AT_THIS_PLACE = 0x10, WITHOUT_FILE = 0x20, ONLY_IF_FREE = 0x100000 };
    const int is_shared = a[3] & SHARED, rights = (a[2] & 1 ? MAY_READ : 0) | (a[2] & 2 ? MAY_READ | MAY_WRITE : 0) | (a[2] & 4 ? MAY_READ | MAY_RUN : 0);
    const int is_fixed = a[3] & (AT_THIS_PLACE | ONLY_IF_FREE);
    struct node *node = NULL;
    if (is_fixed && !a[0])
        return EINVAL;
    if (!(a[3] & WITHOUT_FILE)) {
        const struct handle *h = handle_of(p, a[4]);
        if (!h)
            return EBADF;
        if (h->kind == &letters_kind && h->node->device == DEVICE(1, 5))
            node = NULL;
        else if (h->kind != &file_kind || (h->node->mode & KIND) != PLAIN_FILE)
            return ENODEV;
        else if (!h->may_read || (is_shared && rights & MAY_WRITE && !h->may_write))
            return EACCES;
        else
            (node = h->node)->users++;
    } else if (is_shared) {  // several programs use this, so it's like a file
        node = node_new(PLAIN_FILE | 0600, 1);
        if (!node || node_size(node, a[1]))
            return ENOMEM;
    }
    const int64_t answer = space_map(p->space, is_fixed ? a[0] : 0, a[1], rights, is_shared, node, node && !(a[3] & WITHOUT_FILE) ? a[5] : 0);
    node_drop(node);
    return answer;
}

static int64_t make_in_memory(struct program *p, int how) {
    struct node *node = node_new(PLAIN_FILE | 0777, 1);
    struct handle *h = node ? handle_new(&file_kind, O_BOTH) : NULL;
    if (!h) {
        node_drop(node);
        return ENOMEM;
    }
    h->node = node;
    return handle_add(p, h, 0, how & 1);
}

// Some questions come with a time after which nobody needs the answer, and with signals that don't count until then.
static int64_t with_signals(struct program *p, uint64_t set) {
    if (!set)
        return 0;
    if (!gets(p, set, 8))
        return EFAULT;
    p->held_before = p->holds;
    p->has_held = 1;
    p->holds = *(const uint64_t *)set;
    return 0;
}

static void signals_back(struct program *p, int64_t answer) {
    if (p->has_held && answer != EINTR) {
        p->holds = p->held_before;
        p->has_held = 0;
    }
}

static uint64_t end_in(int milliseconds) {
    return milliseconds < 0 ? FOREVER : ticks + ((uint64_t)milliseconds * TICKS_PER_SECOND + 999) / 1000;
}

int64_t handles_ask(struct program *p, uint64_t what, const uint64_t *a) {
    struct handle *h;
    struct node *node;
    int64_t answer;
    uint64_t end = FOREVER;
    switch (what) {
    case 0: return read(p, a[0], a[1], a[2]);
    case 1: return write(p, a[0], a[1], a[2]);
    case 2: return linux_open(p, HERE, a[0], a[1], a[2]);
    case 3: return close(p, a[0]);
    case 4: return look_at(p, HERE, a[0], a[1], 0);
    case 5: return look_at_open(p, a[0], a[1]);
    case 6: return look_at(p, HERE, a[0], a[1], 0x100);
    case 7: return poll(p, a[0], a[1], end_in(a[2]));
    case 8: return seek(p, a[0], a[1], a[2]);
    case 9: return map(p, a);
    case 16: return control(p, a[0], a[1], a[2]);
    case 17: return at_place(p, 0, 0, a);
    case 18: return at_place(p, 1, 0, a);
    case 19: return many(p, read, a[0], a[1], a[2]);
    case 20: return many(p, write, a[0], a[1], a[2]);
    case 21: return may_open(p, HERE, a[0], a[1]);
    case 22: return make_pipe(p, a[0], 0);
    case 23: case 270:  // select
        if (a[4] && !gets(p, a[4], 16))
            return EFAULT;
        if (a[4])
            end = end_of((const uint64_t *)a[4], what == 23 ? 1000000 : 1000000000);
        answer = what == 23 || !a[5] ? 0 : !gets(p, a[5], 16) ? EFAULT : with_signals(p, *(const uint64_t *)a[5]);
        answer = answer ? answer : select(p, a[0], a + 1, end);
        if (what == 270)
            signals_back(p, answer);
        return answer;
    case 32:
        h = handle_of(p, a[0]);
        if (!h)
            return EBADF;
        h->users++;
        return handle_add(p, h, 0, 0);
    case 33: return copy_number(p, a[0], a[1], 0);
    case 40: return send_file(p, a[0], a[1], a[2], a[3]);
    case 72: return change_handle(p, a[0], a[1], a[2]);
    case 73: return handle_of(p, a[0]) ? 0 : EBADF;
    case 74: case 75: case 277: case 306:  // now it has to be on the disk
        h = handle_of(p, a[0]);
        return !h ? EBADF : h->kind != &file_kind ? EINVAL : p->is_linux ? tree_save() : save_named(h->node);
    case 76:
        node = node_at(p, HERE, a[0], 0, &answer);
        if (node)
            answer = (node->mode & KIND) != PLAIN_FILE ? EINVAL : node_size(node, a[1]);
        node_drop(node);
        return answer;
    case 77: return set_size(p, a[0], a[1]);
    case 79: return tell_folder(p, a[0], a[1]);
    case 80: case 81:
        node = node_at(p, what == 80 ? HERE : (int)a[0], what == 80 ? a[0] : 0, 0, &answer);
        if (node)
            answer = go_to(p, node);
        node_drop(node);
        return answer;
    case 82: return rename(p, HERE, a[0], HERE, a[1], 0);
    case 83: return make(p, HERE, a[0], FOLDER | (a[1] & 01777), 0);
    case 84: return delete(p, HERE, a[0], 1);
    case 85: return linux_open(p, HERE, a[0], O_CREATE | O_WRITE | O_EMPTY, a[1]);
    case 86: return add_link(p, HERE, a[0], HERE, a[1], 0);
    case 87: return delete(p, HERE, a[0], 0);
    case 88: return make_link(p, a[0], HERE, a[1]);
    case 89: return read_link(p, HERE, a[0], a[1], a[2]);
    case 90: return change_mode(p, HERE, a[0], a[1]);
    case 91: return change_mode(p, a[0], 0, a[1]);
    case 92: return change_owner(p, HERE, a[0], a[1], a[2], 0);
    case 93: return change_owner(p, a[0], 0, a[1], a[2], 0);
    case 94: return change_owner(p, HERE, a[0], a[1], a[2], 0x100);
    case 132:  // a whole number of seconds
        if (a[1]) {
            if (!gets(p, a[1], 16))
                return EFAULT;
            node = node_at(p, HERE, a[0], 0, &answer);
            if (node) {
                node->read_at = ((const uint64_t *)a[1])[0] * 1000000000;
                node->written_at = ((const uint64_t *)a[1])[1] * 1000000000;
                node_touch(node, 0);
            }
            node_drop(node);
            return answer;
        }
        return change_times(p, HERE, a[0], 0, 1000000, 0);
    case 133: case 259: {
        const uint64_t *b = what == 259 ? a + 1 : a;
        const uint32_t mode = b[1] & KIND ? b[1] : b[1] | PLAIN_FILE;
        return (mode & KIND) == FOLDER || (mode & KIND) == LINK ? EINVAL : make(p, what == 259 ? (int)a[0] : HERE, b[0], mode, b[2]);
    }
    case 137:
        node = node_at(p, HERE, a[0], 0, &answer);
        node_drop(node);
        return node ? tell_space(p, a[1]) : answer;
    case 138: return handle_of(p, a[0]) ? tell_space(p, a[1]) : EBADF;
    case 162: return tree_save();
    case 217:
        h = handle_of(p, a[0]);
        return h ? list_folder(p, h, a[1], (uint32_t)a[2]) : EBADF;
    case 221: return handle_of(p, a[0]) ? 0 : EBADF;
    case 213: case 291: return make_watch(p, what == 291 ? a[0] : 0);
    case 232: return watch(p, a[0], a[1], a[2], end_in(a[3]));
    case 233: return change_watch(p, a[0], a[1], a[2], a[3]);
    case 281:
        answer = with_signals(p, a[4]);
        answer = answer ? answer : watch(p, a[0], a[1], a[2], end_in(a[3]));
        signals_back(p, answer);
        return answer;
    case 235: return change_times(p, HERE, a[0], a[1], 1000000, 0);
    case 257: return linux_open(p, a[0], a[1], a[2], a[3]);
    case 258: return make(p, a[0], a[1], FOLDER | (a[2] & 01777), 0);
    case 260: return change_owner(p, a[0], a[1], a[2], a[3], a[4]);
    case 261: return change_times(p, a[0], a[1], a[2], 1000000, 0);
    case 262: return look_at(p, a[0], a[1], a[2], a[3]);
    case 263: return delete(p, a[0], a[1], a[2] & 0x200);
    case 264: case 316: return rename(p, a[0], a[1], a[2], a[3], what == 316 ? a[4] : 0);
    case 265: return add_link(p, a[0], a[1], a[2], a[3], a[4]);
    case 266: return make_link(p, a[0], a[1], a[2]);
    case 267: return read_link(p, a[0], a[1], a[2], a[3]);
    case 268: return change_mode(p, a[0], a[1], a[2]);
    case 269: case 439: return may_open(p, a[0], a[1], a[2]);
    case 271:  // poll
        if (a[2] && !gets(p, a[2], 16))
            return EFAULT;
        if (a[2])
            end = end_of((const uint64_t *)a[2], 1000000000);
        answer = with_signals(p, a[3]);
        answer = answer ? answer : poll(p, a[0], a[1], end);
        signals_back(p, answer);
        return answer;
    case 280: return change_times(p, a[0], a[1], a[2], 1000000000, a[3]);
    case 284: case 290: return make_event(p, a[0], what == 290 ? a[1] : 0);
    case 285:  // room for a file
        h = handle_of(p, a[0]);
        return !h ? EBADF : h->kind != &file_kind || !h->may_write ? EINVAL : a[1] & ~1ull ? EOPNOTSUPP
            : a[1] || a[2] + a[3] <= h->node->size ? 0 : node_size(h->node, a[2] + a[3]);
    case 292: return a[0] == a[1] ? EINVAL : copy_number(p, a[0], a[1], a[2] & O_CLOSES);
    case 293: return make_pipe(p, a[0], a[1]);
    case 295: return at_place(p, 0, 1, a);
    case 296: return at_place(p, 1, 1, a);
    case 319: return make_in_memory(p, a[1]);
    case 436:
        for (uint64_t i = a[0]; i <= a[1] && i < HANDLES; i++)
            if (a[2] & 4)
                p->process->table->closes[i] = p->process->table->at[i] != NULL;
            else
                close(p, i);
        return 0;
    }
    return ENOSYS;
}
