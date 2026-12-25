// The desktop: a wallpaper with the mouse pointer on top. It's put together in memory, and only finished parts go to
// the screen, so nothing flickers.
#include "font.h"
#include "kernel.h"

#define SCALE 2  // screen pixels per dot of the pointer, as for text
#define BLACK 0x000000
#define WHITE 0xffffff
#define GREEN 0x2e8b2e
#define PANEL 0x0b140b

static const char pointer[18][13] = {
    "X           ",
    "XX          ",
    "XoX         ",
    "XooX        ",
    "XoooX       ",
    "XooooX      ",
    "XoooooX     ",
    "XooooooX    ",
    "XoooooooX   ",
    "XooooooooX  ",
    "XoooooooooX ",
    "XooooooXXXXX",
    "XoooXooX    ",
    "XooX XooX   ",
    "XoX  XooX   ",
    "XX    XooX  ",
    "X     XooX  ",
    "       XX   ",
};
#define POINTER_WIDTH  (12 * SCALE)
#define POINTER_HEIGHT (18 * SCALE)

static uint32_t *picture;  // what belongs on the screen
static uint32_t width, height;
static uint32_t pointer_x, pointer_y;

// A panel of dots, 64 of them next to each other. Those that make up the name are lit.
static uint32_t wallpaper(uint32_t x, uint32_t y) {
    uint32_t size = width / 64, column = x / size - 10, row = y / size - (height / size - 14) / 2;
    if (x % size < 2 || y % size < 2)
        return BLACK;
    // A letter is 8 dots wide, and every ninth column stays dark.
    return column < 45 && row < 16 && font[(uint8_t)"RYGAN"[column / 9]][row] & (0x80 >> column % 9) ? GREEN : PANEL;
}

static void paint(uint32_t left, uint32_t top, uint32_t wide, uint32_t high) {
    for (uint32_t y = top; y < top + high && y < height; y++)
        for (uint32_t x = left; x < left + wide && x < width; x++) {
            uint32_t column = x - pointer_x, row = y - pointer_y;  // left of and above the pointer, these are huge
            char dot = column < POINTER_WIDTH && row < POINTER_HEIGHT ? pointer[row / SCALE][column / SCALE] : ' ';
            picture[y * width + x] = dot == 'X' ? BLACK : dot == 'o' ? WHITE : wallpaper(x, y);
        }
}

static void move_pointer(uint32_t x, uint32_t y) {
    uint32_t old_x = pointer_x, old_y = pointer_y;
    pointer_x = x;
    pointer_y = y;
    paint(old_x, old_y, POINTER_WIDTH, POINTER_HEIGHT);
    paint(x, y, POINTER_WIDTH, POINTER_HEIGHT);
    screen_show(picture, x, y, POINTER_WIDTH, POINTER_HEIGHT);
    screen_show(picture, old_x, old_y, POINTER_WIDTH, POINTER_HEIGHT);
}

void desktop(void) {
    screen_size(&width, &height);
    picture = memory_take(width * height * sizeof *picture);
    if (!picture) {
        print("There isn't enough memory for the desktop.\n");
        return;
    }
    if (!mouse_start()) {
        print("RYGAN can't find a mouse.\n");
        memory_give_back(picture);
        return;
    }
    keyboard_escape = 0;
    pointer_x = width / 2;
    pointer_y = height / 2;
    paint(0, 0, width, height);
    screen_graphics();
    screen_show(picture, 0, 0, width, height);

    while (!keyboard_escape) {
        uint32_t x, y;
        if (mouse_read(&x, &y))  // both go up to 65535
            move_pointer(x * width >> 16, y * height >> 16);
        job_sleep(1);
    }
    while (keyboard_read())  // these keys were meant for the desktop
        ;
    mouse_stop();
    memory_give_back(picture);
    screen_text();
}
