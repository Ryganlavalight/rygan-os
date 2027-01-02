// Jobs: they seem to run at the same time, because the timer gives another one its turn 100 times a second.
#include "kernel.h"

#define JOB_SIZE      (8 * PAGE)  // a job's own memory, with the struct below at the bottom and the stack at the top
#define INTERRUPTS_ON 0x200       // the processor flag for that

struct job {
    struct job *next;  // the jobs stand in a circle
    uint64_t *stack;   // where its registers are while others have their turn
    uint64_t wake_at;  // it sleeps until this tick
    struct program *program;  // the one that it runs, or NULL
    int ended, stays;  // it stays at work until it waits for something, if `stays` is 1
    volatile int waits;  // for something that another job does
};

static struct job first = { .next = &first };  // what the kernel is doing already, which ends in the command line
static struct job *current = &first;           // NULL while next_job() is choosing
uint64_t idle_cycles;

// Leaves one job's registers on its stack and carries on with another job, right where that one stopped.
void switch_stacks(uint64_t **old, uint64_t *new);
asm("switch_stacks:\n"
    "push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n pushf\n"
    "mov %rsp, (%rdi)\n"
    "mov %rsi, %rsp\n"
    "popf\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n"
    "ret");

// Gives the next job that isn't asleep its turn. Interrupts must be off.
static void next_job(void) {
    struct job *old = current, *job = old;
    current = NULL;
    while ((job = job->next)->wake_at > ticks)
        if (job == old) {  // all of them are asleep, so the processor can be too, until the next interrupt
            idle_cycles -= cycles();
            asm volatile("sti\n hlt\n cli" : : : "memory");
            idle_cycles += cycles();
        }
    current = job;
    if (job == old)
        return;
    if (old->program)
        program_pause(old->program);
    if (job->program)
        program_go_on(job->program);
    switch_stacks(&old->stack, job->stack);
}

void job_tick(void) {
    if (current && !current->stays)
        next_job();
}

int job_stay(int stays) {
    const int before = current->stays;
    current->stays = stays;
    return before;
}

void job_wait(void) {
    uint64_t flags = interrupts_off();
    current->waits = 1;
    current->wake_at = ticks + 1;
    next_job();
    current->waits = 0;
    interrupts_restore(flags);
}

void job_wake(void) {
    uint64_t flags = interrupts_off();
    for (struct job *job = first.next; job != &first; job = job->next)
        if (job->waits)
            job->wake_at = 0;
    interrupts_restore(flags);
}

void job_sleep(uint64_t count) {
    uint64_t flags = interrupts_off();
    current->wake_at = ticks + count;
    next_job();
    interrupts_restore(flags);
}

char *job_hold(char *lock) {
    for (;;) {
        char held = 1;
        asm volatile("xchg %0, %1" : "+q"(held), "+m"(*lock) : : "memory");  // no interrupt can come in between
        if (!held)
            return lock;
        job_sleep(1);
    }
}

void job_let_go(char **lock) {
    asm volatile("movb $0, %0" : "=m"(**lock) : : "memory");
}

// shortcut: only the first job has a guard page below its stack, give them all one when RYGAN sets up all of its page tables itself
int job_start(void (*work)(void), struct program *program) {
    struct job *job = memory_take(JOB_SIZE);
    if (!job)
        return 0;
    uint64_t *top = (uint64_t *)((uint8_t *)job + JOB_SIZE);
    top[-2] = (uint64_t)work;  // switch_stacks() finds what it expects here: the flags, six registers and where to go
    top[-9] = INTERRUPTS_ON;
    job->stack = top - 9;
    job->program = program;

    uint64_t flags = interrupts_off();
    for (struct job *before = &first; before->next != &first;) {  // a job can't give back its own memory, so that's done here
        struct job *ended = before->next;
        if (!ended->ended) {
            before = ended;
            continue;
        }
        before->next = ended->next;
        memory_give_back(ended);
    }
    job->next = current->next;
    current->next = job;
    interrupts_restore(flags);
    return 1;
}

struct program *job_program(void) {
    return current->program;
}

void job_end(void) {
    interrupts_off();
    current->program = NULL;
    current->ended = 1;
    current->wake_at = -1;
    next_job();
    __builtin_unreachable();
}
