// The desktop: windows on a wallpaper, a taskbar below them and the mouse pointer on top. It's put together in memory, and
// only finished parts go to the screen, so nothing flickers.
#include "font.h"
#include "kernel.h"

#define SHADE  0x222222       // the taskbar
#define BAR    24             // how high the taskbar, the windows' bars and the lines of the menu are, in pixels
#define MARGIN 8              // the space around the text in most windows
#define TAB    (16 * CHAR_W)  // how wide the buttons on the taskbar are
#define KEYS   (6 * CHAR_W)   // the menu is wider, because it also shows the keys for the apps
#define ROWS   500            // how many rows the terminal remembers, with those that you see
#define WHEEL  3              // how many rows a step of the mouse wheel is
#define EDGE   5              // this close to its edge, you change a window's size, and closer than three times that to a corner, both
#define FAR    6              // the pointer has to go so many pixels with the button down before that counts as dragging
#define SOON   20             // a new window opens after this many ticks, if nothing is in it until then
#define CLOSE  (4 * CHAR_W)   // this much of a window's bar, at its right end, closes it. As much before that changes its size
#define ICON   96             // how wide an icon on the wallpaper is with the space around it. This is room for names of 12
#define ICON_HIGH 84          // letters in a line, and there are two lines
#define FIRST_PROGRAM '6'     // the key for the window of a program
#define DOT    3              // an icon is a picture of 16 x 16 dots, and each one takes this many pixels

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
#define POINTER_MIDDLE 8      // of the ones below, which are as high as they're wide

// At the edge of a window, the pointer shows which way that goes. These are for left and right and for two of the corners. Up and
// down and the other corners are the same, turned.
static const char arrows[2][17][18] = { {
    "                 ",
    "                 ",
    "                 ",
    "    XX     XX    ",
    "   XoX     XoX   ",
    "  XooX     XooX  ",
    " XoooXXXXXXXoooX ",
    "XoooooooooooooooX",
    "XoooooooooooooooX",
    "XoooooooooooooooX",
    " XoooXXXXXXXoooX ",
    "  XooX     XooX  ",
    "   XoX     XoX   ",
    "    XX     XX    ",
    "                 ",
    "                 ",
    "                 ",
}, {
    "                 ",
    " XXXXXXXX        ",
    " XooooooX        ",
    " XoooooX         ",
    " XooooX          ",
    " XoooooX         ",
    " XooXoooX        ",
    " XoX XoooX       ",
    " XX   XoooX   XX ",
    "       XoooX XoX ",
    "        XoooXooX ",
    "         XoooooX ",
    "          XooooX ",
    "         XoooooX ",
    "        XooooooX ",
    "        XXXXXXXX ",
    "                 ",
} };

struct window {
    const char *name;
    struct text text;              // what the app writes on
    uint32_t x, y, width, height;  // on the screen
    uint32_t margin;               // the space around the text
    uint32_t *picture;             // what's in it, even where another window covers it
    int is_page;                   // 1 if it's the browser's. That only has a thin frame, and none when it fills the screen
    size_t least;                  // how many columns it needs if people may change its size, or 0 if they can't
    int place;                     // FREE, or one of the places below that it fills,
    uint32_t old_x, old_y, old_width, old_height;  // and then this is where it was before
};
enum { FREE, LEFT, RIGHT, WHOLE };
#define LEAST_ROWS 8
enum { LEFT_EDGE = 1, RIGHT_EDGE = 2, TOP_EDGE = 4, BOTTOM_EDGE = 8 };

enum { TERMINAL, FILER, EDITOR, BROWSER, MONITOR, CHOICES, LINUX_WINDOW, APPS, WINDOWS = APPS + PROGRAMS };  // programs come after the apps
static struct window apps[WINDOWS] = {
    { .name = "Terminal", .text = { .columns = 80, .rows = 25, .cursor = 1 }, .least = 30 },
    { .name = "Files", .text = { .columns = 64, .rows = 20 }, .least = 62 },
    { .name = "Editor", .text = { .columns = 70, .rows = 26, .cursor = 1 }, .least = 30 },
    { .name = "Browser" },         // this only stands for it in the menu, because it's a program
    { .name = "System monitor", .text = { .columns = 39, .rows = 7 } },
    { .name = "Settings", .text = { .columns = 64, .rows = 20 } },
    { .name = "Linux" },           // like the browser
};
static int open[WINDOWS], count;   // the apps that are open, from the back to the front
static volatile uint64_t is_new[PROGRAMS];  // since when a program has a window that isn't open yet, or 0
static volatile struct {
    size_t columns, rows;
} wanted[PROGRAMS];                // the size that a program wants for its window, or 0

static struct window wallpaper, taskbar, menu;
static int menu_open, chosen;      // chosen is the line in the menu that the pointer is on, or -1
static struct item listed[FILES];  // the programs on the disk
static int listed_count, in_menu;  // in_menu of them come first in the menu, so that the apps below stay in the same places
static int marked = -1;            // the icon that someone clicked on, or -1
#define ICONS_FILE SETTINGS "icons"  // for each icon that has a place, a line with its column, its row and its name
#define CLEAR 0xff000000           // in the picture of an icon that someone drags, what's behind it shows here
static uint16_t spots[APPS + FILES];  // the place of each icon. They're counted from the top to the bottom, and then from left to right
static char *kept;                 // what's in that file, or NULL if nobody has dragged an icon yet. Then they're in their usual order
static int keeps;                  // 1 if it has to go to the disk
static int held = -1;              // the icon that the button went down on, or -1
static int opens;                  // 1 if that was the second click
static int carries;                // 1 while that icon follows the pointer,
static struct window carried;      // which looks like this then

// The icons of the apps, next to each other. Those of programs show the first letter of their name.
static const char icons[16][APPS * 17] = {
    "                |                |                |                |                |                ",
    " XXXXXXXXXXXXXX |                |  XXXXXXXX      |     XXXXXX     |            XX  |       XX       |      XXXX      ",
    " X            X |  XXXXX         |  X      XX     |   XX  XX  XX   |            XX  |   X   XX   X   |     XXXXXX     ",
    " XXXXXXXXXXXXXX |  X    X        |  X      X X    |  X   X  X   X  |            XX  |  XXX XXXX XXX  |     X XX X     ",
    " X            X |  X     XXXXXX  |  X      XXXX   |  X  X    X  X  |        XX  XX  |   XXXXXXXXXX   |     XXXXXX     ",
    " X XX         X |  X          X  |  X         X   | XXXXXXXXXXXXXX |        XX  XX  |    XXX  XXX    |     XX  XX     ",
    " X  XX        X |  XXXXXXXXXXXX  |  X XXXXXXX X   | X   X    X   X |        XX  XX  |   XXX    XXX   |    XXXXXXXX    ",
    " X   XX       X |  X          X  |  X         X   | X   X    X   X |    XX  XX  XX  | XXXX      XXXX |   XXX    XXX   ",
    " X  XX        X |  X          X  |  X XXXXXXX X   | X   X    X   X |    XX  XX  XX  | XXXX      XXXX |  XXX      XXX  ",
    " X XX   XXXX  X |  X          X  |  X         X   | X   X    X   X | XX XX  XX  XX  |   XXX    XXX   |  XX        XX  ",
    " X            X |  X          X  |  X XXXXX   X   | XXXXXXXXXXXXXX | XX XX  XX  XX  |    XXX  XXX    | XXX        XXX ",
    " X            X |  X          X  |  X         X   |  X  X    X  X  | XX XX  XX  XX  |   XXXXXXXXXX   | XXX        XXX ",
    " X            X |  XXXXXXXXXXXX  |  X         X   |  X   X  X   X  | XX XX  XX  XX  |  XXX XXXX XXX  |  XXX      XXX  ",
    " XXXXXXXXXXXXXX |                |  XXXXXXXXXXX   |   XX  XX  XX   | XXXXXXXXXXXXXX |   X   XX   X   | XXXXX    XXXXX ",
    "                |                |                |     XXXXXX     |                |       XX       |  XXXXX  XXXXX  ",
    "                |                |                |                |                |                ",
};

static struct look look = { 0x0b140b, GREEN, LIT };
static uint32_t front_color = GREY;  // of the window at the front, and of what's picked in the menu and on the taskbar
static uint32_t *background;       // someone's own picture, or NULL
static uint32_t *volatile next_background;  // they come from other jobs, so this waits until the desktop has time
static struct look next_look;
static uint32_t next_front;
static volatile int has_news;      // there is a next one: 1 for the background, 2 for the colors, or both

static uint32_t *picture;          // what belongs on the screen
static uint32_t width, height;
static uint32_t pointer_x, pointer_y;
static int dragging;               // 1 while the window at the front follows the pointer,
static uint32_t grab_x, grab_y;    // which holds it at this place,
static int sizing;                 // or these edges of it follow the pointer
static uint32_t press_x, press_y;  // where the button went down
static int is_far;                 // 1 if the pointer has gone so far since then that it isn't just a click
static int is_stale;               // 1 if everything has to go to the screen again
static int selecting;              // 1 while the pointer selects text in the window at the front
static int has_selection;          // 1 if some of the terminal's text is selected, from one of these characters to the other
static size_t select_from, select_to;  // They're counted from the oldest one that it remembers
static volatile int wanted_app = -1;  // if something wants this app to come to the front
static int filer_goes;             // the Files app is only there because a program wants a file
static uint32_t news_x;            // where the taskbar says who wrote something

static uint32_t *canvas;           // while RYGAN shows how it starts, this is on the screen, and not the desktop. Otherwise NULL
static volatile uint64_t ready_at; // when that began, or 0 if it still has to wait

static void to_screen(uint32_t left, uint32_t top, uint32_t wide, uint32_t high) {
    if (!canvas)
        screen_show(picture, left, top, wide, high);
}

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

static int covers(const struct window *window, uint32_t left, uint32_t top, uint32_t right, uint32_t bottom) {
    return left >= window->x && top >= window->y && right <= window->x + window->width && bottom <= window->y + window->height;
}

static int is_over(struct window *window) {
    return pointer_x - window->x < window->width && pointer_y - window->y < window->height;
}

// Finds the place in the list of open apps of the one that the pointer is on, or returns -1.
static int under_pointer(void) {
    int i = count - 1;
    while (i >= 0 && !is_over(&apps[open[i]]))
        i--;
    return i;
}

// Tells which edges of a window the button would take hold of now. The ones next to [ ] and [X] are missing, so that you can't miss
// those two.
static int edges_under_pointer(void) {
    const int i = under_pointer();
    const struct window *window = i < 0 ? NULL : &apps[open[i]];
    if (!window || !window->least || window->place == WHOLE || dragging || selecting || menu_open)
        return 0;
    const uint32_t x = pointer_x - window->x, y = pointer_y - window->y, right = window->width - 1 - x,
        bottom = window->height - 1 - y;
    if (right < 2 * CLOSE && y < BAR)
        return 0;
    const uint32_t edge = window->is_page ? EDGE - 2 : EDGE;  // the page has its scroll bar there
    const int is_near = x < edge || right < edge || y < EDGE - 2 || bottom < edge;
    const int edges = (x < 3 * EDGE ? LEFT_EDGE : right < 3 * EDGE ? RIGHT_EDGE : 0)
        | (y < 3 * EDGE ? TOP_EDGE : bottom < 3 * EDGE ? BOTTOM_EDGE : 0);
    if (window->place)  // of a half, only the edge in the middle of the screen
        return window->place == LEFT && right < edge ? RIGHT_EDGE : window->place == RIGHT && x < edge ? LEFT_EDGE : 0;
    return is_near ? edges : 0;
}

static void put_dot(int x, int y, char dot) {
    if (dot != ' ' && x >= 0 && y >= 0 && x < (int)width && y < (int)height)
        picture[y * width + x] = dot == 'X' ? BLACK : WHITE;
}

// Puts a part of the picture together, from the back to the front.
static void paint(uint32_t left, uint32_t top, uint32_t wide, uint32_t high) {
    uint32_t right = smaller(left + wide, width), bottom = smaller(top + high, height);
    int first = count - 1;  // nobody sees what's behind this one
    while (first >= 0 && !covers(&apps[open[first]], left, top, right, bottom))
        first--;
    if (first < 0)
        add(&wallpaper, left, top, right, bottom);
    for (int i = first < 0 ? 0 : first; i < count; i++)
        add(&apps[open[i]], left, top, right, bottom);
    add(&taskbar, left, top, right, bottom);
    if (menu_open)
        add(&menu, left, top, right, bottom);
    for (uint32_t y = larger(top, carried.y); carries && y < smaller(bottom, carried.y + ICON_HIGH); y++)
        for (uint32_t x = larger(left, carried.x); x < smaller(right, carried.x + ICON); x++)
            if (carried.picture[(y - carried.y) * ICON + x - carried.x] != CLEAR)
                picture[y * width + x] = carried.picture[(y - carried.y) * ICON + x - carried.x];
    const int edges = sizing ? sizing : edges_under_pointer();
    if (edges) {
        const int is_corner = edges & (LEFT_EDGE | RIGHT_EDGE) && edges & (TOP_EDGE | BOTTOM_EDGE);
        const int is_turned = is_corner ? edges != (LEFT_EDGE | TOP_EDGE) && edges != (RIGHT_EDGE | BOTTOM_EDGE)
            : edges & (TOP_EDGE | BOTTOM_EDGE);
        for (int y = 0; y < 17; y++)
            for (int x = 0; x < 17; x++)
                put_dot((int)pointer_x + x - POINTER_MIDDLE, (int)pointer_y + y - POINTER_MIDDLE,
                        !is_turned ? arrows[is_corner][y][x] : is_corner ? arrows[1][y][16 - x] : arrows[0][x][y]);
        return;
    }
    for (int y = 0; y < POINTER_HEIGHT; y++)
        for (int x = 0; x < POINTER_WIDTH; x++)
            put_dot((int)pointer_x + x, (int)pointer_y + y, pointer[y][x]);
}

static void show_rows(struct window *window, uint32_t first, uint32_t rows) {
    paint(window->x, window->y + first, window->width, rows);
    to_screen( window->x, window->y + first, window->width, rows);
}

static void show(struct window *window) {
    show_rows(window, 0, window->height);
}

// Something went from one place to another. The new place comes first, so that it's never gone.
static void show_move(uint32_t old_x, uint32_t old_y, uint32_t x, uint32_t y, uint32_t wide, uint32_t high) {
    paint(old_x, old_y, wide, high);
    paint(x, y, wide, high);
    to_screen( x, y, wide, high);
    to_screen( old_x, old_y, wide, high);
}

static void fill(struct window *window, uint32_t left, uint32_t top, uint32_t wide, uint32_t high, uint32_t color) {
    for (uint32_t y = top; y < top + high; y++)
        for (uint32_t x = left; x < left + wide; x++)
            window->picture[y * window->width + x] = color;
}

// Writes in the middle of a bar that starts at this height. What doesn't fit gets left out.
static void write(struct window *window, uint32_t x, uint32_t top, const char *text, uint32_t ink, uint32_t paper) {
    for (char looks; *text && x + CHAR_W <= window->width; x += CHAR_W) {
        text += font_char(text, NAME_ROOM, &looks);
        draw_char(window->picture + (top + (BAR - CHAR_H) / 2) * window->width + x, window->width, 1, looks, ink, paper);
    }
}

// The window at the front has a brighter frame than the others.
static void draw_frame(struct window *window, int front) {
    uint32_t ink = front ? BLACK : GREY, paper = front ? front_color : DARK;
    fill(window, 0, 0, window->width, BAR, paper);
    if (window->margin) {
        fill(window, 0, BAR, 1, window->height - BAR, paper);
        fill(window, window->width - 1, BAR, 1, window->height - BAR, paper);
        fill(window, 0, window->height - 1, window->width, 1, paper);
    }
    write(window, MARGIN, 0, window == &apps[FILER] ? filer_title() : window->name, ink, paper);
    if (window == &apps[EDITOR])
        write(window, MARGIN + 7 * CHAR_W, 0, editor_name(), ink, paper);
    if (window->least)
        write(window, window->width - 2 * CLOSE, 0, window->place == WHOLE ? "[-]" : "[ ]", ink, paper);
    write(window, window->width - CLOSE, 0, "[X]", ink, paper);
}

// Finds the app with this place on the taskbar, where 0 is the menu's button and the open apps come after it.
static int app_at(uint32_t place) {
    for (int app = 0; app < WINDOWS; app++)
        for (int i = 0; i < count; i++)
            if (open[i] == app && !--place)
                return app;
    return -1;
}

// A button on the taskbar. Those of programs also show their number, for the keys.
static void draw_button(uint32_t place, const char *name, char number, int lit) {
    char start[TAB / CHAR_W - 1] = { number, ' ' };  // of the name, if all of it doesn't fit
    for (size_t i = number ? 2 : 0; *name && i < sizeof start - 1; i++)
        start[i] = *name++;
    if ((place + 1) * TAB > width)
        return;
    fill(&taskbar, place * TAB, 0, TAB, BAR, lit ? front_color : SHADE);
    write(&taskbar, place * TAB + MARGIN, 0, start, lit ? BLACK : GREY, lit ? front_color : SHADE);
}

static void draw_taskbar(void) {
    fill(&taskbar, 0, 0, width, BAR, SHADE);
    draw_button(0, "Apps", 0, menu_open);
    for (int place = 1, app; (app = app_at(place)) >= 0; place++)
        draw_button(place, apps[app].name, app < APPS ? 0 : FIRST_PROGRAM + app - APPS, app == open[count - 1]);
    char text[9];
    const char *time = clock_time(text);
    write(&taskbar, width - MARGIN - (text + 8 - time) * CHAR_W, 0, time, GREY, SHADE);
    const char *name = friends_news(), *what = " wrote to you";
    news_x = width - MARGIN - (sizeof text + 1 + strlen(name) + strlen(what)) * CHAR_W;
    if (*name) {
        write(&taskbar, news_x, 0, name, LIT, SHADE);
        write(&taskbar, news_x + strlen(name) * CHAR_W, 0, what, LIT, SHADE);
    } else {
        news_x = width;
    }
}

static void draw_menu(void) {
    fill(&menu, 0, 0, menu.width, menu.height, front_color);
    for (int line = 0; line < in_menu + APPS; line++) {
        const int app = line - in_menu;
        const uint32_t top = 1 + line * BAR, ink = line == chosen ? BLACK : GREY, paper = line == chosen ? front_color : BLACK;
        const char *name = app < 0 ? listed[line].name : apps[app].name;
        fill(&menu, 1, top, menu.width - 2, BAR, paper);
        write(&menu, MARGIN, top, name, ink, paper);
        if (*name >= 'a' && *name <= 'z')  // it looks better with a capital
            write(&menu, MARGIN, top, same(name, AI) ? "AI" : (const char[]){ *name + 'A' - 'a', 0 }, ink, paper);
        const char key[] = { 'A', 'l', 't', '+', app == CHOICES ? '0' : '1' + app, 0 };
        if (app >= 0 && app < LINUX_WINDOW)
            write(&menu, TAB, top, key, line == chosen ? DARK : DIM, paper);
    }
    if (in_menu)
        fill(&menu, 1, 1 + in_menu * BAR, menu.width - 2, 1, DARK);
    fill(&menu, menu.width - 1, 0, 1, menu.height, front_color);  // once more, because of long names
}

// A panel of dots, 64 of them next to each other. Those that make up the name are lit.
static uint32_t dot(uint32_t x, uint32_t y) {
    const uint32_t size = width / 64;
    if (x % size < 2 || y % size < 2)
        return BLACK;
    return intro_is_name(x / size, y / size, height / size) ? look.name : look.panel;
}

static uint32_t behind(uint32_t x, uint32_t y) {  // the icons
    return background ? background[y * width + x] : dot(x, y);
}

static int icon_rows(void) {
    return (taskbar.y - MARGIN) / ICON_HIGH;
}

static int spot_count(void) {
    return icon_rows() * (width / ICON);
}

// First come the apps, and then the programs.
// shortcut: only as many as fit on the screen, about 100. Give them pages once someone has more
static int icon_count(void) {
    return APPS + listed_count < spot_count() ? APPS + listed_count : spot_count();
}

static const char *icon_name(int number) {
    return number < APPS ? apps[number].name : listed[number - APPS].name;
}

static int icon_on(int spot) {
    int number = icon_count() - 1;
    while (number >= 0 && spots[number] != spot)
        number--;
    return number;
}

static int read_number(const char **at) {
    int number = 0;
    for (; **at >= '0' && **at <= '9'; (*at)++)
        number = smaller(number * 10 + **at - '0', 9999);
    *at += **at == ' ';
    return number;
}

// Gives each icon the place where someone has put it, and the others the first ones that are free.
static void arrange(void) {
    const int none = spot_count();
    for (int i = 0; i < icon_count(); i++)
        spots[i] = none;
    for (const char *at = kept; at && *at; at += *at == '\n') {
        const int column = read_number(&at), row = read_number(&at), spot = column * icon_rows() + row;
        size_t length = 0;
        while (at[length] && at[length] != '\n')
            length++;
        for (int i = 0; row < icon_rows() && spot < none && icon_on(spot) < 0 && i < icon_count(); i++)
            if (strlen(icon_name(i)) == length && !memcmp(icon_name(i), at, length))
                spots[i] = spot;
        at += length;
    }
    for (int i = 0, free = 0; i < icon_count(); i++) {
        while (spots[i] == none && icon_on(free) >= 0)
            free++;
        if (spots[i] == none)
            spots[i] = free;
    }
}

// Writes down where all the icons are now, so that they stay there.
static void keep_icons(void) {
    char *text = memory_take(icon_count() * (NAME_ROOM + 16) + SECTOR), *at = text;
    if (!text)
        return;
    for (int i = 0; i < icon_count(); i++) {
        char number[8] = "";
        for (int part = 0; part < 2; part++) {
            const char *start = digits(number + 7, part ? spots[i] % icon_rows() : spots[i] / icon_rows(), 10);
            memcpy(at, start, strlen(start));
            at += strlen(start);
            *at++ = ' ';
        }
        memcpy(at, icon_name(i), strlen(icon_name(i)));
        at += strlen(icon_name(i));
        *at++ = '\n';
    }
    *at = 0;
    if (kept)
        memory_give_back(kept);
    kept = text;
    keeps = 1;
}

static void load_icons(void) {
    size_t size;
    file_load(ICONS_FILE, NULL, 0, &size);
    const size_t room = (size + SECTOR) / SECTOR * SECTOR;  // with a 0 at the end
    if (!size || !(kept = memory_take(room)))
        return;
    if (file_load(ICONS_FILE, kept, room, &size))
        *kept = 0;
}

// Draws what's in this place on the wallpaper: an icon, or nothing.
static void draw_spot(int spot) {
    const int letters = ICON / CHAR_W, number = icon_on(spot);
    const uint32_t left = spot / icon_rows() * ICON, top = MARGIN + spot % icon_rows() * ICON_HIGH;
    for (uint32_t y = top; y < top + ICON_HIGH; y++)
        for (uint32_t x = left; x < left + ICON; x++)
            wallpaper.picture[y * width + x] = behind(x, y);
    if (number < 0 || (carries && number == held))
        return;

    char name[NAME_ROOM];  // as the font has it
    int length = 0;
    for (const char *at = icon_name(number); *at; length++)
        at += font_char(at, NAME_ROOM, &name[length]);
    if (*name >= 'a' && *name <= 'z')  // it looks better with a capital
        *name += 'A' - 'a';
    if (length == 2 && !memcmp(name, "Ai", 2))
        name[1] = 'I';

    uint32_t *at = wallpaper.picture + top * width + left;
    for (uint32_t y = 0; y <= 16 * DOT; y++)
        for (uint32_t x = 0; x <= 16 * DOT; x++) {
            const uint32_t row = y / DOT, column = x / DOT, color = number == marked ? DARK : look.panel;
            const int is_dot = x % DOT && y % DOT, is_lit = is_dot && (number < APPS ? icons[row][number * 17 + column] == 'X'
                : column - 4 < CHAR_W && font[(uint8_t)*name][row] & (0x80 >> (column - 4)));
            at[y * width + (ICON - 16 * DOT) / 2 + x] = is_lit ? look.lit : is_dot ? color : BLACK;
        }

    // A name that's too long for one line goes on in the second one, with its next word if there is a space.
    for (int line = 0, start = 0; line < 2 && start < length; line++) {
        int end = start + letters < length ? start + letters : length;
        while (end < length && end > start && name[end] != ' ')
            end--;
        if (end == start)
            end += letters;
        for (int i = start; i < end; i++)
            draw_char(at + (16 * DOT + 1 + line * CHAR_H) * width + (ICON - (end - start) * CHAR_W) / 2 + (i - start) * CHAR_W,
                      width, 1, name[i], number == marked ? BLACK : GREY, number == marked ? GREY : BLACK);
        start = end + (end < length && name[end] == ' ');
    }
}

static void draw_wallpaper(void) {
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++)
            wallpaper.picture[y * width + x] = behind(x, y);
    for (int i = 0; i < icon_count(); i++)
        draw_spot(spots[i]);
}

// Keeps the icons and the menu's list up to date with the programs on the disk. If someone else works with the files, that has
// to wait, because the pointer would stop until they're done.
static void find_programs(void) {
    static uint64_t seen = -1, sum;
    static int has_read;
    if (files_problem() || menu_open || held >= 0 || files_are_busy())
        return;
    if (!has_read)
        load_icons();
    has_read = 1;
    if (keeps)  // without a disk for it, they only stay there until RYGAN restarts
        file_save(ICONS_FILE, kept, strlen(kept));
    keeps = 0;
    if (seen == file_changes)
        return;
    seen = file_changes;
    const int count = folder_list("", listed);
    uint64_t new = 0;  // a number that's different for other names, because most changes aren't about programs
    listed_count = 0;
    for (int i = 0; i < count; i++) {
        struct item *program = &listed[listed_count];
        *program = listed[i];
        if (!ends_with(program->name, PROGRAM_ENDING))
            continue;
        program->name[strlen(program->name) - strlen(PROGRAM_ENDING)] = 0;
        for (size_t at = 0; at <= strlen(program->name); at++)
            new = (new ^ (uint8_t)program->name[at]) * 0x100000001b3 + 1;
        listed_count++;
    }
    if (new == sum)
        return;
    sum = new;
    marked = -1;
    arrange();
    draw_wallpaper();
    show(&wallpaper);  // it's as big as the screen, so this is everything
}

// shortcut: the menu only has as many programs as fit on the screen, give it a second column once someone has more
static void open_menu(void) {
    const int most = (taskbar.y - 2) / BAR - APPS;
    in_menu = listed_count < most ? listed_count : most;
    menu.height = (in_menu + APPS) * BAR + 2;
    menu.y = taskbar.y - menu.height;
    menu_open = 1;
}

static void show_all(void) {
    for (int i = 0; i < count; i++)
        draw_frame(&apps[open[i]], i == count - 1);
    draw_taskbar();
    draw_menu();
    show(&wallpaper);  // it's as big as the screen, so this is everything
}

// Another app may be at the front now.
static void show_front(void) {
    keyboard_for = count && open[count - 1] == TERMINAL ? FOR_TERMINAL : FOR_DESKTOP;
    show_all();
}

static void take_news(void) {
    if (!has_news)
        return;
    uint64_t flags = interrupts_off();
    uint32_t *old = has_news & 1 ? background : NULL;
    if (has_news & 1)
        background = next_background;
    if (has_news & 2) {
        look = next_look;
        front_color = next_front;
    }
    has_news = 0;
    interrupts_restore(flags);
    if (old)
        memory_give_back(old);
    draw_wallpaper();
    show_all();
}

static void move_pointer(uint32_t x, uint32_t y) {
    const uint32_t old_x = within((int)pointer_x - POINTER_MIDDLE, width), old_y = within((int)pointer_y - POINTER_MIDDLE, height);
    pointer_x = x;
    pointer_y = y;
    show_move(old_x, old_y, within((int)x - POINTER_MIDDLE, width), within((int)y - POINTER_MIDDLE, height),
              POINTER_MIDDLE + POINTER_WIDTH, POINTER_MIDDLE + POINTER_HEIGHT);

    int before = chosen;
    chosen = is_over(&menu) ? (int)within(y - menu.y - 1, menu.height - 3) / BAR : -1;
    if (menu_open && chosen != before) {
        draw_menu();
        show(&menu);
    }
}

// Works out how big a window is and where in its picture the text goes, from the size of the text and the space around it.
static void set_up(struct window *window) {
    struct text *text = &window->text;
    window->width = text->columns * CHAR_W + 2 * window->margin;
    window->height = BAR + text->rows * CHAR_H + 2 * window->margin;
    text->at = window->picture + (BAR + window->margin) * window->width + window->margin;
    text->width = window->width;
    text->ink = GREY;
    text->scale = 1;
}

// The terminal remembers older text, so it has a picture of its own for that. Returns 0 if there isn't enough memory.
static int remember_rows(struct text *text) {
    const size_t dots = ROWS * CHAR_H * text->columns * CHAR_W;
    volatile uint32_t *memory = memory_take(dots * sizeof *memory + ROWS);
    if (!memory)
        return 0;
    text->at = memory;
    text->width = text->columns * CHAR_W;
    text->goes_on = (char *)(memory + dots);
    text->above = 0;
    text->below = ROWS - text->rows;
    return 1;
}

static void forget_rows(const struct text *text) {
    memory_give_back((void *)(text->at - text->above * CHAR_H * text->width));
}

// Puts a window in this place on the screen and gives it this size in pixels. What's in it stays. If there isn't enough memory for
// another size, it keeps the one that it has.
static void resize(struct window *window, uint32_t x, uint32_t y, uint32_t wide, uint32_t high) {
    const int app = window - apps;
    wide = smaller(larger(wide, window->least * CHAR_W + 2 * MARGIN), width);
    high = smaller(larger(high, BAR + LEAST_ROWS * CHAR_H + 2 * MARGIN), taskbar.y);
    window->x = within(x, width - wide);
    window->y = within(y, taskbar.y - high);
    is_stale = 1;
    const uint32_t margin = window->is_page ? window->place != WHOLE : MARGIN;
    if (wide == window->width && high == window->height && margin == window->margin)
        return;
    HOLD(window->text.lock);
    struct window new = *window;
    new.picture = memory_take(wide * high * sizeof *new.picture);
    if (!new.picture)
        return;
    new.margin = margin;
    new.width = wide;
    new.height = high;
    new.text.columns = (wide - 2 * margin) / CHAR_W;
    new.text.rows = (high - BAR - 2 * margin) / CHAR_H;
    new.text.at = new.picture + (BAR + margin) * wide + margin;
    new.text.width = wide;
    if (app == TERMINAL && !remember_rows(&new.text)) {
        memory_give_back(new.picture);
        return;
    }
    if (window->is_page)  // it draws the page again soon, and until then, this is better than nothing
        for (uint32_t i = 0; i < smaller(new.text.rows, window->text.rows) * CHAR_H; i++)
            memcpy((void *)(new.text.at + i * wide), (const void *)(window->text.at + i * window->width),
                   smaller(new.text.columns, window->text.columns) * CHAR_W * sizeof *new.picture);
    else
        text_resize(&window->text, &new.text, app == TERMINAL ? ROWS : new.text.rows);
    new.text.changed = 1;
    const struct window old = *window;
    const uint64_t flags = interrupts_off();  // a key may scroll the terminal
    *window = new;
    interrupts_restore(flags);
    memory_give_back(old.picture);
    if (app == TERMINAL) {
        forget_rows(&old.text);
        has_selection = 0;
    }
}

// The apps of the desktop draw again what's in them after that.
static void draw_again(void) {
    editor_scroll(0);
    filer_scroll(0);
}

// Lets a window fill a half of the screen or all of it, or FREE puts it back to where it was before.
static void fill_place(struct window *window, int place) {
    if (!window->least || window->place == place)
        return;
    if (!window->place) {
        window->old_x = window->x;
        window->old_y = window->y;
        window->old_width = window->width;
        window->old_height = window->height;
    }
    window->place = place;
    if (place)
        resize(window, place == RIGHT ? width / 2 : 0, 0, place == WHOLE ? width : width / 2, taskbar.y);
    else
        resize(window, window->old_x, window->old_y, window->old_width, window->old_height);
    draw_again();
}

// The window at the front follows the pointer. Windows stay above the taskbar as a whole, so you can always get at their bar. At the
// edges of the screen, they fill a half of it, and at the top, all of it.
static void drag(void) {
    struct window *front = &apps[open[count - 1]];
    const uint32_t old_x = front->x, old_y = front->y;
    const int place = !is_far || !front->least ? front->place : pointer_y < 2 ? WHOLE
        : pointer_x < 2 ? LEFT : pointer_x > width - 3 ? RIGHT : FREE;
    if (place != front->place) {
        if (!place)
            grab_x = grab_x * front->old_width / front->width;  // so that the pointer stays on its bar
        fill_place(front, place);
    }
    if (place)
        return;
    front->x = within((int)(pointer_x - grab_x), width - front->width);
    front->y = within((int)(pointer_y - grab_y), taskbar.y - front->height);
    if (!is_stale)
        show_move(old_x, old_y, front->x, front->y, front->width, front->height);
}

// Some edges of the window at the front follow the pointer, and the others stay where they are. grab_x and grab_y tell how far
// inside of it the button went down.
static void drag_edges(void) {
    struct window *front = &apps[open[count - 1]];
    const int right = front->x + front->width, bottom = front->y + front->height;
    const int least_wide = front->least * CHAR_W + 2 * MARGIN, least_high = BAR + LEAST_ROWS * CHAR_H + 2 * MARGIN;
    uint32_t x = front->x, y = front->y, wide = front->width, high = front->height;
    if (sizing & LEFT_EDGE) {
        x = within((int)pointer_x - (int)grab_x, right - least_wide);
        wide = right - x;
    }
    if (sizing & RIGHT_EDGE)
        wide = smaller(larger(pointer_x + grab_x - x, least_wide), width - x);
    if (sizing & TOP_EDGE) {
        y = within((int)pointer_y - (int)grab_y, bottom - least_high);
        high = bottom - y;
    }
    if (sizing & BOTTOM_EDGE)
        high = smaller(larger(pointer_y + grab_y - y, least_high), taskbar.y - y);
    if (wide == front->width && high == front->height)
        return;
    front->place = FREE;
    resize(front, x, y, wide, high);
    draw_again();
}

static void close(int app) {
    int left = 0;
    for (int i = 0; i < count; i++)
        if (open[i] != app)
            open[left++] = open[i];
    count = left;
}

// Whether this character in the terminal is selected.
static int is_selected(size_t place) {
    return has_selection && place >= (select_from < select_to ? select_from : select_to)
        && place <= (select_from < select_to ? select_to : select_from);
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

    const size_t first = (above - back) * text->columns;
    for (size_t place = 0; has_selection && place < text->rows * text->columns; place++)
        for (uint32_t dot = 0; is_selected(first + place) && dot < CHAR_W * CHAR_H; dot++)
            window->picture[(BAR + MARGIN + place / text->columns * CHAR_H + dot / CHAR_W) * window->width
                            + MARGIN + place % text->columns * CHAR_W + dot % CHAR_W] ^= WHITE;

    // While you look at older text, a bar at the right shows where in all of it you are.
    uint32_t high = window->height - BAR - 1, bar = larger(high * text->rows / (above + text->rows), BAR / 2);
    fill(window, window->width - MARGIN + 2, BAR, MARGIN - 4, high, BLACK);
    if (back)
        fill(window, window->width - MARGIN + 2, BAR + (high - bar) * (above - back) / above, MARGIN - 4, bar, GREY);
}

// The terminal only keeps the picture of its text, so this compares each character with the font.
static char read_char(size_t place) {
    const struct text *text = &apps[TERMINAL].text;
    const int row = (int)(place / text->columns) - (int)text->above;
    const volatile uint32_t *at = text->at + row * (int)(CHAR_H * text->width) + place % text->columns * CHAR_W;
    for (char c = ' '; c < 127; c++) {
        size_t y = 0, x = 0;
        while (y < CHAR_H && (at[y * text->width + x] == text->paper) == !(font[(uint8_t)c][y] & (0x80 >> x))) {
            y += x == CHAR_W - 1;
            x = (x + 1) % CHAR_W;
        }
        if (y == CHAR_H)
            return c;
    }
    return ' ';
}

size_t desktop_text(char *to, size_t rows) {
    struct text *text = &apps[TERMINAL].text;
    if (terminal != text)
        return 0;
    HOLD(text->lock);
    const size_t columns = text->columns, last = text->above + text->row, column = text->column;
    size_t size = 0;
    rows = DESKTOP_TEXT(rows) / (columns + 1);  // there's room for fewer of them if the window is wider than at the start
    for (size_t row = last < rows ? 0 : last - rows + 1; row <= last; row++) {
        const size_t end = row < last ? columns : column;  // after the cursor, there's only RYGAN's guess
        for (size_t i = 0; i < end; i++)
            to[size++] = read_char(row * columns + i);
        if (row < last && text->goes_on[(int)row - (int)text->above])
            continue;  // a line that was too long for one row goes on in the next one
        while (row < last && size && to[size - 1] == ' ')
            size--;
        if (row < last)
            to[size++] = '\n';
    }
    return size;
}

static void copy_selection(void) {
    char *copy = memory_take((apps[TERMINAL].text.columns + 1) * ROWS);
    if (!copy)
        return;
    const size_t columns = apps[TERMINAL].text.columns, last = select_from < select_to ? select_to : select_from;
    size_t length = 0, start = 0;
    for (size_t place = select_from < select_to ? select_from : select_to; place <= last; place++) {
        copy[length++] = read_char(place);
        if (place < last && (place % columns < columns - 1 || copy[length - 1] != ' '))
            continue;  // a line that was too long for one row goes on in the next one
        while (length > start && copy[length - 1] == ' ')
            length--;
        if (place < last)
            copy[length++] = '\n';
        start = length;
    }
    if (length)
        clipboard_set(copy, length);
    memory_give_back(copy);
}

// Where the terminal's next character goes, counted from the oldest one.
static size_t end_of_terminal(void) {
    const struct text *text = &apps[TERMINAL].text;
    uint64_t flags = interrupts_off();
    size_t place = (text->above + text->row) * text->columns + text->column;
    interrupts_restore(flags);
    return place;
}

static void select_all(void) {
    has_selection = 1;
    select_from = 0;
    select_to = end_of_terminal();
    show_terminal();
    show(&apps[TERMINAL]);
}

// Finds out which character the pointer is on, or closest to.
static void find_character(const struct window *window, size_t *column, size_t *row) {
    *column = within((int)(pointer_x - window->x - window->margin), window->text.columns * CHAR_W - 1) / CHAR_W;
    *row = within((int)(pointer_y - window->y - window->margin) - BAR, window->text.rows * CHAR_H - 1) / CHAR_H;
}

// The same for the terminal, but counted from the oldest character.
static size_t find_place(void) {
    const struct text *text = &apps[TERMINAL].text;
    size_t column, row;
    find_character(&apps[TERMINAL], &column, &row);
    uint64_t flags = interrupts_off();
    row += text->above - text->back;
    interrupts_restore(flags);
    return row * text->columns + column;
}

// Tells a program which of its dots the pointer is on. The key says what someone does there.
static void point(int app, int key) {
    const struct window *window = &apps[app];
    program_point(app - APPS, key, within((int)(pointer_x - window->x - window->margin), window->text.columns * CHAR_W - 1),
                  within((int)(pointer_y - window->y - window->margin) - BAR, window->text.rows * CHAR_H - 1));
}

// The pointer moved with the button down, after it was pressed on some text.
static void select(void) {
    size_t column, row;
    int app = open[count - 1];
    find_character(&apps[app], &column, &row);
    if (app == EDITOR)
        editor_click(column, row, 1);
    if (app >= APPS)
        point(app, KEY_DRAG);
    if (app == TERMINAL) {
        size_t place = find_place();
        has_selection |= place != select_from;
        select_to = place;
        show_terminal();
        show(&apps[app]);
    }
}

static int is_open(int app) {
    int place = 0;
    while (place < count && open[place] != app)
        place++;
    return place < count;
}

// Brings an app to the front, and opens it if it isn't open.
static void raise(int app) {
    close(app);
    open[count++] = app;
}

// The Files app may want another app to come to the front.
static void after_filer(int wants) {
    if (wants >= FILER_PROGRAM && filer_goes)
        close(FILER);
    if (wants != FILER_STAYS)
        raise(wants == FILER_PROGRAM + FOR_SETTINGS ? CHOICES : wants >= FILER_PROGRAM ? APPS + wants - FILER_PROGRAM : wants == FILER_EDITOR ? EDITOR : TERMINAL);
}

static void close_window(int app) {
    if (app == FILER)
        filer_key(KEY_ESCAPE);   // whatever it asks
    close(app);
    keyboard_escape |= app == TERMINAL;  // stops what's going on in there
    if (app >= APPS)
        program_close(app - APPS);
}

// The Settings app may want someone to choose a picture.
static void after_settings(int wants) {
    if (wants) {
        filer_goes = !is_open(FILER);
        raise(FILER);
    }
}

// Opens another window of the browser or of Linux. It comes on its own, and if not, the terminal says why. Returns which app
// should come to the front now, or -1.
static int open_window(int app) {
    const char *problem = app == LINUX_WINDOW ? program_linux() : program_browse("");
    if (!problem)
        return -1;
    print(problem);
    print("> ");
    return TERMINAL;
}

// The same for any app, or from APPS on, for a program from the disk.
static int open_app(int number) {
    if (number < APPS)
        return number == BROWSER || number == LINUX_WINDOW ? open_window(number) : number;
    if (program_run(listed[number - APPS].name, "") > 0)
        return -1;
    print("> ");
    return TERMINAL;
}

// Someone clicked on the news that another RYGAN has written. Returns the same as open_app().
static int open_chat(void) {
    const int worked = program_run("chat", "");
    if (worked > 0)
        return -1;
    print(worked ? "> " : "To read that, type: install chat\n> ");
    return TERMINAL;
}

// Alt and a number bring an app to the front, in the order of the menu, and after those the programs. Settings has the 0. Alt+X
// closes a window.
static void press_alt(char key) {
    dragging = sizing = selecting = 0;  // those are about the window that was at the front
    int app = key == '0' ? CHOICES : key < FIRST_PROGRAM ? key - '1' : key - FIRST_PROGRAM + APPS;
    if (key == 'x') {
        if (count)
            close_window(open[count - 1]);
        show_front();
        return;
    }
    for (int i = 0; i < count; i++)
        if (app == BROWSER && open[i] >= APPS && program_is_browser(open[i] - APPS))
            app = open[i];
    if (app == BROWSER)
        app = open_window(BROWSER);
    if (app >= 0 && (app < APPS || is_open(app)))
        raise(app);
    show_front();
}

static void press_key(char key) {
    const int app = count ? open[count - 1] : -1, kind = key & 0x7f;
    if (key & KEY_SHIFT && ((kind >= '0' && kind <= '9') || kind == 'x')) {
        press_alt((char)kind);
        return;
    }
    if (key & KEY_SHIFT && (kind == '<' || kind == '>' || kind == '^' || kind == '_')) {  // Alt and an arrow
        if (count && !dragging && !sizing)
            fill_place(&apps[app], kind == '<' ? LEFT : kind == '>' ? RIGHT : kind == '^' ? WHOLE : FREE);
        return;
    }
    if (app < APPS || !program_wants_all(app - APPS)) {  // nobody else has a use for other keys with Ctrl, with or without Shift
        if (key & KEY_SHIFT && kind > ' ')
            return;
        if (kind >= KEY_ALL && kind <= KEY_UNDO)
            key = (char)kind;
    }
    if (app >= APPS)
        program_key(app - APPS, key);
    if (app == EDITOR)
        editor_key(key);
    if (app == TERMINAL && key == KEY_ALL)
        select_all();
    if (app == TERMINAL && key == KEY_COPY && has_selection) {
        copy_selection();
        has_selection = 0;
        show_terminal();
        show(&apps[TERMINAL]);
    } else if (app == TERMINAL && key == KEY_COPY) {  // then it stops a command and empties the line, like on Linux
        keyboard_escape = 1;
        keyboard_type((char[]){ KEY_ESCAPE, 0 });
    }
    if (app == FILER)
        after_filer(filer_key(key));
    if (app == CHOICES)
        after_settings(settings_key(key));
    if (count && open[count - 1] != app)
        show_front();
}

// Finds the place for an icon that's under these pixels, or returns -1.
static int find_spot(uint32_t x, uint32_t y) {
    const int row = (int)(y - MARGIN) / ICON_HIGH, spot = (int)(x / ICON) * icon_rows() + row;
    return y >= MARGIN && row < icon_rows() && spot < spot_count() ? spot : -1;
}

// Someone pressed the button on the wallpaper. The first click on an icon marks it, and the second one opens it. But if the pointer
// moves before the button goes up, that drags the icon.
static void press_icon(void) {
    const int before = marked, spot = find_spot(pointer_x, pointer_y);
    held = marked = spot < 0 ? -1 : icon_on(spot);
    opens = held >= 0 && held == before;
    if (before >= 0)
        draw_spot(spots[before]);
    if (marked >= 0)
        draw_spot(spots[marked]);
}

static void drag_icon(void) {
    static uint32_t dots[ICON * ICON_HIGH];
    const uint32_t old_x = carried.x, old_y = carried.y;
    const uint32_t left = spots[held] / icon_rows() * ICON, top = MARGIN + spots[held] % icon_rows() * ICON_HIGH;
    if (!is_far)
        return;
    if (!carries) {
        carried = (struct window){ .width = ICON, .height = ICON_HIGH, .picture = dots };
        for (uint32_t y = 0; y < ICON_HIGH; y++)
            for (uint32_t x = 0; x < ICON; x++) {
                const uint32_t dot = wallpaper.picture[(top + y) * width + left + x];
                dots[y * ICON + x] = dot == behind(left + x, top + y) ? CLEAR : dot;
            }
        carries = 1;
        draw_spot(spots[held]);
        is_stale = 1;
    }
    carried.x = within((int)(pointer_x - press_x + left), width - ICON);
    carried.y = within((int)(pointer_y - press_y + top), taskbar.y - ICON_HIGH);
    if (!is_stale)
        show_move(old_x, old_y, carried.x, carried.y, ICON, ICON_HIGH);
}

// The button went up again. An icon that was dragged goes to the closest place, and if there's another one, they swap. Returns which
// app should come to the front now, or -1.
static int drop_icon(void) {
    const int icon = held, from = spots[icon], to = find_spot(carried.x + ICON / 2, carried.y + ICON_HIGH / 2);
    held = -1;
    if (!carries && !opens)
        return -1;
    marked = -1;
    if (carries && to >= 0 && to != from) {
        const int other = icon_on(to);
        spots[icon] = to;
        if (other >= 0)
            spots[other] = from;
        keep_icons();
        draw_spot(to);
    }
    const int app = carries ? -1 : open_app(icon);
    carries = 0;
    draw_spot(from);
    is_stale = 1;
    return app;
}

// The pointer moved without the button. The program whose window it's in gets to know that, and also when it leaves again.
static void hover(void) {
    static int before = -1;
    int i = menu_open || is_over(&taskbar) ? -1 : under_pointer(), app = i < 0 || open[i] < APPS ? -1 : open[i];
    if (app >= 0 && pointer_y - apps[app].y < BAR)
        app = -1;
    if (before >= 0 && before != app)
        program_point(before - APPS, KEY_MOVE, NOWHERE, NOWHERE);
    if (app >= 0)
        point(app, KEY_MOVE);
    before = app;
}

// Someone pressed the button. If that's about an app, its window comes to the front.
static void press(void) {
    int app = -1, wants = FILER_STAYS, asks = 0;
    press_x = pointer_x;
    press_y = pointer_y;
    is_far = 0;
    if (menu_open) {
        menu_open = 0;
        if (chosen >= 0)
            app = open_app(chosen < in_menu ? APPS + chosen : chosen - in_menu);
    } else if (is_over(&taskbar)) {
        if (pointer_x < TAB)
            open_menu();
        else if (pointer_x >= news_x)
            app = open_chat();
        else
            app = app_at(pointer_x / TAB);
    } else if (under_pointer() < 0) {
        press_icon();
    } else {
        app = open[under_pointer()];
        struct window *window = &apps[app];
        grab_x = pointer_x - window->x;
        grab_y = pointer_y - window->y;
        const int edges = edges_under_pointer();
        if (edges) {
            sizing = edges;
            if (edges & RIGHT_EDGE)
                grab_x = window->width - grab_x;
            if (edges & BOTTOM_EDGE)
                grab_y = window->height - grab_y;
        } else if (grab_y >= BAR) {
            size_t column, row;
            find_character(window, &column, &row);
            selecting = app != FILER && app != CHOICES;  // a click in there may bring another app to the front
            if (app == EDITOR)
                editor_click(column, row, 0);
            if (app == FILER)
                wants = filer_click(column, row);
            if (app == CHOICES)
                asks = settings_click(column, row);
            if (app >= APPS)
                point(app, KEY_CLICK);
            if (app == TERMINAL) {
                has_selection = 0;
                select_from = select_to = find_place();
                show_terminal();
            }
        } else if (grab_x >= window->width - CLOSE) {
            close_window(app);
            app = -1;
        } else if (window->least && grab_x >= window->width - 2 * CLOSE) {
            fill_place(window, window->place == WHOLE ? FREE : WHOLE);
        } else {
            dragging = 1;
        }
    }
    if (app >= 0)
        raise(app);
    after_filer(wants);
    after_settings(asks);
    show_front();
}

// Gives a program's window another size, and empties it.
static void change_size(struct window *window, size_t columns, size_t rows) {
    struct window new = *window;
    new.text.columns = columns;
    new.text.rows = rows;
    new.text.cursor = 0;
    new.least = new.place = 0;  // the program was made for this size
    set_up(&new);
    new.picture = memory_take(new.width * new.height * sizeof *new.picture);
    if (!new.picture)
        return;
    memory_give_back(window->picture);
    *window = new;
    set_up(window);
    window->x = within(window->x, width - window->width);
    window->y = within(window->y, taskbar.y - window->height);
    text_clear(&window->text);
}

// Opens the windows of programs that just started, gives them the size that they want, and takes away those of programs that
// are over. A new window waits for a moment, so that nobody sees it empty, or before it has the right size.
static void look_after_programs(void) {
    for (int i = 0; i < PROGRAMS; i++) {
        struct window *window = &apps[APPS + i];
        if (window->picture && wanted[i].rows) {
            change_size(window, wanted[i].columns, wanted[i].rows);
            wanted[i].rows = 0;
            show_front();
        }
        if (is_new[i] && (window->text.changed || ticks - is_new[i] > SOON)) {
            is_new[i] = dragging = sizing = selecting = 0;
            raise(APPS + i);
            show_front();
        } else if (window->picture && program_is_over(i)) {
            close(APPS + i);
            wanted[i].rows = is_new[i] = dragging = sizing = selecting = 0;
            memory_give_back(window->picture);
            window->picture = NULL;
            program_forget(i);
            show_front();
        }
    }
}

static void work(void) {
    int button = 0, wheel, i;
    uint64_t next_second = 0;
    size_t old_end = 0;
    for (;; job_sleep(1)) {
        for (char key; (key = keyboard_read(FOR_DESKTOP));)  // before the mouse can bring another window to the front
            press_key(key);
        uint32_t x, y;
        for (int before = button; mouse_read(&x, &y, &button, &wheel); before = button) {  // x and y go up to 65535
            move_pointer(x * width >> 16, y * height >> 16);
            is_far |= within((int)pointer_x - (int)press_x, width) > FAR || within((int)press_x - (int)pointer_x, width) > FAR
                || within((int)pointer_y - (int)press_y, height) > FAR || within((int)press_y - (int)pointer_y, height) > FAR;
            if (dragging)
                drag();
            if (sizing)
                drag_edges();
            if (held >= 0)
                drag_icon();
            if (held >= 0 && !button) {
                const int app = drop_icon();
                if (app >= 0)
                    raise(app);
                show_front();
            }
            if (selecting)
                select();
            if (selecting && !button && open[count - 1] >= APPS)
                point(open[count - 1], KEY_LET_GO);
            dragging &= button;
            sizing = button ? sizing : 0;
            selecting &= button;
            if (button && !before)
                press();
            int app = wheel && (i = under_pointer()) >= 0 ? open[i] : -1;
            if (app == TERMINAL)
                text_scroll(&apps[TERMINAL].text, -wheel * WHEEL);
            if (app == EDITOR)
                editor_scroll(wheel * WHEEL);
            if (app == FILER)
                filer_scroll(wheel * WHEEL);
            for (int step = 0; app >= APPS && step < (wheel < 0 ? -wheel : wheel); step++)
                point(app, wheel < 0 ? KEY_WHEEL_UP : KEY_WHEEL_DOWN);
            if (!button)
                hover();
        }
        if (wanted_app >= 0) {
            dragging = sizing = selecting = 0;
            filer_goes = wanted_app == FILER && !is_open(FILER);
            raise(wanted_app);
            wanted_app = -1;
            show_front();
        }
        editor_show();
        filer_show();
        settings_show();
        take_news();
        find_programs();
        look_after_programs();
        if (ticks >= next_second) {
            next_second = ticks - ticks % TICKS_PER_SECOND + TICKS_PER_SECOND;
            monitor_show(&apps[MONITOR].text);
            draw_taskbar();  // for the clock
            show(&taskbar);
        }
        for (int i = 0; i < count; i++)
            if (apps[open[i]].text.changed) {
                struct window *window = &apps[open[i]];
                const uint64_t flags = interrupts_off();
                const struct text now = window->text;
                window->text.changed = 0;
                interrupts_restore(flags);
                if (now.changed == 2) {
                    show_rows(window, BAR + window->margin + now.first, now.end - now.first);
                    continue;
                }
                if (open[i] == TERMINAL) {
                    size_t end = end_of_terminal();
                    has_selection &= end == old_end;  // new text may take the place of what's selected
                    old_end = end;
                    show_terminal();
                }
                if (open[i] == EDITOR || open[i] >= APPS)
                    draw_frame(&apps[open[i]], i == count - 1);  // its file or its page may have a new name
                show(&apps[open[i]]);
            }
        if (canvas && (button || keyboard_used || (ready_at && !intro_show(canvas, picture, &look, ticks - ready_at)))) {
            memory_give_back(canvas);
            canvas = NULL;
            is_stale = 1;
        }
        if (is_stale)
            show_all();
        is_stale = 0;
    }
}

struct text *desktop_open(int number, const char *name, size_t columns, size_t rows, int fills) {
    if (terminal != &apps[TERMINAL].text)
        return terminal;
    struct window *window = &apps[APPS + number];
    columns = smaller(columns, (width - 2 * MARGIN) / CHAR_W);
    rows = smaller(rows, (taskbar.y - BAR - 2 * MARGIN) / CHAR_H);
    struct window new = { .name = name, .margin = fills ? 1 : MARGIN, .least = 30, .is_page = fills,
                          .text = { .columns = columns, .rows = rows, .cursor = 1 } };
    set_up(&new);
    new.x = within(100 + number * 40, width - new.width);
    new.y = within(80 + number * 40, taskbar.y - new.height);
    new.picture = memory_take(new.width * new.height * sizeof *new.picture);
    if (!new.picture)
        return NULL;
    *window = new;
    set_up(window);
    text_clear(&window->text);
    if (fills)
        fill_place(window, WHOLE);
    window->text.changed = 0;
    is_new[number] = ticks;
    return &window->text;
}

void desktop_size(int number, size_t columns, size_t rows) {
    wanted[number].columns = larger(within(columns, (width - 2 * MARGIN) / CHAR_W), 10);  // so there is room for a name
    wanted[number].rows = larger(within(rows, (taskbar.y - BAR - 2 * MARGIN) / CHAR_H), 1);
    while (wanted[number].rows)  // also if it should stop, because until then, the memory of its window may move
        job_sleep(1);
}

int desktop_is_front(int number) {
    const int at = count - 1;  // the desktop may close a window at any time
    return at >= 0 && open[at] == APPS + number;
}

void desktop_ready(void) {
    ready_at = ticks;
}

void desktop_edit(void) {
    wanted_app = EDITOR;
}

void desktop_terminal(void) {
    wanted_app = TERMINAL;
}

void desktop_files(void) {
    wanted_app = FILER;
}

void desktop_colors(const struct look *new, uint32_t window) {
    uint64_t flags = interrupts_off();
    next_look = *new;
    next_front = window;
    has_news |= 2;
    interrupts_restore(flags);
}

void desktop_background(uint32_t *dots) {
    uint64_t flags = interrupts_off();
    uint32_t *old = has_news & 1 ? next_background : NULL;  // nobody has seen that one
    next_background = dots;
    has_news |= 1;
    interrupts_restore(flags);
    if (old)
        memory_give_back(old);
}

const char *desktop_start(void) {
    screen_size(&width, &height);
    wallpaper = (struct window){ .width = width, .height = height };
    taskbar = (struct window){ .y = height - BAR, .width = width, .height = BAR };
    menu = (struct window){ .width = TAB + KEYS, .height = taskbar.y };  // it can get this high
    struct window *windows[3 + APPS] = { &wallpaper, &taskbar, &menu };
    for (int app = 0; app < APPS; app++) {
        struct window *window = windows[3 + app] = &apps[app];
        window->margin = MARGIN;
        set_up(window);  // once more when there is memory for its picture
        if (window->width > width || window->height > taskbar.y)
            return "This screen is too small for the desktop.\n";
        window->x = within(app == TERMINAL ? ICON + MARGIN : app == FILER ? 120 : width - window->width - (app == EDITOR ? MARGIN : 40),
                           width - window->width);
        window->y = within(app == MONITOR || app == FILER ? taskbar.y - window->height - 40 : 40, taskbar.y - window->height);
    }

    picture = memory_take(width * height * sizeof *picture);
    int is_enough = picture && remember_rows(&apps[TERMINAL].text);
    for (int i = 0; i < 3 + APPS; i++) {
        windows[i]->picture = is_enough ? memory_take(windows[i]->width * windows[i]->height * sizeof *picture) : NULL;
        is_enough = is_enough && windows[i]->picture;
    }
    if (!is_enough || !mouse_start()) {
        for (int i = 0; i < 3 + APPS; i++)
            if (windows[i]->picture)
                memory_give_back(windows[i]->picture);
        if (apps[TERMINAL].text.goes_on)
            forget_rows(&apps[TERMINAL].text);
        if (picture)
            memory_give_back(picture);
        return is_enough ? "RYGAN can't find a mouse, so there is no desktop.\n" : "There isn't enough memory for the desktop.\n";
    }
    for (int app = 0; app < APPS; app++) {
        struct text *text = &apps[app].text;
        const struct text before = *text;
        set_up(&apps[app]);
        if (app == TERMINAL) {
            text->at = before.at;
            text->width = before.width;
        }
        text_clear(text);
    }
    arrange();
    draw_wallpaper();

    pointer_x = width / 2;
    pointer_y = height / 2;
    chosen = -1;
    terminal = &apps[TERMINAL].text;
    editor_page = &apps[EDITOR].text;
    filer_page = &apps[FILER].text;
    settings_page = &apps[CHOICES].text;
    keyboard_for = FOR_DESKTOP;
    canvas = memory_take(width * height * sizeof *canvas);
    show_all();
    job_start(work, NULL);
    return NULL;
}
