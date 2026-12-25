// The desktop: windows on a wallpaper, with the mouse pointer on top. It's put together in memory, and only finished
// parts go to the screen, so nothing flickers.
#include "font.h"
#include "kernel.h"

#define GREEN 0x2e8b2e
#define PANEL 0x0b140b
#define DARK  0x444444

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

static const char *const instructions[] = {
    "Drag this window by its bar.",
    "Click it to bring it to the",
    "front. [X] closes it.",
    "",
    "Click the wallpaper to open",
    "a new window.",
    "",
    "Esc goes back.",
};
#define ROWS          (sizeof instructions / sizeof *instructions)
#define WINDOW_WIDTH  (30 * CHAR_W)
#define WINDOW_HEIGHT ((ROWS + 2) * CHAR_H)  // the bar, the text, and half a row of space above and below it
#define FRAME         2                      // pixels
#define CLOSE         (4 * CHAR_W)           // this much of the bar, at its right end, closes the window

struct window {
    uint32_t x, y, width, height;  // on the screen
    uint32_t *picture;             // what's in it, even where another window covers it
    uint64_t number;
};

// From the back to the front. The first one is the wallpaper.
// shortcut: no more than 16 windows, make this a list when that isn't enough
static struct window windows[1 + 16];
static size_t count;
static uint64_t opened;            // the number of the newest window

static uint32_t *picture;          // what belongs on the screen
static uint32_t width, height;
static uint32_t pointer_x, pointer_y;
static int dragging;               // 1 while the window at the front follows the pointer,
static uint32_t grab_x, grab_y;    // which holds it at this place

// A panel of dots, 64 of them next to each other. Those that make up the name are lit.
static uint32_t wallpaper(uint32_t x, uint32_t y) {
    uint32_t size = width / 64, column = x / size - 10, row = y / size - (height / size - 14) / 2;
    if (x % size < 2 || y % size < 2)
        return BLACK;
    // A letter is 8 dots wide, and every ninth column stays dark.
    return column < 45 && row < 16 && font[(uint8_t)"RYGAN"[column / 9]][row] & (0x80 >> column % 9) ? GREEN : PANEL;
}

static uint32_t smaller(uint32_t a, uint32_t b) {
    return a < b ? a : b;
}

static uint32_t larger(uint32_t a, uint32_t b) {
    return a > b ? a : b;
}

// Puts a part of the picture together: the windows from the back to the front, then the pointer.
static void paint(uint32_t left, uint32_t top, uint32_t wide, uint32_t high) {
    uint32_t right = smaller(left + wide, width), bottom = smaller(top + high, height);
    for (struct window *window = windows; window < windows + count; window++) {
        uint32_t from = larger(left, window->x), to = smaller(right, window->x + window->width);
        uint32_t end = smaller(bottom, window->y + window->height);
        for (uint32_t y = larger(top, window->y); y < end && from < to; y++)
            memcpy(picture + y * width + from, window->picture + (y - window->y) * window->width + from - window->x,
                   (to - from) * sizeof *picture);
    }
    for (uint32_t y = pointer_y; y < pointer_y + POINTER_HEIGHT && y < height; y++)
        for (uint32_t x = pointer_x; x < pointer_x + POINTER_WIDTH && x < width; x++) {
            char dot = pointer[(y - pointer_y) / SCALE][(x - pointer_x) / SCALE];
            if (dot != ' ')
                picture[y * width + x] = dot == 'X' ? BLACK : WHITE;
        }
}

// Something went from one place to another. The new place comes first, so that it's never gone.
static void show_move(uint32_t old_x, uint32_t old_y, uint32_t x, uint32_t y, uint32_t wide, uint32_t high) {
    paint(old_x, old_y, wide, high);
    paint(x, y, wide, high);
    screen_show(picture, x, y, wide, high);
    screen_show(picture, old_x, old_y, wide, high);
}

static void write(struct window *window, uint32_t x, uint32_t y, const char *text, uint32_t ink, uint32_t behind) {
    for (; *text; x += CHAR_W)
        draw_char(window->picture + y * window->width + x, window->width, *text++, ink, behind);
}

// The window at the front has a brighter frame and bar than the others.
static void draw_frame(struct window *window, int front) {
    uint32_t ink = front ? BLACK : GREY, behind = front ? GREY : DARK;
    for (uint32_t y = 0; y < window->height; y++)
        for (uint32_t x = 0; x < window->width; x++)
            if (y < CHAR_H || y >= window->height - FRAME || x < FRAME || x >= window->width - FRAME)
                window->picture[y * window->width + x] = behind;
    char number[21] = { 0 };
    write(window, CHAR_W, 0, "Window", ink, behind);
    write(window, 8 * CHAR_W, 0, digits(number + 20, window->number, 10), ink, behind);
    write(window, window->width - CLOSE, 0, "[X]", ink, behind);
}

static void show_all(void) {
    for (size_t i = 1; i < count; i++)
        draw_frame(&windows[i], i == count - 1);
    paint(0, 0, width, height);
    screen_show(picture, 0, 0, width, height);
}

// Windows stay on the screen as a whole, so you can always get at their bar.
static uint32_t within(int place, int most) {
    return place < 0 || most < 0 ? 0 : place > most ? most : place;
}

static void open_window(int x, int y) {
    if (count == sizeof windows / sizeof *windows)
        return;
    uint32_t *inside = memory_take(WINDOW_WIDTH * WINDOW_HEIGHT * sizeof *inside);
    if (!inside)
        return;
    struct window *window = &windows[count++];
    *window = (struct window){ within(x, width - WINDOW_WIDTH), within(y, height - WINDOW_HEIGHT),
                               WINDOW_WIDTH, WINDOW_HEIGHT, inside, ++opened };
    for (size_t i = 0; i < ROWS; i++)
        write(window, CHAR_W, CHAR_H * (i + 1) + CHAR_H / 2, instructions[i], GREY, BLACK);
}

static void move_pointer(uint32_t x, uint32_t y) {
    uint32_t old_x = pointer_x, old_y = pointer_y;
    pointer_x = x;
    pointer_y = y;
    show_move(old_x, old_y, x, y, POINTER_WIDTH, POINTER_HEIGHT);
}

static void drag(void) {
    struct window *front = &windows[count - 1];
    uint32_t old_x = front->x, old_y = front->y;
    front->x = within(pointer_x - grab_x, width - front->width);
    front->y = within(pointer_y - grab_y, height - front->height);
    show_move(old_x, old_y, front->x, front->y, front->width, front->height);
}

// Someone pressed the button. The window under the pointer comes to the front, and its bar can do more than that.
static void press(void) {
    size_t i = count - 1;
    while (i && (pointer_x - windows[i].x >= windows[i].width || pointer_y - windows[i].y >= windows[i].height))
        i--;
    if (!i) {
        open_window(pointer_x - WINDOW_WIDTH / 2, pointer_y - WINDOW_HEIGHT / 2);
    } else {
        struct window window = windows[i];
        for (; i < count - 1; i++)
            windows[i] = windows[i + 1];
        windows[i] = window;
        grab_x = pointer_x - window.x;
        grab_y = pointer_y - window.y;
        if (grab_y < CHAR_H && grab_x < window.width - CLOSE) {
            dragging = 1;
        } else if (grab_y < CHAR_H) {
            memory_give_back(window.picture);
            count--;
        }
    }
    show_all();
}

void desktop(void) {
    screen_size(&width, &height);
    picture = memory_take(2 * width * height * sizeof *picture);  // the second half is for the wallpaper
    if (!picture) {
        print("There isn't enough memory for the desktop.\n");
        return;
    }
    if (!mouse_start()) {
        print("RYGAN can't find a mouse.\n");
        memory_give_back(picture);
        return;
    }
    keyboard_escape = dragging = opened = 0;
    pointer_x = width / 2;
    pointer_y = height / 2;
    windows[0] = (struct window){ 0, 0, width, height, picture + width * height, 0 };
    count = 1;
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++)
            windows[0].picture[y * width + x] = wallpaper(x, y);
    open_window(width / 2 - WINDOW_WIDTH * 3 / 4, height / 2 - WINDOW_HEIGHT * 3 / 4);
    open_window(width / 2 - WINDOW_WIDTH / 4, height / 2 - WINDOW_HEIGHT / 4);
    screen_graphics();
    show_all();

    int button = 0;
    while (!keyboard_escape) {
        uint32_t x, y;
        for (int before = button; mouse_read(&x, &y, &button); before = button) {  // x and y go up to 65535
            move_pointer(x * width >> 16, y * height >> 16);
            if (dragging)
                drag();
            dragging &= button;
            if (button && !before)
                press();
        }
        job_sleep(1);
    }
    while (keyboard_read())  // these keys were meant for the desktop
        ;
    mouse_stop();
    while (count > 1)
        memory_give_back(windows[--count].picture);
    memory_give_back(picture);
    screen_text();
}
