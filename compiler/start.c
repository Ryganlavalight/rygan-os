// A part of every program that RYGAN's compiler makes. Many programs ask something, like "Your name? ", without a line break at
// the end. musl would keep that back until there is one, so this makes it write everything right away.
#include <stdio.h>

__attribute__((constructor)) static void start(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
}
