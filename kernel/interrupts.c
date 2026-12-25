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
#define CRASH_STACK     1

volatile uint64_t ticks;

// What the processor saves when it interrupts the kernel.
struct frame {
    uint64_t code, segment, flags, stack, stack_segment;
};

// How the processor wants to hear where a table is.
struct table {
    uint16_t last_byte;
    uint64_t address;
} __attribute__((packed));

// Crashes get a stack of their own, because the normal one may be full.
static uint8_t crash_stack[PAGE] __attribute__((aligned(16)));

// The processor looks up the crash stack in here.
static struct {
    uint32_t unused;
    uint64_t unused_stacks[4], crash_stack_top, more_unused_stacks[7];
    uint16_t unused_too, port_rules;
} __attribute__((packed)) task = {
    .crash_stack_top = (uint64_t)(crash_stack + sizeof crash_stack),
    .port_rules = sizeof task,  // past the end, which means there are none
};

// Nothing, 64-bit code, data, and the two halves of a pointer to the task above.
static uint64_t segments[5] = { 0, 0x00209a0000000000, 0x0000920000000000 };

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

_Noreturn static void crash(int trap, uint64_t error, struct frame *frame) {
    static const char *const reasons[32] = {
        [0] = "It divided by zero.",
        [6] = "It noticed a bug in itself, or ran an instruction that doesn't exist.",
        [8] = "It crashed while handling another crash.",
        [13] = "It broke one of the processor's protection rules.",
        [14] = "It used memory that isn't there.",
    };
    static int crashed;
    if (!crashed++) {  // if the crash screen itself crashes, just stop
        extern uint8_t stack_guard[];  // linker.ld
        const char *reason = reasons[trap] ? reasons[trap] : "It hit a trap we didn't expect.";
        char text[32];
        uint64_t memory;
        asm volatile("mov %%cr2, %0" : "=r"(memory));
        if (trap == 14 && memory - (uint64_t)stack_guard < PAGE)
            reason = "It ran out of stack space.";
        screen_fill(DARK_RED);
        print("RYGAN crashed after ");
        print(uptime(text));
        print("\n\n");
        print(reason);
        print("\n\nTrap:   ");
        print_hex(trap);
        print("\nError:  ");
        print_hex(error);
        print("\nCode:   ");
        print_hex(frame->code);
        print("\nStack:  ");
        print_hex(frame->stack);
        if (trap == 14) {
            print("\nMemory: ");
            print_hex(memory);
        }
        print("\n\nNot on purpose? Tell Claude the number after Code. Then stop and start the VM.\n");
    }
    for (;;)
        asm volatile("hlt");
}

// The processor's own traps. Those in the second list come with an error code.
#define TRAPS(X)            X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(16) X(18) X(19)
#define TRAPS_WITH_ERROR(X) X(8) X(10) X(11) X(12) X(13) X(14) X(17)

#define DEFINE(n) \
    __attribute__((interrupt)) static void trap_##n(struct frame *frame) { crash(n, 0, frame); }
#define DEFINE_WITH_ERROR(n) \
    __attribute__((interrupt)) static void trap_##n(struct frame *frame, uint64_t error) { crash(n, error, frame); }
TRAPS(DEFINE)
TRAPS_WITH_ERROR(DEFINE_WITH_ERROR)

__attribute__((interrupt)) static void timer(struct frame *frame) {
    (void)frame;
    ticks++;
    outb(PIC1, PIC_DONE);  // first, because the interrupted job may have to wait for its next turn
    job_tick();
}

__attribute__((interrupt)) static void keyboard(struct frame *frame) {
    (void)frame;
    keyboard_interrupt();
    outb(PIC1, PIC_DONE);
}

// A controller can signal an interrupt and then find it gone. There is nothing to do then.
__attribute__((interrupt)) static void ignore(struct frame *frame) {
    (void)frame;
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
                 "lretq\n"
                 "1: mov %2, %%ds\n"
                 "mov %2, %%es\n"
                 "mov %2, %%ss\n"
                 "ltr %w3"
                 : : "m"(table), "i"(CODE_SEGMENT), "r"(DATA_SEGMENT), "r"(TASK_SEGMENT) : "rax", "memory");
}

// shortcut: the classic controllers only reach one processor core, use the APIC if RYGAN ever runs on more
void interrupts_start(void) {
    segments_start();
    for (int i = FIRST_IRQ; i < 256; i++)
        set_gate(i, ignore);
#define SET(n) set_gate(n, trap_##n);
    TRAPS(SET)
    TRAPS_WITH_ERROR(SET)
    set_gate(FIRST_IRQ + 0, timer);
    set_gate(FIRST_IRQ + 1, keyboard);
    struct table table = { sizeof gates - 1, (uint64_t)gates };
    asm volatile("lidt %0" : : "m"(table));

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
    while (inb(0x64) & 1)
        inb(0x60);
    asm volatile("sti");
}
