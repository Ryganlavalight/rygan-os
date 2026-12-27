// Cells are born, live and die. Just watch.
#include "rygan.h"

#define WIDTH  80
#define HEIGHT 24

static uint8_t cells[HEIGHT][WIDTH], next[HEIGHT][WIDTH];

static void set(int x, int y, int alive) {
    cells[y][x] = alive;
    put(x, y, alive ? '\xdb' : ' ', 0x44cc44);
}

static void start_over(void) {
    static uint32_t random;
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            random = (random + ticks()) * 1664525 + 1013904223;
            set(x, y, random >> 30 == 0);
        }
}

// A cell with 3 neighbours is born, and one with 2 or 3 lives on. All others die. The edges touch the ones across.
static void step(void) {
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            int neighbours = -cells[y][x];
            for (int i = 0; i < 9; i++)
                neighbours += cells[(y + i / 3 + HEIGHT - 1) % HEIGHT][(x + i % 3 + WIDTH - 1) % WIDTH];
            next[y][x] = neighbours == 3 || (neighbours == 2 && cells[y][x]);
        }
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            if (next[y][x] != cells[y][x])
                set(x, y, next[y][x]);
}

void main(void) {
    if (columns() < WIDTH || rows() <= HEIGHT) {
        print("Life needs a bigger screen.\n");
        return;
    }
    clear();
    const char *text = "Press Enter for new cells. Esc stops.";
    for (int i = 0; text[i]; i++)
        put(i, HEIGHT, text[i], 0xaaaaaa);
    for (start_over();; step()) {
        sleep(10);
        if (key() == '\n')
            start_over();
    }
}
