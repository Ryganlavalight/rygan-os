// PCs that start with UEFI. They may not have the oldest parts of a PC any more, like the timer chip and the two interrupt
// controllers that interrupts.c uses otherwise. But every processor has a timer of its own. And UEFI can still turn the PC off,
// long after it has started RYGAN.
#include "kernel.h"
#include "limine.h"

#define PLACE        0x1b        // the processor's register that says where those of its timer are:
#define ON           0x800
#define NOT_IN_MEMORY 0x400      // they're registers of the processor, too, and they have numbers from this one on:
#define REGISTERS    0x800

#define PRIORITY     0x80        // the registers of the timer and of what brings the processor its interrupts
#define DONE         0xb0
#define SWITCH       0xf0
#define TIMER        0x320
#define OLD_CHIPS    0x350       // what comes from the two classic controllers
#define START        0x380       // the timer counts down from here
#define LEFT         0x390
#define DIVIDE       0x3e0
#define OFF          0x10000
#define AGAIN        0x20000     // and then it starts again

#define DEVICES      0xfec00000  // the chip that passes on the interrupts of devices. It has the same place in every PC
#define BEATS        10          // so often does the timer come for each tick, because a touchpad can't wait for a whole one

__attribute__((used, section(".limine_requests")))
static volatile struct limine_efi_system_table_request table_request = {
    .id = LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_tsc_frequency_request speed_request = {
    .id = LIMINE_TSC_FREQUENCY_REQUEST_ID,
};

static volatile uint32_t *registers;  // or NULL if they aren't in the memory
static uint64_t start, per_tick;      // in cycles of the processor

int uefi_is_here(void) {
    return table_request.response && speed_request.response;
}

static void put(uint32_t which, uint32_t value) {
    if (registers)
        registers[which / 4] = value;
    else
        set_register(REGISTERS + which / 16, value);
}

static uint64_t get_register(uint32_t number) {
    uint32_t low, high;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(number));
    return (uint64_t)high << 32 | low;
}

void uefi_timer_start(int interrupt) {
    outb(0x21, 0xff);  // the two classic controllers stay quiet, if they're there
    outb(0xa1, 0xff);
    volatile uint32_t *devices = (volatile uint32_t *)(memory_window + DEVICES);
    for (uint32_t i = 0; i < 120; i++) {  // nobody here waits for interrupts that UEFI has asked for
        devices[0] = 16 + 2 * i;
        devices[4] = OFF;
    }

    const uint64_t place = get_register(PLACE);
    if (!(place & NOT_IN_MEMORY))
        registers = (volatile uint32_t *)(memory_window + (place & 0xffffff000));
    set_register(PLACE, place | ON);
    put(PRIORITY, 0);
    put(SWITCH, 0x1ff);
    put(OLD_CHIPS, OFF);
    put(DIVIDE, 3);  // that's 16

    // Nobody knows how fast this timer counts. But the bootloader has measured how fast the processor does.
    per_tick = speed_request.response->frequency / TICKS_PER_SECOND;
    put(TIMER, OFF);
    put(START, -1);
    for (start = cycles(); cycles() - start < per_tick;)
        ;
    const uint32_t left = registers ? registers[LEFT / 4] : get_register(REGISTERS + LEFT / 16);
    put(TIMER, AGAIN | interrupt);
    put(START, -1 - left > BEATS ? (-1 - left) / BEATS : 1);
}

void uefi_done(void) {
    put(DONE, 0);
}

// The timer comes 10 times for each tick. That's how often this looks for the next byte while there are any, and for the first one
// once in a tick. The ticks come from the processor's own count, so that they're right even if the timer had to wait.
void uefi_beat(void) {
    static int busy;
    const uint64_t now = (cycles() - start) / per_tick;
    if (now != ticks || busy)
        busy = ps2_read() ? 5 * BEATS : busy ? busy - 1 : 0;
    ticks = now;
}

// Calls UEFI's function for that. It knows the memory only at its real addresses, so for once, RYGAN's page tables need to have
// those, too. It expects what it gets in other registers than C does here.
void uefi_leave(int off) {
    if (!uefi_is_here())
        return;
    const uint64_t *table = (const uint64_t *)(memory_window + (uint64_t)table_request.response->address);
    const uint64_t *functions = (const uint64_t *)(memory_window + table[11]);
    const uint64_t flags = interrupts_off();
    uint64_t place, what = off ? 2 : 0;
    asm volatile("mov %%cr3, %0" : "=r"(place));
    uint64_t *tables = (uint64_t *)(memory_window + place / PAGE * PAGE);
    for (int i = 0; i < 256; i++)
        tables[i] = tables[256 + i];
    asm volatile("mov %%cr3, %%rax\n mov %%rax, %%cr3\n"
                 "mov %%rsp, %%rbx\n and $-16, %%rsp\n sub $32, %%rsp\n"
                 "xor %%edx, %%edx\n xor %%r8, %%r8\n xor %%r9, %%r9\n"
                 "call *%1\n"
                 "mov %%rbx, %%rsp"
                 : "+c"(what) : "S"(functions[13]) : "rax", "rbx", "rdx", "r8", "r9", "r10", "r11", "memory");
    interrupts_restore(flags);
}
