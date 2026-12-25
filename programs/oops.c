// Crashes on purpose, to show that this doesn't bother RYGAN.
#include "rygan.h"

void main(void) {
    print("I'm going to write all over RYGAN now.\n");
    *(volatile uint64_t *)0xffffffff80000000 = 0;  // the first bytes of the kernel
    print("That worked, so there is a hole in the wall. Tell Claude.\n");
}
