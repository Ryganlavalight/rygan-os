// Interrupts: how the clock, the keyboard and crashes get the kernel's attention.
#include "kernel.h"

#define DARK_RED        0x700000
#define PIC1            0x20       // the two classic interrupt controllers
#define PIC2            0xa0
#define PIC_DONE        0x20       // tells a controller that its interrupt has been dealt with
#define FIRST_IRQ       32         // the processor keeps interrupts 0-31 for its own traps
#define TIMER_HZ        1193182    // how fast the timer chip counts
#define CODE_SEGMENT    0x08       // positions in the segments table below
#define DATA_SEGMENT    0x10
#define TASK_SEGMENT    0x18
#define SYSCALL_SWITCH  0xc0000080 // the processor's registers for the instruction of that name
#define SYSCALL_SEGMENTS 0xc0000081
#define SYSCALL_ADDRESS 0xc0000082
#define SYSCALL_FLAGS   0xc0000084
#define CRASH_STACK     1

volatile uint64_t ticks;

// How the processor wants to hear where a table is.
struct table {
    uint16_t last_byte;
    uint64_t address;
} __attribute__((packed));

// Crashes get a stack of their own, because the normal one may be full.
static uint8_t crash_stack[PAGE] __attribute__((aligned(16)));

// The processor looks up in here which stack to use, the first one when it interrupts a program.
static struct {
    uint32_t unused;
    uint64_t kernel_stack, unused_stacks[3], crash_stack_top, more_unused_stacks[7];
    uint16_t unused_too, port_rules;
} __attribute__((packed)) task = {
    .crash_stack_top = (uint64_t)(crash_stack + sizeof crash_stack),
    .port_rules = sizeof task,  // past the end, which means there are none
};

// Nothing, 64-bit code, data, the two halves of a pointer to the task above, and code and data again for programs.
static uint64_t segments[] = { 0, 0x00209a0000000000, 0x0000920000000000, 0, 0, 0x0020fa0000000000, 0x0000f20000000000 };

// These two are for struct regs.
#define PUSH_ALL "push %rax\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n push %r8\n push %r9\n push %r10\n push %r11\n" \
                 "push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n"
#define POP_ALL  "pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n" \
                 "pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rdi\n pop %rsi\n pop %rdx\n pop %rcx\n pop %rax\n"

// One entry in the table that tells the processor which function handles which interrupt.
struct gate {
    uint16_t address_low, segment;
    uint8_t own_stack, type;
    uint16_t address_middle;
    uint32_t address_high, unused;
};
static struct gate gates[256];

const char *uptime(char text[32]) {
    uint64_t left = ticks / TICKS_PER_SECOND;
    char *start = text + 31;
    *start = 0;
    for (int i = 0; i < 2; i++) {  // seconds, then minutes
        *--start = '0' + left % 10;
        *--start = '0' + left / 10 % 6;
        *--start = ':';
        left /= 60;
    }
    return digits(start, left, 10);
}

// A program or the kernel has done something that the processor doesn't allow. A standard program can go on after some of that.
__attribute__((used)) static void trapped(struct regs *regs) {
    const int trap = regs->number;
    static const char *const reasons[32] = {
        [0] = "It divided by zero.",
        [6] = "It noticed a bug in itself, or ran an instruction that doesn't exist.",
        [8] = "It crashed while handling another crash.",
        [13] = "It broke one of the processor's protection rules.",
        [14] = NOT_ITS_MEMORY,
    };
    const char *reason = reasons[trap] ? reasons[trap] : "It hit a trap we didn't expect.";
    const int by_program = regs->segment & 3;  // the lowest two bits are only set for programs
    uint64_t memory;
    asm volatile("mov %%cr2, %0" : "=r"(memory));
    if (linux_trapped(regs, trap == 14 ? memory : 0))
        return;
    if (trap == 14 && memory - (by_program ? program_stack_bottom() - PAGE : (uint64_t)stack) < PAGE)
        reason = "It ran out of stack space.";
    if (by_program)
        program_end(reason);

    static int crashed;
    if (!crashed++) {  // if the crash screen itself crashes, just stop
        char text[32];
        sound_off();  // or it would play the same moment over and over
        screen_fill(DARK_RED);
        print("RYGAN crashed after ");
        print(uptime(text));
        print("\n\n");
        print(reason);
        print("\n\nTrap:   ");
        print_hex(trap);
        print("\nError:  ");
        print_hex(regs->error);
        print("\nCode:   ");
        print_hex(regs->code);
        print("\nStack:  ");
        print_hex(regs->stack);
        if (trap == 14) {
            print("\nMemory: ");
            print_hex(memory);
        }
        print("\n\nNot on purpose? Tell Claude the number after Code. Then stop and start the VM.\n");
    }
    for (;;)
        asm volatile("hlt");
}

// The processor's own traps. Those in the second list come with an error code. They all lead to trapped(). If that
// was a program, everything moves from the stack for crashes to the program's own one in the kernel, so that it can wait there.
#define TRAPS(X)            X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(16) X(18) X(19)
#define TRAPS_WITH_ERROR(X) X(8) X(10) X(11) X(12) X(13) X(14) X(17)

#define DEFINE(n) void trap_##n(void); asm("trap_" #n ":\n push $0\n push $" #n "\n jmp trap");
#define DEFINE_WITH_ERROR(n) void trap_##n(void); asm("trap_" #n ":\n push $" #n "\n jmp trap");
TRAPS(DEFINE)
TRAPS_WITH_ERROR(DEFINE_WITH_ERROR)
asm("trap:\n"
    PUSH_ALL
    "mov %rsp, %rdi\n"
    "cld\n"
    "testb $3, 144(%rsp)\n"  // the segment
    "jz 1f\n"
    "mov %rsp, %rsi\n mov task+4(%rip), %rdi\n sub $176, %rdi\n mov %rdi, %rax\n mov $22, %ecx\n rep movsq\n"
    "mov %rax, %rsp\n mov %rax, %rdi\n"
    "1: call trapped\n"
    "jmp leave");

// Starts a function for an interrupt. Whatever that interrupts needs its registers again, so they wait on the stack.
#define HANDLE(name) \
    void name(void); \
    asm(#name ":\n" \
        "push $0\n push $0\n" \
        PUSH_ALL \
        "mov %rsp, %rdi\n" \
        "cld\n" \
        "call do_" #name "\n" \
        "jmp leave"); \
    __attribute__((used)) static void do_##name(struct regs *regs)

// Tells whoever brings the interrupts that this one has been dealt with.
static void done(void) {
    if (uefi_is_here())
        uefi_done();
    else
        outb(PIC1, PIC_DONE);
}

HANDLE(timer) {
    const uint64_t before = ticks;
    if (uefi_is_here())
        uefi_beat();
    else
        ticks++;
    secure_noise();
    done();  // first, because the interrupted job may have to wait for its next turn
    if (ticks == before)
        return;
    sound_tick();
    job_tick();
    if (regs->segment & 3 && program_stops())
        program_end(NULL);
    if (regs->segment & 3)
        linux_returns(regs, -1);
}

HANDLE(keyboard) {
    (void)regs;
    keyboard_code(inb(0x60));
    secure_noise();
    done();
}

// A controller can signal an interrupt and then find it gone. On a PC with UEFI, a device may also send one that nobody wants.
HANDLE(ignore) {
    (void)regs;
    if (uefi_is_here())
        uefi_done();
}

// program_enter() leaves RYGAN's registers on the stack and goes to the program, with interrupts on. While that runs, the
// processor comes back to the same place on the stack for every interrupt. That's task.kernel_stack, 4 bytes into the task.
// program_end() takes the registers back from there, which makes it look as if program_enter() just returned.
asm(".globl program_enter, program_end\n"
    "program_enter:\n"
    "push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n"
    "cli\n"
    "mov %rsp, task+4(%rip)\n"
    "mov %rdi, %rsp\n"  // the registers that it starts with are in there
    "leave:\n"  // and from here on, it's how all interrupts end
    POP_ALL
    "add $16, %rsp\n"
    "iretq\n"
    "program_end:\n"
    "mov task+4(%rip), %rsp\n"
    "mov %rdi, %rax\n"
    "pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n"
    "ret");

// Takes a program's request to program_asks() and the answer back.
void ask(void);
asm("ask:\n"
    "push %rax\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n push %r8\n push %r9\n push %r10\n push %r11\n"
    "mov %rax, %rcx\n"
    "cld\n sti\n"
    "call program_asks\n"
    "pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rdi\n pop %rsi\n pop %rdx\n pop %rcx\n"
    "add $8, %rsp\n"
    "iretq");

// Standard programs ask with the instruction "syscall" instead. That leaves everything as it is, except for rcx and r11, and
// interrupts are off until we are on the right stack. From there on, it looks like an interrupt.
void linux_entry(void);
__attribute__((used)) static uint64_t program_stack;
asm("linux_entry:\n"
    "mov %rsp, program_stack(%rip)\n"
    "mov task+4(%rip), %rsp\n"
    "push $0x33\n push program_stack(%rip)\n push %r11\n push $0x2b\n push %rcx\n push $0\n push %rax\n"
    PUSH_ALL
    "mov %rsp, %rdi\n"
    "sti\n"
    "call linux_asks\n"
    "jmp leave");

void regs_start(struct regs *regs, uint64_t code, uint64_t stack) {
    *regs = (struct regs){ .code = code, .segment = 0x2b, .flags = 0x202, .stack = stack, .stack_segment = 0x33 };
}

uint64_t interrupts_swap_stack(uint64_t stack) {
    uint64_t old = task.kernel_stack;
    task.kernel_stack = stack;
    return old;
}

void set_register(uint32_t number, uint64_t value) {
    asm volatile("wrmsr" : : "c"(number), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)));
}

static void set_gate(int number, void *handler) {
    uint64_t address = (uint64_t)handler;
    int stack = number < FIRST_IRQ ? CRASH_STACK : 0;
    gates[number] = (struct gate){ address, CODE_SEGMENT, stack, 0x8e, address >> 16, address >> 32, 0 };
}

static void segments_start(void) {
    uint64_t address = (uint64_t)&task;
    segments[3] = (sizeof task - 1) | (address & 0xffffff) << 16 | 0x89ull << 40 | (address >> 24 & 0xff) << 56;
    segments[4] = address >> 32;
    struct table table = { sizeof segments - 1, (uint64_t)segments };
    asm volatile("lgdt %0\n"
                 "push %1\n"  // changing the code segment takes a jump, here to the next line
                 "lea 1f(%%rip), %%rax\n"
                 "push %%rax\n"
                 ".byte 0x48, 0xcb\n"  // lretq, which RYGAN's own compiler doesn't know
                 "1: mov %2, %%ds\n"
                 "mov %2, %%es\n"
                 "mov %2, %%ss\n"
                 "ltr %w3"
                 : : "m"(table), "i"(CODE_SEGMENT), "r"(DATA_SEGMENT), "r"(TASK_SEGMENT) : "rax", "memory");
}

// From now on, crashes show the crash screen.
void interrupts_start(void) {
    segments_start();
    for (int i = FIRST_IRQ; i < 256; i++)
        set_gate(i, ignore);
#define SET(n) set_gate(n, trap_##n);
    TRAPS(SET)
    TRAPS_WITH_ERROR(SET)
    set_gate(FIRST_IRQ + 0, timer);
    set_gate(FIRST_IRQ + 1, keyboard);
    set_gate(ASK, ask);
    gates[ASK].type |= 3 << 5;  // programs may set this one off themselves
    struct table table = { sizeof gates - 1, (uint64_t)gates };
    asm volatile("lidt %0" : : "m"(table));
    set_register(SYSCALL_SEGMENTS, (uint64_t)CODE_SEGMENT << 32);
    set_register(SYSCALL_ADDRESS, (uint64_t)linux_entry);
    set_register(SYSCALL_FLAGS, 0x44700);  // these get switched off: interrupts and everything that would confuse the kernel
    asm volatile("rdmsr\n or $1, %%eax\n wrmsr" : : "c"(SYSCALL_SWITCH) : "rax", "rdx");
    // Programs may calculate with fractions. The kernel never does. And it mustn't write into memory that a program may only read,
    // because others may use that, too.
    asm volatile("mov %%cr0, %%rax\n and $~0xc, %%rax\n or $0x10022, %%rax\n mov %%rax, %%cr0\n"
                 "mov %%cr4, %%rax\n or $0x600, %%rax\n mov %%rax, %%cr4" : : : "rax");
}

// shortcut: the classic controllers only reach one processor core, use the way for UEFI everywhere if RYGAN ever runs on more
void timer_start(void) {
    if (uefi_is_here()) {
        uefi_timer_start(FIRST_IRQ + 0);
        asm volatile("sti");
        return;
    }
    outb(PIC1, 0x11);          // start setting up both controllers
    outb(PIC2, 0x11);
    outb(PIC1 + 1, FIRST_IRQ);
    outb(PIC2 + 1, FIRST_IRQ + 8);
    outb(PIC1 + 1, 4);         // the second one hangs off input 2 of the first
    outb(PIC2 + 1, 2);
    outb(PIC1 + 1, 1);
    outb(PIC2 + 1, 1);
    outb(PIC1 + 1, 0xfc);      // listen only to the timer (0) and the keyboard (1)
    outb(PIC2 + 1, 0xff);

    outb(0x43, 0x34);          // timer: tick over and over at this speed
    outb(0x40, TIMER_HZ / TICKS_PER_SECOND & 0xff);
    outb(0x40, TIMER_HZ / TICKS_PER_SECOND >> 8);

    // A key pressed in the boot menu may still be waiting, and the keyboard stays silent until it's read.
    for (int i = 0; i < 100 && inb(0x64) & 1; i++)
        inb(0x60);
    asm volatile("sti");
}
