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

// These two jobs run next to the command line, in the status bar.
static void clock(void) {
    for (;;) {
        char text[32];
        screen_bar(uptime(text), 0);
        job_sleep(TICKS_PER_SECOND - ticks % TICKS_PER_SECOND);
    }
}

static void counter(void) {
    for (uint64_t count = 0;; count++) {
        char text[21] = { 0 };
        screen_bar(digits(text + 20, count, 10), 12);
        job_sleep(TICKS_PER_SECOND / 10);
    }
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision) || !screen_start())
        give_up("Limine is too old or found no 32-bit screen\n");
    print("Hello from RYGAN\n\n");
    interrupts_start();

    if (!memory_start())
        give_up("Limine didn't say where the memory is\n");
    if (!memory_test())
        give_up("the memory self-test failed\n");
    memory_print();
    print(" Self-test passed.\n");
    job_start(clock);
    job_start(counter);
    files_start();
    print("\nType help to see what RYGAN can do.\n\n");
    shell();
}
