// RYGAN's kernel. Limine loads it into memory and jumps to kmain().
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

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision) || !screen_start()) {
        print("RYGAN can't start: Limine is too old or found no 32-bit screen\n");
        for (;;)
            asm volatile("hlt");
    }
    print("Hello from RYGAN\n\nType something. Esc crashes RYGAN on purpose.\n\n");
    interrupts_start();

    for (uint64_t shown = -1;;) {
        if (shown != ticks / TICKS_PER_SECOND) {
            shown = ticks / TICKS_PER_SECOND;
            screen_bar("RYGAN", uptime());
        }
        for (char c; (c = keyboard_read());) {
            if (c == ESC)
                *(volatile char *)0xdead000 = 0;  // no memory lives at this address
            print_char(c);
        }
        asm volatile("hlt");  // sleep until the next tick or key
    }
}
