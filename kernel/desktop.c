// The desktop: windows on a wallpaper, a taskbar below them and the mouse pointer on top. It's put together in memory, and
// only finished parts go to the screen, so nothing flickers.
#include "font.h"
#include "kernel.h"

#define PANEL  0x0b140b       // the wallpaper's dark dots
#define SHADE  0x222222       // the taskbar
#define BAR    24             // how high the taskbar, the windows' bars and the lines of the menu are, in pixels
#define MARGIN 8              // the space around the text in a window
#define TAB    (16 * CHAR_W)  // how wide the menu and the buttons on the taskbar are
#define ROWS   500            // how many rows the terminal remembers, with those that you see
#define WHEEL  3              // how many rows a step of the mouse wheel is
#define CLOSE  (4 * CHAR_W)   // this much of a window's bar, at its right end, closes it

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
#define POINTER_WIDTH  12
#define POINTER_HEIGHT 18

struct window {
    const char *name;
    struct text text;              // what the app writes on
    uint32_t x, y, width, height;  // on the screen
    uint32_t *picture;             // what's in it, even where another window covers it
};

enum { TERMINAL, NOTES, MONITOR, APPS };
static struct window apps[APPS] = {
    { .name = "Terminal", .text = { .columns = 80, .rows = 25, .cursor = 1 } },
    { .name = "Notes", .text = { .columns = 60, .rows = 20, .cursor = 1 } },
    { .name = "System monitor", .text = { .columns = 39, .rows = 7 } },
};
static int open[APPS], count;      // the apps that are open, from the back to the front

static struct window wallpaper, taskbar, menu;
static int menu_open, chosen;      // chosen is the app in the menu that the pointer is on, or -1

static uint32_t *picture;          // what belongs on the screen
static uint32_t width, height;
static uint32_t pointer_x, pointer_y;
static int dragging;               // 1 while the window at the front follows the pointer,
static uint32_t grab_x, grab_y;    // which holds it at this place

static uint32_t smaller(uint32_t a, uint32_t b) {
    return a < b ? a : b;
}

static uint32_t larger(uint32_t a, uint32_t b) {
    return a > b ? a : b;
}

static uint32_t within(int place, int most) {
    return place < 0 ? 0 : place > most ? most : place;
}

// Adds the part of a window that's between these edges to the picture.
static void add(struct window *window, uint32_t left, uint32_t top, uint32_t right, uint32_t bottom) {
    left = larger(left, window->x);
    right = smaller(right, window->x + window->width);
    bottom = smaller(bottom, window->y + window->height);
    for (uint32_t y = larger(top, window->y); y < bottom && left < right; y++)
        memcpy(picture + y * width + left, window->picture + (y - window->y) * window->width + left - window->x,
               (right - left) * sizeof *picture);
}

// Puts a part of the picture together, from the back to the front.
static void paint(uint32_t left, uint32_t top, uint32_t wide, uint32_t high) {
    uint32_t right = smaller(left + wide, width), bottom = smaller(top + high, height);
    add(&wallpaper, left, top, right, bottom);
    for (int i = 0; i < count; i++)
        add(&apps[open[i]], left, top, right, bottom);
    add(&taskbar, left, top, right, bottom);
    if (menu_open)
        add(&menu, left, top, right, bottom);
    for (uint32_t y = pointer_y; y < pointer_y + POINTER_HEIGHT && y < height; y++)
        for (uint32_t x = pointer_x; x < pointer_x + POINTER_WIDTH && x < width; x++) {
            char dot = pointer[y - pointer_y][x - pointer_x];
            if (dot != ' ')
                picture[y * width + x] = dot == 'X' ? BLACK : WHITE;
        }
}

static void show(struct window *window) {
    paint(window->x, window->y, window->width, window->height);
    screen_show(picture, window->x, window->y, window->width, window->height);
}

// Something went from one place to another. The new place comes first, so that it's never gone.
static void show_move(uint32_t old_x, uint32_t old_y, uint32_t x, uint32_t y, uint32_t wide, uint32_t high) {
    paint(old_x, old_y, wide, high);
    paint(x, y, wide, high);
    screen_show(picture, x, y, wide, high);
    screen_show(picture, old_x, old_y, wide, high);
}

static void fill(struct window *window, uint32_t left, uint32_t top, uint32_t wide, uint32_t high, uint32_t color) {
    for (uint32_t y = top; y < top + high; y++)
        for (uint32_t x = left; x < left + wide; x++)
            window->picture[y * window->width + x] = color;
}

// Writes in the middle of a bar that starts at this height.
static void write(struct window *window, uint32_t x, uint32_t top, const char *text, uint32_t ink, uint32_t paper) {
    for (; *text; x += CHAR_W)
        draw_char(window->picture + (top + (BAR - CHAR_H) / 2) * window->width + x, window->width, 1, *text++, ink, paper);
}

// The window at the front has a brighter frame than the others.
static void draw_frame(struct window *window, int front) {
    uint32_t ink = front ? BLACK : GREY, paper = front ? GREY : DARK;
    fill(window, 0, 0, window->width, BAR, paper);
    fill(window, 0, BAR, 1, window->height - BAR, paper);
    fill(window, window->width - 1, BAR, 1, window->height - BAR, paper);
    fill(window, 0, window->height - 1, window->width, 1, paper);
    write(window, MARGIN, 0, window->name, ink, paper);
    write(window, window->width - CLOSE, 0, "[X]", ink, paper);
}

// Finds the app with this place on the taskbar, where 0 is the menu's button and the open apps come after it.
static int app_at(uint32_t place) {
    for (int app = 0; app < APPS; app++)
        for (int i = 0; i < count; i++)
            if (open[i] == app && !--place)
                return app;
    return -1;
}

static void draw_button(uint32_t place, const char *name, int lit) {
    fill(&taskbar, place * TAB, 0, TAB, BAR, lit ? GREY : SHADE);
    write(&taskbar, place * TAB + MARGIN, 0, name, lit ? BLACK : GREY, lit ? GREY : SHADE);
}

static void draw_taskbar(void) {
    fill(&taskbar, 0, 0, width, BAR, SHADE);
    draw_button(0, "Apps", menu_open);
    for (int place = 1, app; (app = app_at(place)) >= 0; place++)
        draw_button(place, apps[app].name, app == open[count - 1]);
    char text[9];
    const char *time = clock_time(text);
    write(&taskbar, width - MARGIN - (text + 8 - time) * CHAR_W, 0, time, GREY, SHADE);
}

static void draw_menu(void) {
    fill(&menu, 0, 0, menu.width, menu.height, GREY);
    for (int app = 0; app < APPS; app++) {
        fill(&menu, 1, 1 + app * BAR, menu.width - 2, BAR, app == chosen ? GREY : BLACK);
        write(&menu, MARGIN, 1 + app * BAR, apps[app].name, app == chosen ? BLACK : GREY, app == chosen ? GREY : BLACK);
    }
}

static void show_all(void) {
    for (int i = 0; i < count; i++)
        draw_frame(&apps[open[i]], i == count - 1);
    draw_taskbar();
    draw_menu();
    show(&wallpaper);  // it's as big as the screen, so this is everything
}

static int is_over(struct window *window) {
    return pointer_x - window->x < window->width && pointer_y - window->y < window->height;
}

static void move_pointer(uint32_t x, uint32_t y) {
    uint32_t old_x = pointer_x, old_y = pointer_y;
    pointer_x = x;
    pointer_y = y;
    show_move(old_x, old_y, x, y, POINTER_WIDTH, POINTER_HEIGHT);

    int before = chosen;
    chosen = is_over(&menu) ? (int)within(y - menu.y - 1, APPS * BAR - 1) / BAR : -1;
    if (menu_open && chosen != before) {
        draw_menu();
        show(&menu);
    }
}

// Windows stay above the taskbar as a whole, so you can always get at their bar.
static void drag(void) {
    struct window *front = &apps[open[count - 1]];
    uint32_t old_x = front->x, old_y = front->y;
    front->x = within(pointer_x - grab_x, width - front->width);
    front->y = within(pointer_y - grab_y, taskbar.y - front->height);
    show_move(old_x, old_y, front->x, front->y, front->width, front->height);
}

static void close(int app) {
    int left = 0;
    for (int i = 0; i < count; i++)
        if (open[i] != app)
            open[left++] = open[i];
    count = left;
}

// The terminal's text has more rows than its window. This copies those that should be in the window now.
static void show_terminal(void) {
    struct window *window = &apps[TERMINAL];
    struct text *text = &window->text;
    uint64_t flags = interrupts_off();
    size_t back = text->back, above = text->above;
    const volatile uint32_t *from = text->at - back * CHAR_H * text->width;
    interrupts_restore(flags);
    for (size_t y = 0; y < text->rows * CHAR_H; y++, from += text->width)
        memcpy(window->picture + (BAR + MARGIN + y) * window->width + MARGIN, (const void *)from, text->width * sizeof *from);

    // While you look at older text, a bar at the right shows where in all of it you are.
    uint32_t high = window->height - BAR - 1, bar = larger(high * text->rows / (above + text->rows), BAR / 2);
    fill(window, window->width - MARGIN + 2, BAR, MARGIN - 4, high, BLACK);
    if (back)
        fill(window, window->width - MARGIN + 2, BAR + (high - bar) * (above - back) / above, MARGIN - 4, bar, GREY);
}

// Finds the place in the list of open apps of the one that the pointer is on, or returns -1.
static int under_pointer(void) {
    int i = count - 1;
    while (i >= 0 && !is_over(&apps[open[i]]))
        i--;
    return i;
}

// Someone pressed the button. If that's about an app, its window comes to the front.
static void press(void) {
    int app = -1;
    if (menu_open) {
        app = chosen;
        menu_open = 0;
    } else if (is_over(&taskbar)) {
        menu_open = pointer_x < TAB;
        app = menu_open ? -1 : app_at(pointer_x / TAB);
    } else {
        int i = under_pointer();
        if (i < 0)
            return;
        app = open[i];
        struct window *window = &apps[app];
        grab_x = pointer_x - window->x;
        grab_y = pointer_y - window->y;
        if (grab_y >= BAR) {
            if (app == NOTES)
                notes_click(within(grab_x - MARGIN, window->text.columns * CHAR_W - 1) / CHAR_W,
                            within(grab_y - BAR - MARGIN, window->text.rows * CHAR_H - 1) / CHAR_H);
        } else if (grab_x < window->width - CLOSE) {
            dragging = 1;
        } else {
            close(app);
            keyboard_escape |= app == TERMINAL;  // stops a program that runs in there
            app = -1;
        }
    }
    if (app >= 0) {
        close(app);
        open[count++] = app;
    }
    keyboard_for = count && open[count - 1] == TERMINAL ? FOR_TERMINAL : FOR_DESKTOP;
    show_all();
}

static void work(void) {
    int button = 0, wheel, i;
    uint64_t next_second = 0;
    for (;; job_sleep(1)) {
        for (char key; (key = keyboard_read(FOR_DESKTOP));)  // before the mouse can bring another window to the front
            if (count && open[count - 1] == NOTES)
                notes_key(key);
        uint32_t x, y;
        for (int before = button; mouse_read(&x, &y, &button, &wheel); before = button) {  // x and y go up to 65535
            move_pointer(x * width >> 16, y * height >> 16);
            if (dragging)
                drag();
            dragging &= button;
            if (button && !before)
                press();
            if (wheel && (i = under_pointer()) >= 0 && open[i] == TERMINAL)
                text_scroll(&apps[TERMINAL].text, -wheel * WHEEL);
        }
        notes_show();
        if (ticks >= next_second) {
            next_second = ticks - ticks % TICKS_PER_SECOND + TICKS_PER_SECOND;
            monitor_show(&apps[MONITOR].text);
            draw_taskbar();  // for the clock
            show(&taskbar);
        }
        for (int i = 0; i < count; i++)
            if (apps[open[i]].text.changed) {
                apps[open[i]].text.changed = 0;
                if (open[i] == TERMINAL)
                    show_terminal();
                show(&apps[open[i]]);
            }
    }
}

// A panel of dots, 64 of them next to each other. Those that make up the name are lit.
static uint32_t dot(uint32_t x, uint32_t y) {
    uint32_t size = width / 64, column = x / size - 10, row = y / size - (height / size - 14) / 2;
    if (x % size < 2 || y % size < 2)
        return BLACK;
    // A letter is 8 dots wide, and every ninth column stays dark.
    return column < 45 && row < 16 && font[(uint8_t)"RYGAN"[column / 9]][row] & (0x80 >> column % 9) ? GREEN : PANEL;
}

const char *desktop_start(void) {
    screen_size(&width, &height);
    wallpaper = (struct window){ .width = width, .height = height };
    taskbar = (struct window){ .y = height - BAR, .width = width, .height = BAR };
    menu = (struct window){ .y = taskbar.y - APPS * BAR - 2, .width = TAB, .height = APPS * BAR + 2 };
    struct window *windows[3 + APPS] = { &wallpaper, &taskbar, &menu };
    for (int app = 0; app < APPS; app++) {
        struct window *window = windows[3 + app] = &apps[app];
        window->width = window->text.columns * CHAR_W + 2 * MARGIN;
        window->height = BAR + window->text.rows * CHAR_H + 2 * MARGIN;
        if (window->width > width || window->height > taskbar.y)
            return "This screen is too small for the desktop.\n";
        window->x = within(app == TERMINAL ? 40 : width - window->width - 40, width - window->width);
        window->y = within(app == MONITOR ? taskbar.y - window->height - 40 : 40, taskbar.y - window->height);
    }

    size_t size = width * height;
    for (int i = 0; i < 3 + APPS; i++)
        size += windows[i]->width * windows[i]->height;
    struct text *text = &apps[TERMINAL].text;
    size += ROWS * CHAR_H * text->columns * CHAR_W;
    picture = memory_take(size * sizeof *picture);
    if (!picture)
        return "There isn't enough memory for the desktop.\n";
    if (!mouse_start()) {
        memory_give_back(picture);
        return "RYGAN can't find a mouse, so there is no desktop.\n";
    }
    uint32_t *next = picture + width * height;
    for (int i = 0; i < 3 + APPS; i++) {
        windows[i]->picture = next;
        next += windows[i]->width * windows[i]->height;
    }
    for (int app = 0; app < APPS; app++) {
        text = &apps[app].text;
        text->at = apps[app].picture + (BAR + MARGIN) * apps[app].width + MARGIN;
        text->width = apps[app].width;
        if (app == TERMINAL) {
            text->at = next;
            text->width = text->columns * CHAR_W;
            text->below = ROWS - text->rows;
        }
        text->ink = GREY;
        text->scale = 1;
        text_clear(text);
    }
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++)
            wallpaper.picture[y * width + x] = dot(x, y);

    pointer_x = width / 2;
    pointer_y = height / 2;
    chosen = -1;
    terminal = &apps[TERMINAL].text;
    notes_page = &apps[NOTES].text;
    keyboard_for = FOR_DESKTOP;
    show_all();
    job_start(work);
    return NULL;
}
