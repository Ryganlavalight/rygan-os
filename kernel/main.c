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
    interrupts_start();
    if (!memory_start())
        give_up("Limine didn't say where the memory is\n");
    if (!memory_test())
        give_up("the memory self-test failed\n");

    const char *problem = desktop_start();
    print("Hello from RYGAN 1.4\n\n");
    if (problem)
        print(problem);
    memory_print();
    print(" Self-test passed.\n");
    files_start();
    editor_start();
    network_start();
    print("\nType help to see what RYGAN can do.\n\n");
    shell();
}
