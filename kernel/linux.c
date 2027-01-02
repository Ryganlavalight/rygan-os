// Standard programs: most open-source programs only need a system that answers like Linux does. This gives the answers, or asks
// the files that do. So programs for Linux run without any change. There are two kinds of them. Those from RYGAN's store or from
// its compiler run on their own, and only get at the files that you name. Those in the Linux window can start each other, but all
// that they see is the Linux folder (tree.c).
//   space.c    their memory
//   process.c  how they start and end
//   signals.c  what they tell each other, and what Ctrl+C does
//   handles.c  their files, pipes and folders
//   console.c  what they can do with their window
//   proc.c     where they can look up what's running
// shortcut: everyone in the Linux folder is its administrator, so the rights of files only say what can run
#include "linux.h"

int gets(struct program *p, uint64_t from, uint64_t size) {
    return space_ready(p->space, from, size, 0);
}

int sets(struct program *p, uint64_t to, uint64_t size) {
    return space_ready(p->space, to, size, 1);
}

int64_t give(struct program *p, uint64_t to, const void *from, size_t size) {
    if (!sets(p, to, size))
        return EFAULT;
    memcpy((void *)to, from, size);
    return 0;
}

int copy_text(struct program *p, char *to, uint64_t from, size_t room) {
    for (size_t i = 0; i < room; i++) {
        if ((!i || (from + i) % PAGE == 0) && !gets(p, from + i, 1))
            return 0;
        to[i] = ((const char *)from)[i];
        if (!to[i])
            return 1;
    }
    return 0;
}

static char host[65] = "rygan";

static int64_t tell_name(struct program *p, uint64_t to) {
    char names[6][65] = { "Linux", "", "6.1.0", "#1 RYGAN " VERSION, "x86_64", "(none)" };
    memcpy(names[1], host, sizeof host);
    return give(p, to, names, sizeof names);
}

static int64_t set_host(struct program *p, uint64_t from, size_t size) {
    if (size >= sizeof host || !gets(p, from, size))
        return EINVAL;
    memset(host, 0, sizeof host);
    memcpy(host, (const void *)from, size);
    return 0;
}

// The time as seconds and parts of a second.
static int64_t tell_time(struct program *p, int clock, uint64_t to, uint32_t per_second) {
    enum { REAL = 0, PROCESS = 2, THREAD = 3, REAL_COARSE = 5 };
    const uint64_t second = 1000000000;
    if (clock < 0 || clock > 11)
        return EINVAL;
    const uint64_t now = clock == REAL || clock == REAL_COARSE ? time_now()
        : (clock == PROCESS || clock == THREAD ? p->process->used : ticks) * (second / TICKS_PER_SECOND);
    const uint64_t time[] = { now / second, now % second / (second / per_second) };
    return give(p, to, time, sizeof time);
}

static int64_t pause(struct program *p, uint64_t from, uint64_t left, int clock, int is_exact) {
    const uint64_t tick = 1000000000 / TICKS_PER_SECOND;
    if (!gets(p, from, 16))
        return EFAULT;
    const uint64_t *time = (const uint64_t *)from;
    if (time[0] >> 63 || time[1] >= 1000000000)
        return EINVAL;
    const uint64_t wish = time[0] >> 33 ? FOREVER / 2 : time[0] * TICKS_PER_SECOND + (time[1] + tick - 1) / tick;
    const uint64_t now = clock ? ticks : time_now() / tick, end = !is_exact ? ticks + wish : wish > now ? ticks + wish - now : ticks;
    int64_t problem = 0;
    if (!wish)
        job_sleep(0);
    while (!problem && ticks < end)
        problem = wait_step(p, end);
    if (problem == EINTR && left && !is_exact) {
        const uint64_t rest = end > ticks ? end - ticks : 0, time_left[] = { rest / TICKS_PER_SECOND, rest % TICKS_PER_SECOND * tick };
        give(p, left, time_left, sizeof time_left);
    }
    return problem == EINTR ? EINTR : 0;
}

static int64_t tell_memory(struct program *p, uint64_t to) {
    uint64_t facts[14] = { ticks / TICKS_PER_SECOND, 0, 0, 0, memory_total, memory_left };
    uint16_t count = 0;
    for (const struct process *c = processes; c; c = c->next)
        count++;
    facts[10] = count;
    facts[13] = 1;
    return give(p, to, facts, sizeof facts);
}

// How much of something a program may have.
static int64_t tell_limit(struct program *p, int what, uint64_t to) {
    enum { STACK = 3, FILES_OPEN = 7 };
    const uint64_t most = what == STACK ? 8 << 20 : what == FILES_OPEN ? HANDLES : FOREVER, limit[] = { most, most };
    return to ? give(p, to, limit, sizeof limit) : 0;
}

static int64_t tell_use(struct program *p, int whose, uint64_t to) {
    const uint64_t used = whose ? p->process->used_by_children : p->process->used;
    const uint64_t facts[18] = { used / TICKS_PER_SECOND, used % TICKS_PER_SECOND * (1000000 / TICKS_PER_SECOND), 0, 0, p->space->pages * (PAGE / 1024) };
    return give(p, to, facts, sizeof facts);
}

static int64_t set_choice(struct program *p, uint64_t what, uint64_t to) {
    enum { SIGNAL_WHEN_PARENT_ENDS = 1, CAN_TELL = 3, SET_NAME = 15, TELL_NAME = 16, MAY_KEEP = 23, NO_NEW_RIGHTS = 38, TELL_NO_NEW_RIGHTS = 39 };
    char *name = p->process->name;
    switch (what) {
    case SET_NAME: {
        char new[sizeof p->process->name] = "";
        if (!copy_text(p, new, to, sizeof new - 1) && !gets(p, to, 1))
            return EFAULT;
        if (p->tid == p->process->pid)  // threads have names, too, but nobody sees those
            memcpy(name, new, sizeof new);
        return 0;
    }
    case TELL_NAME: return give(p, to, name, sizeof p->process->name);
    case CAN_TELL: case MAY_KEEP: return 1;
    case SIGNAL_WHEN_PARENT_ENDS: case 4: case NO_NEW_RIGHTS: case TELL_NO_NEW_RIGHTS: return 0;
    }
    return EINVAL;
}

static int64_t tell_rights(struct program *p, uint64_t head, uint64_t to) {
    const uint32_t version = 0x20080522, all[] = { -1u, -1u, 0, 0x1ff, 0x1ff, 0 };
    if (!sets(p, head, 8))
        return EFAULT;
    const int is_known = *(const uint32_t *)head == version;
    *(uint32_t *)head = version;
    return !to ? 0 : !is_known ? EINVAL : give(p, to, all, sizeof all);
}

static int64_t fill_with_noise(struct program *p, uint64_t to, size_t size) {
    if (!sets(p, to, size))
        return EFAULT;
    secure_fill((uint8_t *)to, size);
    return size;
}

static int64_t change_root(struct program *p, uint64_t path) {
    struct place place;
    const int64_t problem = p->is_linux ? find_path(p, -100, path, 0, &place) : EPERM;
    if (problem)
        return problem;
    const int is_same = place.node == tree_root;  // shortcut: programs can't lock others into a part of the folder
    place_end(&place);
    return is_same ? 0 : EPERM;
}

// The numbers are Linux's.
static int64_t answer_to(struct program *p, uint64_t what, const uint64_t *a, struct regs *regs) {
    static uint8_t said[64];
    struct process *c = p->process;
    int64_t (*const others[])(struct program *, uint64_t, const uint64_t *) = { handles_ask, signals_ask, sockets_ask };
    int64_t answer;
    switch (what) {
    case 10: return space_protect(p->space, a[0], a[1], (a[2] & 3 ? MAY_READ : 0) | (a[2] & 2 ? MAY_WRITE : 0) | (a[2] & 4 ? MAY_READ | MAY_RUN : 0));
    case 11: return space_unmap(p->space, a[0], a[1]);
    case 12: return space_heap(p->space, a[0]);
    case 15: return signals_return(p, regs);
    case 24: job_sleep(0); return 0;
    case 25: return a[3] & 2 ? EINVAL : space_move(p->space, a[0], a[1], a[2], a[3] & 1);
    case 26: return gets(p, a[0], 1) ? 0 : ENOMEM;  // what's new in a file's memory gets to the disk soon
    case 28:
        if (a[2] == 4)
            space_empty(p->space, a[0], a[1]);
        return 0;
    case 35: return pause(p, a[0], a[1], 1, 0);
    case 63: return tell_name(p, a[0]);
    case 95: answer = c->mask; c->mask = a[0] & 0777; return answer;
    case 96: return a[0] ? tell_time(p, 0, a[0], 1000000) : 0;
    case 97: return tell_limit(p, a[0], a[1]);
    case 98: return tell_use(p, a[0], a[1]);
    case 99: return tell_memory(p, a[0]);
    case 100: {
        const uint64_t times[] = { c->used, 0, c->used_by_children, 0 };
        return a[0] && give(p, a[0], times, sizeof times) ? EFAULT : (int64_t)ticks;
    }
    case 118: case 120: {  // the numbers of the user, three times
        const uint32_t nobody = 0;
        for (int i = 0; i < 3; i++)
            if (give(p, a[i], &nobody, 4))
                return EFAULT;
        return 0;
    }
    case 125: return tell_rights(p, a[0], a[1]);
    case 140: return 20;
    case 157: return set_choice(p, a[0], a[1]);
    case 158:  // where the C library keeps what belongs to a thread
        if (a[0] == 0x1003)
            return give(p, a[1], &p->thread, 8);
        if (a[0] != 0x1002 || a[1] >= PROGRAM_TOP)
            return EINVAL;
        p->thread = a[1];
        set_register(0xc0000100, a[1]);
        return 0;
    case 161: return change_root(p, a[0]);
    case 169: return EPERM;
    case 170: return set_host(p, a[0], a[1]);
    case 201: {
        const uint64_t now = time_now() / 1000000000;
        return a[0] && give(p, a[0], &now, 8) ? EFAULT : (int64_t)now;
    }
    case 204: {
        const uint64_t first = 1;
        return a[1] < 8 ? EINVAL : give(p, a[2], &first, 8) ? EFAULT : 8;
    }
    case 228: return tell_time(p, a[0], a[1], 1000000000);
    case 229: {
        const uint64_t tick[] = { 0, 1000000000 / TICKS_PER_SECOND };
        return a[1] ? give(p, a[1], tick, sizeof tick) : 0;
    }
    case 230: return pause(p, a[2], a[3], a[0], a[1] & 1);
    case 302: return tell_limit(p, a[1], a[3]);
    case 309: {
        const uint32_t first = 0;
        return (a[0] && give(p, a[0], &first, 4)) || (a[1] && give(p, a[1], &first, 4)) ? EFAULT : 0;
    }
    case 318: return fill_with_noise(p, a[0], a[1] < 1 << 20 ? a[1] : 1 << 20);
    // These are fine to ignore: who someone is, as everyone is the same here, how important a program is, and what has to stay in
    // the memory.
    case 102: case 104: case 105: case 106: case 107: case 108: case 113: case 114: case 115: case 116: case 117: case 119: case 122: case 123:
    case 126: case 135: case 141: case 142: case 144: case 145: case 149: case 150: case 151: case 152: case 160: case 203: case 251: case 252:
    case 273: case 324: return 0;
    }
    answer = process_ask(p, what, a, regs);
    for (size_t i = 0; answer == ENOSYS && i < sizeof others / sizeof *others; i++)
        answer = others[i](p, what, a);
    if (answer == ENOSYS && what < sizeof said * 8 && !(said[what / 8] & 1 << what % 8)) {
        char text[64] = "Nobody here knows Linux's question number ";
        said[what / 8] |= 1 << what % 8;
        text[sizeof text - 1] = 0;
        const char *number = digits(text + sizeof text - 1, what, 10);
        memmove(text + strlen(text), number, strlen(number) + 1);
        print_log(text);              // for whoever wants to know why a program doesn't work
    }
    return answer;
}

__attribute__((used)) void linux_asks(struct regs *regs) {
    struct program *p = job_program();
    const uint64_t with[6] = { regs->rdi, regs->rsi, regs->rdx, regs->r10, regs->r8, regs->r9 }, what = regs->rax;
    if (!p->process)
        program_end(UNKNOWN_WISH);
    job_stay(1);
    if (program_stops())
        program_end(NULL);
    const int64_t answer = answer_to(p, what, with, regs);
    regs->rax = answer;
    linux_returns(regs, what == 15 ? -2 : (int64_t)what);
}

void linux_returns(struct regs *regs, int64_t asked) {
    struct program *p = job_program();
    if (!p || !p->process)
        return;
    job_stay(1);
    if (asked == -1)
        p->process->used++;           // the timer interrupted it
    process_tick(p);
    if (!is_over(p) && !program_stops())
        signals_deliver(p, regs, asked);
    if (is_over(p) || program_stops())
        program_end(NULL);
    job_stay(0);
}

int linux_trapped(struct regs *regs, uint64_t memory) {
    static const uint8_t signals[32] = { [0] = SIGFPE, [1] = SIGTRAP, [3] = SIGTRAP, [6] = SIGILL, [16] = SIGFPE, [17] = SIGBUS, [19] = SIGFPE };
    struct program *p = job_program();
    if (!p || !p->space)
        return 0;
    if (!(regs->segment & 3)) {  // the kernel was working for a program, and another thread has just taken that memory away
        if (!memory || memory >= PROGRAM_TOP || !space_patch(p->space, memory))
            return 0;
        if (p->process)
            process_end(p->process, SIGSEGV);
        else
            p->stop = 1;
        return 1;
    }
    asm volatile("sti");
    if (regs->number == 14) {
        job_stay(1);
        const int works = space_fault(p->space, memory, regs->error & 2);
        job_stay(0);
        if (works == 1)
            return 1;
        if (works < 0 && (!p->process || !p->is_linux))
            program_end("There isn't enough memory for it.");
        if (works < 0) {
            process_end(p->process, SIGKILL);
            program_end(NULL);
        }
    }
    if (!p->process)
        return 0;
    const int signal = regs->number < 32 && signals[regs->number] ? signals[regs->number] : SIGSEGV;
    struct action *action = &p->process->actions[signal];
    if (action->handler < 2 && !p->is_linux)
        return 0;
    if (action->handler == 1 || p->holds & BIT(signal))  // it can't ignore this
        action->handler = 0;
    p->holds &= ~BIT(signal);
    p->signals |= BIT(signal);
    p->wrong_address = memory;
    linux_returns(regs, -2);
    return 1;
}
