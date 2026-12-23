// Interrupts: how the clock, the keyboard and crashes get the kernel's attention.
#include "kernel.h"

#define DARK_RED        0x700000
#define PIC1            0x20       // the two classic interrupt controllers
#define PIC2            0xa0
#define PIC_DONE        0x20       // tells a controller that its interrupt has been dealt with
#define FIRST_IRQ       32         // the processor keeps interrupts 0-31 for its own traps
#define TIMER_HZ        1193182    // how fast the timer chip counts

volatile uint64_t ticks;

// What the processor saves when it interrupts the kernel.
struct frame {
    uint64_t code, segment, flags, stack, stack_segment;
};

// One entry in the table that tells the processor which function handles which interrupt.
struct gate {
    uint16_t address_low, segment;
    uint8_t own_stack, type;
    uint16_t address_middle;
    uint32_t address_high, unused;
};
static struct gate gates[256];

const char *uptime(void) {
    static char text[32];
    uint64_t left = ticks / TICKS_PER_SECOND;
    char *start = text + sizeof text - 1;
    for (int i = 0; i < 2; i++) {  // seconds, then minutes
        *--start = '0' + left % 10;
        *--start = '0' + left / 10 % 6;
        *--start = ':';
        left /= 60;
    }
    do
        *--start = '0' + left % 10;
    while (left /= 10);
    return start;
}

// shortcut: running out of stack still restarts the VM without this screen, give crashes their own stack in milestone 4
_Noreturn static void crash(int trap, uint64_t error, struct frame *frame) {
    static const char *const reasons[32] = {
        [0] = "It divided by zero.",
        [6] = "It ran an instruction that doesn't exist.",
        [8] = "It crashed while handling another crash.",
        [13] = "It broke one of the processor's protection rules.",
        [14] = "It used memory that isn't there.",
    };
    static int crashed;
    if (!crashed++) {  // if the crash screen itself crashes, just stop
        uint64_t memory;
        asm volatile("mov %%cr2, %0" : "=r"(memory));
        screen_fill(DARK_RED);
        print("RYGAN crashed after ");
        print(uptime());
        print("\n\n");
        print(reasons[trap] ? reasons[trap] : "It hit a trap we didn't expect.");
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
        print("\n\nSend Claude a picture of this screen, then stop and start the VM.\n");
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
    outb(PIC1, PIC_DONE);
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

// shortcut: uses the segment Limine set up, switch to our own table in milestone 4 before reusing Limine's memory
static void set_gate(int number, void *handler) {
    uint64_t address = (uint64_t)handler;
    uint16_t segment;
    asm volatile("mov %%cs, %0" : "=r"(segment));
    gates[number] = (struct gate){ address, segment, 0, 0x8e, address >> 16, address >> 32, 0 };
}

// shortcut: the classic controllers only reach one processor core, use the APIC if RYGAN ever runs on more
void interrupts_start(void) {
    for (int i = FIRST_IRQ; i < 256; i++)
        set_gate(i, ignore);
#define SET(n) set_gate(n, trap_##n);
    TRAPS(SET)
    TRAPS_WITH_ERROR(SET)
    set_gate(FIRST_IRQ + 0, timer);
    set_gate(FIRST_IRQ + 1, keyboard);
    struct {
        uint16_t last_byte;
        uint64_t address;
    } __attribute__((packed)) table = { sizeof gates - 1, (uint64_t)gates };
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
