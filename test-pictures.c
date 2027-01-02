// What test-pictures.sh runs: it draws a picture, also at places where only a part of it is inside of the window, and asks which
// keys are held down.
#include <stdio.h>
#include "programs/rygan.h"

int main(void) {
    static uint32_t dots[100 * 100];
    for (int y = 0; y < 100; y++)
        for (int x = 0; x < 100; x++)
            dots[y * 100 + x] = (uint32_t)(x << 16 | y << 8 | 0x80);
    window("Dots", 40, 15);
    draw_dots(120, 70, dots, 100, 100);
    draw_dots(-60, -70, dots, 100, 100);
    draw_dots(310, 210, dots, 100, 100);
    draw_dots(1 << 30, 1 << 30, dots, 100, 100);
    while (!is_held(KEY_RIGHT) || !is_held(HELD_CONTROL))
        wait_key();
    window("both are down", 20, 3);
    while (is_held(KEY_RIGHT) || is_held(HELD_CONTROL))
        ;
    window("both are up", 20, 3);
    while (key() != KEY_ESCAPE)  // it's a game now, so it gets Esc, too
        ;
    window("Esc came", 20, 3);
}
