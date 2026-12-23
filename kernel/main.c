// RYGAN's kernel. Limine loads it into memory and jumps to start().
#include "kernel.h"
#include "limine.h"

// Limine looks between these two markers for what the kernel asks of it, such
// as the screen (screen.c), and fills in the answers before kmain() starts.
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;

// Revision 4 of Limine's rules, because from 5 on it closes the processor
// input that the classic interrupt controllers use (interrupts.c).
__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(4);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

// Switches from Limine's stack to the kernel's own, which is in linker.ld.
__attribute__((naked)) void start(void) {
    asm("mov $stack_top, %rsp\n"
        "call kmain");
}

_Noreturn static void give_up(const char *reason) {
    print("RYGAN can't start: ");
    print(reason);
    for (;;)
        asm volatile("hlt");
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision) || !screen_start())
        give_up("Limine is too old or found no 32-bit screen\n");
    print("Hello from RYGAN\n\n");
    interrupts_start();

    if (!memory_start())
        give_up("Limine didn't say where the memory is\n");
    int passed = memory_test();
    print("Memory: ");
    print_number(memory_total >> 20);
    print(" MB, ");
    print_number(memory_left >> 20);
    print(passed ? " MB free. Self-test passed.\n\n" : " MB free. SELF-TEST FAILED.\n\n");
    print("Type something. Esc crashes RYGAN on purpose.\n\n");

    for (uint64_t shown = -1;;) {
        if (shown != ticks / TICKS_PER_SECOND) {
            shown = ticks / TICKS_PER_SECOND;
            screen_bar("RYGAN", uptime());
        }
        for (char c; (c = keyboard_read());) {
            if (c == ESC)
                asm volatile("1: push $0\n"  // fill up the stack
                             "jmp 1b");
            print_char(c);
        }
        asm volatile("hlt");  // sleep until the next tick or key
    }
}
