// The end of the climb. boot.S calls main64() as soon as the processor is in 64-bit mode.
#include "../kernel/font.h"

// What the BIOS says about the screen.
extern struct __attribute__((packed)) {
    uint8_t before[16];
    uint16_t pitch;    // how many bytes a row of dots takes
    uint8_t between[22];
    uint32_t picture;  // where the picture is in memory
} mode;

// Writes a text with letters twice as big as in the font, and returns where the next one goes.
static int write(int x, int y, const char *text) {
    for (; *text; text++, x += 16)
        for (int row = 0; row < 32; row++)
            for (int column = 0; column < 16; column++)
                if (font[(uint8_t)*text][row / 2] & 0x80 >> column / 2)
                    ((uint32_t *)(uint64_t)(mode.picture + (y + row) * mode.pitch))[x + column] = 0xffffff;
    return x;
}

void main64(void) {
    char number[21], *digit = number + 20;
    *digit = 0;
    for (uint64_t rest = -1; rest; rest /= 10)  // the biggest number that fits in 64 bits
        *--digit = '0' + rest % 10;
    write(100, 160, "Hello from 64-bit mode!");
    int x = write(100, 200, "The processor can count to ");
    x = write(x, 200, digit);
    write(x, 200, " now.");
    write(100, 240, "In the 16-bit mode we came from, that was 65535.");
    write(100, 280, "The 32-bit mode in between painted the green part.");
}
