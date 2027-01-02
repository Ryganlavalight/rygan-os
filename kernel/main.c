// RYGAN's kernel. The bootloader loads it into memory and jumps to start().
#include "kernel.h"
#include "limine.h"

// This is the first thing that RYGAN says when it starts.
#define GREETING "Hello from RYGAN " VERSION

// The kernel asks for what it needs to know, such as where the screen is (screen.c), and the bootloader fills in the answers
// before kmain() starts. Limine made the rules for that, a bootloader that RYGAN used before it had its own. This is
// revision 4 of them, because from 5 on, the processor input for the classic interrupt controllers is closed (interrupts.c).
__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[] = LIMINE_BASE_REVISION(4);

// The kernel's own stack fills up from its end to its start. This switches to it from the bootloader's.
__attribute__((aligned(PAGE))) uint8_t stack[0x11000];
asm(".globl start\n"
    "start:\n"
    "lea stack + 0x11000(%rip), %rsp\n"
    "call kmain");

_Noreturn static void give_up(const char *reason) {
    print("RYGAN can't start: ");
    print(reason);
    for (;;)
        asm volatile("hlt");
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision) || !screen_start())
        give_up("the bootloader didn't say where the screen is\n");
    interrupts_start();
    if (!memory_start())
        give_up("the bootloader didn't say where the memory is\n");
    memory_hide(stack);
    if (!memory_test())
        give_up("the memory self-test failed\n");
    timer_start();
    pci_start();

    const char *problem = desktop_start();
    usb_start();
    print(GREETING "\n\n");
    if (problem)
        print(problem);
    memory_print();
    print(" Self-test passed.\n");
    files_start();
    settings_start();
    desktop_ready();
    files_update();
    ai_start();
    clock_start();
    line_start();
    editor_start();
    network_start();
    background_start();
    print("\nNew: " WHATS_NEW "\nType help to see what RYGAN can do.\n\n");
    shell();
}
