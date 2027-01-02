// Signals: short messages between programs, like "someone pressed Ctrl+C" or "a program that you started is done". A program
// can say what it does about each of them. Otherwise, most of them end it.
#include "linux.h"

enum { DEFAULT = 0, IGNORE = 1 };     // in place of a handler
#define HAS_INFO     4                // the flags of an action
#define OWN_STACK    0x08000000
#define RESTARTS     0x10000000
#define NOT_HELD     0x40000000
#define ONLY_ONCE    0x80000000u
#define RED_ZONE     128              // programs may use so many bytes below their stack
#define NUMBERS      512              // the size of the registers for fractions
#define THREAD_STOPS (BIT(SIGSTOP) | BIT(SIGTSTP) | BIT(SIGTTIN) | BIT(SIGTTOU))
#define HARMLESS     (BIT(SIGCHLD) | BIT(SIGURG) | BIT(SIGWINCH) | BIT(SIGCONT))

// What the handler of a program finds on its stack, and what sigreturn() gets back from there.
struct left {
    uint64_t back;                    // where the handler returns to. That calls sigreturn()
    uint64_t flags, link, stack, stack_flags, stack_size;
    uint64_t r8, r9, r10, r11, r12, r13, r14, r15, rdi, rsi, rbp, rbx, rdx, rax, rcx, rsp, code, processor_flags, segments, error,
        trap, old_mask, address, numbers, unused[8], mask;
    struct {
        int signal, error, why, unused, from, owner, result;
        uint8_t rest[100];
    } info;
};

static int is_ignored(const struct process *c, int signal) {
    const uint64_t handler = c->actions[signal].handler;
    return signal != SIGKILL && signal != SIGSTOP && (handler == IGNORE || (handler == DEFAULT && HARMLESS & BIT(signal)));
}

uint64_t signal_waiting(struct program *p) {
    uint64_t signals = (p->signals | p->process->signals) & ~(p->holds & ~(BIT(SIGKILL) | BIT(SIGSTOP))), all = 0;
    for (int signal = 1; signals >> (signal - 1) && signal <= SIGNALS; signal++)
        if (signals & BIT(signal) && !is_ignored(p->process, signal))
            all |= BIT(signal);
    return all;
}

static void prepare(struct process *to, uint64_t *signals, int signal) {
    if (signal == SIGCONT || signal == SIGKILL) {
        *signals &= ~THREAD_STOPS;
        if (to->is_stopped && signal == SIGCONT)
            to->has_news = 2;
        to->is_stopped = 0;
    }
    if (THREAD_STOPS & BIT(signal))
        *signals &= ~BIT(SIGCONT);
    *signals |= BIT(signal);
    job_wake();
}

int signal_send(struct process *to, int signal) {
    if (to->is_done)
        return 0;
    if (signal)
        prepare(to, &to->signals, signal);
    return 1;
}

void signal_group(int group, int signal, const struct program *window) {
    for (struct process *c = processes; c; c = c->next)
        if (c->window == window && (!group || c->group == group))
            signal_send(c, signal);
}

void signal_thread(struct program *p, int signal) {
    prepare(p->process, &p->signals, signal);
}

// Gets the program ready to run its handler. Returns 0 if its stack isn't there.
static int start_handler(struct program *p, struct regs *regs, int signal, const struct action *action) {
    uint64_t at = regs->stack - RED_ZONE;
    const int is_on_own = regs->stack - p->signal_stack < p->signal_stack_size;
    if (action->flags & OWN_STACK && p->signal_stack_size && !is_on_own)
        at = p->signal_stack + p->signal_stack_size;
    const uint64_t numbers = (at - NUMBERS) / 64 * 64;
    at = (numbers - sizeof(struct left)) / 16 * 16 - 8;  // as if someone had called the handler
    if (!sets(p, at, numbers + NUMBERS - at))
        return 0;
    struct left *left = (struct left *)at;
    memset(left, 0, sizeof *left);
    *left = (struct left){
        .back = action->restorer, .stack = p->signal_stack, .stack_flags = p->signal_stack_size ? is_on_own : 2, .stack_size = p->signal_stack_size,
        .r8 = regs->r8, .r9 = regs->r9, .r10 = regs->r10, .r11 = regs->r11, .r12 = regs->r12, .r13 = regs->r13, .r14 = regs->r14, .r15 = regs->r15,
        .rdi = regs->rdi, .rsi = regs->rsi, .rbp = regs->rbp, .rbx = regs->rbx, .rdx = regs->rdx, .rax = regs->rax, .rcx = regs->rcx,
        .rsp = regs->stack, .code = regs->code, .processor_flags = regs->flags, .segments = regs->segment, .error = regs->error,
        .trap = regs->number, .address = p->wrong_address, .numbers = numbers, .mask = p->has_held ? p->held_before : p->holds,
    };
    left->info.signal = signal;
    if (signal == SIGSEGV || signal == SIGBUS) {
        left->info.why = 1;
        memcpy(&left->info.from, &p->wrong_address, 8);
    }
    asm volatile("fxsaveq (%0)" : : "r"(p->numbers) : "memory");
    memcpy((void *)numbers, p->numbers, NUMBERS);
    p->has_held = 0;
    p->holds |= action->mask | (action->flags & NOT_HELD ? 0 : BIT(signal));
    regs->code = action->handler;
    regs->stack = at;
    regs->rdi = signal;
    regs->rsi = (uint64_t)&left->info;
    regs->rdx = at + 8;
    regs->rax = 0;
    regs->flags &= ~0x500ull;         // counting up, and without a stop after each step
    return 1;
}

// Some questions start again after a handler, if the program likes that. Those about waiting for a certain time don't.
static int can_restart(int64_t asked) {
    return asked != 7 && asked != 23 && asked != 34 && asked != 35 && asked != 128 && asked != 130 && asked != 202 && asked != 230 && asked != 232
        && asked != 270 && asked != 271 && asked != 281;
}

int signals_deliver(struct program *p, struct regs *regs, int64_t asked) {
    struct process *c = p->process;
    int is_interrupted = asked >= 0 && regs->rax == (uint64_t)EINTR, ran = 0;
    for (;;) {
        while (c->is_stopped && !is_over(p) && !program_stops())
            job_wait();
        const uint64_t waiting = is_over(p) ? 0 : signal_waiting(p);
        if (!waiting)
            break;
        int signal = 1;
        while (!(waiting & BIT(signal)))
            signal++;
        if (waiting & BIT(SIGKILL))
            signal = SIGKILL;
        p->signals &= ~BIT(signal);
        c->signals &= ~BIT(signal);
        const struct action action = c->actions[signal];
        if (action.handler == DEFAULT || signal == SIGKILL || signal == SIGSTOP) {
            if (THREAD_STOPS & BIT(signal)) {
                c->is_stopped = signal;
                c->has_news = 1;
                if (c->parent)
                    signal_send(c->parent, SIGCHLD);
                continue;
            }
            process_end(c, signal);
            break;
        }
        if (is_interrupted && action.flags & RESTARTS && can_restart(asked)) {
            regs->rax = asked;
            regs->code -= 2;          // back to the instruction that asked
        }
        is_interrupted = 0;
        ran = 1;
        if (action.flags & ONLY_ONCE)
            c->actions[signal].handler = DEFAULT;
        if (!start_handler(p, regs, signal, &action)) {
            process_end(c, SIGSEGV);
            break;
        }
    }
    if (p->has_held && !ran) {
        p->holds = p->held_before;
        p->has_held = 0;
    }
    if (is_interrupted && !c->ends) {  // it was nothing that the program has to know about
        regs->rax = asked;
        regs->code -= 2;
    }
    return ran;
}

int64_t signals_return(struct program *p, struct regs *regs) {
    const uint64_t at = regs->stack - 8;
    if (!gets(p, at, sizeof(struct left))) {
        process_end(p->process, SIGSEGV);
        return 0;
    }
    const struct left left = *(const struct left *)at;
    if (gets(p, left.numbers, NUMBERS)) {
        memcpy(p->numbers, (const void *)left.numbers, NUMBERS);
        p->numbers[26] = p->numbers[27] = 0;  // the processor doesn't take anything else for these
        p->numbers[24] &= 0xbf;
        asm volatile("fxrstorq (%0)" : : "r"(p->numbers) : "memory");
    }
    const uint64_t changeable = 0xcd5;  // of the processor's flags
    *regs = (struct regs){
        left.r15, left.r14, left.r13, left.r12, left.rbp, left.rbx, left.r11, left.r10, left.r9, left.r8, left.rdi, left.rsi, left.rdx, left.rcx,
        left.rax, 0, 0, left.code, regs->segment, (left.processor_flags & changeable) | 0x202, left.rsp, regs->stack_segment,
    };
    if (regs->code >= PROGRAM_TOP)
        process_end(p->process, SIGSEGV);
    p->holds = left.mask;
    return regs->rax;
}

int64_t signals_ask(struct program *p, uint64_t what, const uint64_t *a) {
    struct process *c = p->process;
    const int signal = a[0];
    uint64_t set = 0;
    switch (what) {
    case 13: {  // sigaction
        if (signal < 1 || signal > SIGNALS || a[3] != 8 || (a[1] && (signal == SIGKILL || signal == SIGSTOP)))
            return EINVAL;
        const struct action before = c->actions[signal];
        if (a[1] && !gets(p, a[1], sizeof before))
            return EFAULT;
        if (a[1])
            memcpy(&c->actions[signal], (const void *)a[1], sizeof before);
        if (is_ignored(c, signal))
            c->signals &= ~BIT(signal);
        return a[2] ? give(p, a[2], &before, sizeof before) : 0;
    }
    case 14: {  // sigprocmask
        const uint64_t before = p->holds;
        if (a[1] && !gets(p, a[1], 8))
            return EFAULT;
        if (a[1]) {
            set = *(const uint64_t *)a[1];
            p->holds = a[0] == 0 ? p->holds | set : a[0] == 1 ? p->holds & ~set : set;
        }
        return a[2] ? give(p, a[2], &before, 8) : 0;
    }
    case 34: case 130:  // pause and sigsuspend: wait for a signal
        if (what == 130) {
            if (!gets(p, a[0], 8))
                return EFAULT;
            p->held_before = p->holds;
            p->has_held = 1;
            p->holds = *(const uint64_t *)a[0];
        }
        while (!wait_step(p, FOREVER))
            ;
        return EINTR;
    case 127:
        set = (p->signals | c->signals) & p->holds;
        return give(p, a[0], &set, 8);
    case 128: {  // sigtimedwait
        if (!gets(p, a[0], 8) || (a[2] && !gets(p, a[2], 16)))
            return EFAULT;
        set = *(const uint64_t *)a[0];
        const uint64_t *time = (const uint64_t *)a[2];
        const uint64_t end = time ? ticks + time[0] * TICKS_PER_SECOND + time[1] / (1000000000 / TICKS_PER_SECOND) : FOREVER;
        for (;;) {
            const uint64_t has = (p->signals | c->signals) & set;
            for (int found = 1; has && found <= SIGNALS; found++)
                if (has & BIT(found)) {
                    p->signals &= ~BIT(found);
                    c->signals &= ~BIT(found);
                    int info[32] = { found };
                    return a[1] && give(p, a[1], info, sizeof info) ? EFAULT : found;
                }
            if (ticks >= end)
                return EAGAIN;
            const int64_t problem = wait_step(p, end);
            if (problem == EINTR)
                return EINTR;
        }
    }
    case 131: {  // sigaltstack
        struct {
            uint64_t at;
            int flags;
            uint64_t size;
        } new, before = { p->signal_stack, p->signal_stack_size ? 0 : 2, p->signal_stack_size };
        if (a[0] && !gets(p, a[0], sizeof new))
            return EFAULT;
        if (a[0]) {
            memcpy(&new, (const void *)a[0], sizeof new);
            p->signal_stack = new.at;
            p->signal_stack_size = new.flags & 2 ? 0 : new.size;
        }
        return a[1] ? give(p, a[1], &before, sizeof before) : 0;
    }
    }
    return ENOSYS;
}
