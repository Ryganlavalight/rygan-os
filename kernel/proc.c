// The folder /proc: Linux programs like ps and top look up there what's running and how the PC is doing. Nothing in there is on the
// disk. Each file is only made when someone opens it.
#include "linux.h"

enum { PID = PROC_ROOT + 1, OPEN_FILES, OPEN_FILE, THREADS, TEXT, LINK_TO_SELF, PROGRAM_FILE, CURRENT_FOLDER };

static char text[32 << 10];           // nobody else gets a turn while someone uses it
static size_t length;

static void add(const char *what) {
    const size_t size = strlen(what), left = sizeof text - 1 - length;
    memcpy(text + length, what, size < left ? size : left);
    length += size < left ? size : left;
}

static void add_number(uint64_t number, const char *after) {
    char room[32];
    room[31] = 0;
    add(digits(room + 31, number, 10));
    add(after);
}

static void add_memory(const char *name, uint64_t bytes) {
    add(name);
    add_number(bytes / 1024, " kB\n");
}

static void meminfo(const struct process *c) {
    (void)c;
    add_memory("MemTotal:       ", memory_total);
    add_memory("MemFree:        ", memory_left);
    add_memory("MemAvailable:   ", memory_left);
    add_memory("Buffers:        ", 0);
    add_memory("Cached:         ", 0);
    add_memory("SwapTotal:      ", 0);
    add_memory("SwapFree:       ", 0);
}

static void stat(const struct process *c) {
    (void)c;
    const uint64_t idle = (idle_cycles >> 10) * ticks / ((cycles() >> 10) + 1), busy = ticks > idle ? ticks - idle : 0;
    for (int i = 0; i < 2; i++) {
        add(i ? "cpu0 " : "cpu  ");
        add_number(busy, " 0 0 ");
        add_number(ticks - busy, " 0 0 0 0 0 0\n");
    }
    add("intr 0\nctxt 0\nbtime ");
    add_number(time_now() / 1000000000 - ticks / TICKS_PER_SECOND, "\nprocesses 1\nprocs_running 1\nprocs_blocked 0\n");
}

static void uptime_file(const struct process *c) {
    (void)c;
    add_number(ticks / TICKS_PER_SECOND, ".");
    add_number(ticks % TICKS_PER_SECOND + TICKS_PER_SECOND, " ");
    text[length - 4] = '.';           // so that there are always two digits after it
    memmove(text + length - 4, text + length - 3, 3);
    text[--length] = 0;
    add_number(ticks / TICKS_PER_SECOND, ".00\n");
}

static void loadavg(const struct process *c) {
    (void)c;
    add("0.00 0.00 0.00 1/1 1\n");
}

static void cpuinfo(const struct process *c) {
    (void)c;
    uint32_t name[13] = { 0 }, maker[4] = { 0 }, a = 0, d, x;
    asm volatile("cpuid" : "+a"(a), "=b"(maker[0]), "=c"(maker[2]), "=d"(maker[1]));
    for (int i = 0; i < 3; i++) {
        a = 0x80000002 + i;
        asm volatile("cpuid" : "+a"(a), "=b"(name[4 * i + 1]), "=c"(name[4 * i + 2]), "=d"(name[4 * i + 3]));
        name[4 * i] = a;
    }
    a = 1;
    asm volatile("cpuid" : "+a"(a), "=c"(x), "=d"(d) : : "rbx");
    add("processor\t: 0\nvendor_id\t: ");
    add((const char *)maker);
    add("\nmodel name\t: ");
    add((const char *)name);
    add("\ncpu cores\t: 1\nflags\t\t: fpu tsc cx8 cmov fxsr sse sse2 syscall lm\n\n");
}

static void mounts(const struct process *c) {
    (void)c;
    add("rygan / ext4 rw 0 0\nproc /proc proc rw 0 0\n");
}

static void version(const struct process *c) {
    (void)c;
    add("Linux version 6.1.0 (RYGAN " VERSION ")\n");
}

static void filesystems(const struct process *c) {
    (void)c;
    add("nodev\tproc\n\text4\n");
}

static char state_of(const struct process *c) {
    return c->is_done ? 'Z' : c->is_stopped ? 'T' : c == job_program()->process ? 'R' : 'S';
}

static uint64_t size_of(const struct process *c) {  // all of its areas, in bytes
    uint64_t size = 0;
    for (const struct area *area = c->space ? c->space->areas : NULL; area; area = area->next)
        size += area->end - area->start;
    return size;
}

static void pid_stat(const struct process *c) {
    const char state[] = { state_of(c), ' ', 0 };
    add_number(c->pid, " (");
    add(c->name);
    add(") ");
    add(state);
    add_number(c->parent ? c->parent->pid : 0, " ");
    add_number(c->group, " ");
    add_number(c->session, " 1025 ");
    add_number(c->window ? c->window->group : 0, " 0 0 0 0 0 ");
    add_number(c->used, " 0 ");
    add_number(c->used_by_children, " 0 20 0 ");
    add_number(c->threads, " 0 ");
    add_number(c->began, " ");
    add_number(size_of(c), " ");
    add_number(c->space ? c->space->pages : 0, " 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n");
}

static void pid_statm(const struct process *c) {
    add_number(size_of(c) / PAGE, " ");
    add_number(c->space ? c->space->pages : 0, " 0 0 0 0 0\n");
}

static void pid_status(const struct process *c) {
    const char state[] = { state_of(c), '\n', 0 };
    add("Name:\t");
    add(c->name);
    add("\nState:\t");
    add(state);
    add("Tgid:\t");
    add_number(c->pid, "\nPid:\t");
    add_number(c->pid, "\nPPid:\t");
    add_number(c->parent ? c->parent->pid : 0, "\nUid:\t0\t0\t0\t0\nGid:\t0\t0\t0\t0\n");
    add_memory("VmSize:\t", size_of(c));
    add_memory("VmRSS:\t", (c->space ? c->space->pages : 0) * PAGE);
    add("Threads:\t");
    add_number(c->threads, "\n");
}

static void pid_cmdline(const struct process *c) {
    const size_t size = c->words_size < sizeof text ? c->words_size : sizeof text;
    if (c->words)
        memcpy(text, c->words, size);
    length = c->words ? size : 0;
}

static void pid_comm(const struct process *c) {
    add(c->name);
    add("\n");
}

static void pid_maps(const struct process *c) {
    for (const struct area *area = c->space ? c->space->areas : NULL; area; area = area->next) {
        char number[20] = "";
        number[19] = 0;
        add(digits(number + 19, area->start, 16));
        add("-");
        add(digits(number + 19, area->end, 16));
        add(area->rights & MAY_READ ? " r" : " -");
        add(area->rights & MAY_WRITE ? "w" : "-");
        add(area->rights & MAY_RUN ? "x" : "-");
        add(area->is_shared ? "s 00000000 00:00 0\n" : "p 00000000 00:00 0\n");
    }
}

static void nothing(const struct process *c) {
    (void)c;
}

static const struct {
    const char *name;
    void (*write)(const struct process *c);
} texts[] = {
    { "meminfo", meminfo }, { "stat", stat }, { "uptime", uptime_file }, { "loadavg", loadavg }, { "cpuinfo", cpuinfo }, { "mounts", mounts },
    { "version", version }, { "filesystems", filesystems },
}, pid_texts[] = {
    { "stat", pid_stat }, { "statm", pid_statm }, { "status", pid_status }, { "cmdline", pid_cmdline }, { "comm", pid_comm }, { "maps", pid_maps },
    { "mounts", mounts }, { "environ", nothing },
};
#define COUNT(list) (sizeof list / sizeof *list)
static const char *const pid_others[] = { "exe", "cwd", "fd", "task" };

static struct node *make(uint32_t mode, int pid, int what) {
    struct node *node = node_new(mode, 1);
    if (node) {
        node->pid = pid;
        node->what = what;
        node->parent = node_entry(tree_root, "proc") ? node_entry(tree_root, "proc")->node : NULL;
    }
    return node;
}

static struct node *make_text(void (*write)(const struct process *), const struct process *c) {
    struct node *node = make(PLAIN_FILE | 0444, c ? c->pid : 0, TEXT);
    length = 0;
    memset(text, 0, sizeof text);
    write(c);
    if (node)
        node_write(node, 0, text, length);
    return node;
}

static struct node *make_link(const char *target, int pid, int what, int number) {
    struct node *node = make(LINK | 0777, pid, what);
    if (!node)
        return NULL;
    node->device = number;
    node->size = strlen(target);
    node->text = memory_take_small(node->size + 1);
    if (node->text) {
        memcpy(node->text, target, node->size);
        return node;
    }
    node_drop(node);
    return NULL;
}

static int number_of(const char *name) {  // or -1
    int number = 0;
    for (const char *at = name; *at; at++) {
        if (*at < '0' || *at > '9' || number > 1 << 24)
            return -1;
        number = number * 10 + *at - '0';
    }
    return *name ? number : -1;
}

static struct node *find_open(const struct process *c, const char *name) {
    const int number = number_of(name);
    const struct handle *h = number >= 0 && number < HANDLES && c->table ? c->table->at[number] : NULL;
    if (!h)
        return NULL;
    length = 0;
    memset(text, 0, 64);
    add(!h->node ? "anon_inode:[event" : (h->node->mode & KIND) == PIPE ? "pipe:[" : (h->node->mode & KIND) == SOCKET ? "socket:[" : "/memory:[");
    add_number(h->node ? h->node->number : 0, "]");
    return make_link(h->path ? h->path : text, c->pid, OPEN_FILE, number);
}

struct node *proc_find(struct node *folder, const char *name) {
    char where[1024];
    const struct process *c = process_find(folder->what == PROC_ROOT ? number_of(name) : folder->pid);
    if (folder->what == PROC_ROOT) {
        char number[16];
        number[15] = 0;
        if (same(name, "self"))
            return make_link(digits(number + 15, job_program() && job_program()->process ? job_program()->process->pid : 0, 10), 0, LINK_TO_SELF, 0);
        for (size_t i = 0; i < COUNT(texts); i++)
            if (same(texts[i].name, name))
                return make_text(texts[i].write, NULL);
        return c ? make(FOLDER | 0555, c->pid, PID) : NULL;
    }
    if (!c)
        return NULL;
    if (folder->what == OPEN_FILES)
        return find_open(c, name);
    if (folder->what == THREADS)
        return number_of(name) == c->pid ? make(FOLDER | 0555, c->pid, PID) : NULL;
    if (folder->what != PID)
        return NULL;
    for (size_t i = 0; i < COUNT(pid_texts); i++)
        if (same(pid_texts[i].name, name))
            return make_text(pid_texts[i].write, c);
    return same(name, "exe") ? make_link(c->path ? c->path : "", c->pid, PROGRAM_FILE, 0) : same(name, "cwd") ? make_link(c->folder ? path_of(c->folder, where + 1, where + sizeof where - 1) : "", c->pid, CURRENT_FOLDER, 0)
        : same(name, "fd") ? make(FOLDER | 0555, c->pid, OPEN_FILES) : same(name, "task") ? make(FOLDER | 0555, c->pid, THREADS) : NULL;
}

struct node *proc_behind(const struct node *link) {
    const struct process *c = process_find(link->pid);
    const struct handle *h = c && link->what == OPEN_FILE && c->table ? c->table->at[link->device] : NULL;
    struct node *node = h ? h->node : c && link->what == PROGRAM_FILE ? c->file : c && link->what == CURRENT_FOLDER ? c->folder : NULL;
    if (node)
        node->users++;
    return node;
}

static void copy(char *to, const char *from) {
    memcpy(to, from, strlen(from) + 1);
}

size_t proc_list(struct node *folder, size_t number, char *name, uint32_t *mode) {
    const struct process *c = process_find(folder->pid);
    char room[16];
    room[15] = 0;
    *mode = PLAIN_FILE;
    if (folder->what == PROC_ROOT) {
        if (number < COUNT(texts)) {
            copy(name, texts[number].name);
            return 1;
        }
        number -= COUNT(texts);
        if (!number--) {
            copy(name, "self");
            *mode = LINK;
            return 1;
        }
        *mode = FOLDER;
        for (c = processes; c && number; c = c->next)
            number--;
        if (c)
            copy(name, digits(room + 15, c->pid, 10));
        return c != NULL;
    }
    if (!c)
        return 0;
    if (folder->what == OPEN_FILES) {
        *mode = LINK;
        for (int i = 0; c->table && i < HANDLES; i++)
            if (c->table->at[i] && !number--) {
                copy(name, digits(room + 15, i, 10));
                return 1;
            }
        return 0;
    }
    if (folder->what == THREADS) {
        *mode = FOLDER;
        if (!number)
            copy(name, digits(room + 15, c->pid, 10));
        return !number;
    }
    if (number < COUNT(pid_texts)) {
        copy(name, pid_texts[number].name);
        return 1;
    }
    number -= COUNT(pid_texts);
    if (number >= COUNT(pid_others))
        return 0;
    *mode = number < 2 ? LINK : FOLDER;
    copy(name, pid_others[number]);
    return 1;
}
