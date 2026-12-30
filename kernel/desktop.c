// The desktop: windows on a wallpaper, a taskbar below them and the mouse pointer on top. It's put together in memory, and
// only finished parts go to the screen, so nothing flickers.
#include "font.h"
#include "kernel.h"

#define PANEL  0x0b140b       // the wallpaper's dark dots
#define SHADE  0x222222       // the taskbar
#define BAR    24             // how high the taskbar, the windows' bars and the lines of the menu are, in pixels
#define MARGIN 8              // the space around the text in most windows
#define TAB    (16 * CHAR_W)  // how wide the buttons on the taskbar are
#define KEYS   (6 * CHAR_W)   // the menu is wider, because it also shows the keys for the apps
#define ROWS   500            // how many rows the terminal remembers, with those that you see
#define WHEEL  3              // how many rows a step of the mouse wheel is
#define SOON   20             // a new window opens after this many ticks, if nothing is in it until then
#define CLOSE  (4 * CHAR_W)   // this much of a window's bar, at its right end, closes it. As much before that changes its size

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
    uint32_t margin;               // the space around the text
    size_t columns, rows;          // how big its text is when it doesn't fill the screen, or 0 if it never does
    uint32_t *picture;             // what's in it, even where another window covers it
};

enum { TERMINAL, FILER, EDITOR, BROWSER, MONITOR, APPS, WINDOWS = APPS + PROGRAMS };  // programs come after the apps
static struct window apps[WINDOWS] = {
    { .name = "Terminal", .text = { .columns = 80, .rows = 25, .cursor = 1 } },
    { .name = "Files", .text = { .columns = 64, .rows = 20 } },
    { .name = "Editor", .text = { .columns = 70, .rows = 26, .cursor = 1 } },
    { .name = "Browser" },         // this only stands for it in the menu, because it's a program
    { .name = "System monitor", .text = { .columns = 39, .rows = 7 } },
};
static int open[WINDOWS], count;   // the apps that are open, from the back to the front
static volatile uint64_t is_new[PROGRAMS];  // since when a program has a window that isn't open yet, or 0
static volatile struct {
    size_t columns, rows;
} wanted[PROGRAMS];                // the size that a program wants for its window, or 0

static struct window wallpaper, taskbar, menu;
static int menu_open, chosen;      // chosen is the line in the menu that the pointer is on, or -1
static struct item listed[FILES];  // the programs in the menu. They come first, and the apps are below them, so that those
static int listed_count;           // always stay in the same places

static uint32_t *picture;          // what belongs on the screen
static uint32_t width, height;
static uint32_t pointer_x, pointer_y;
static int dragging;               // 1 while the window at the front follows the pointer,
static uint32_t grab_x, grab_y;    // which holds it at this place
static int selecting;              // 1 while the pointer selects text in the window at the front
static int has_selection;          // 1 if some of the terminal's text is selected, from one of these characters to the other
static size_t select_from, select_to;  // They're counted from the oldest one that it remembers
static volatile int wanted_app = -1;  // if something wants this app to come to the front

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

// Writes in the middle of a bar that starts at this height. What doesn't fit gets left out.
static void write(struct window *window, uint32_t x, uint32_t top, const char *text, uint32_t ink, uint32_t paper) {
    for (char looks; *text && x + CHAR_W <= window->width; x += CHAR_W) {
        text += font_char(text, NAME_ROOM, &looks);
        draw_char(window->picture + (top + (BAR - CHAR_H) / 2) * window->width + x, window->width, 1, looks, ink, paper);
    }
}

// The window at the front has a brighter frame than the others.
static void draw_frame(struct window *window, int front) {
    uint32_t ink = front ? BLACK : GREY, paper = front ? GREY : DARK;
    fill(window, 0, 0, window->width, BAR, paper);
    if (window->margin) {
        fill(window, 0, BAR, 1, window->height - BAR, paper);
        fill(window, window->width - 1, BAR, 1, window->height - BAR, paper);
        fill(window, 0, window->height - 1, window->width, 1, paper);
    }
    write(window, MARGIN, 0, window->name, ink, paper);
    if (window == &apps[EDITOR])
        write(window, MARGIN + 7 * CHAR_W, 0, editor_name(), ink, paper);
    if (window->columns)
        write(window, window->width - 2 * CLOSE, 0, window->margin ? "[ ]" : "[-]", ink, paper);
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
    fill(&taskbar, place * TAB, 0, TAB, BAR, lit ? GREY : SHADE);
    write(&taskbar, place * TAB + MARGIN, 0, start, lit ? BLACK : GREY, lit ? GREY : SHADE);
}

static void draw_taskbar(void) {
    fill(&taskbar, 0, 0, width, BAR, SHADE);
    draw_button(0, "Apps", 0, menu_open);
    for (int place = 1, app; (app = app_at(place)) >= 0; place++)
        draw_button(place, apps[app].name, app < APPS ? 0 : '1' + app, app == open[count - 1]);
    char text[9];
    const char *time = clock_time(text);
    write(&taskbar, width - MARGIN - (text + 8 - time) * CHAR_W, 0, time, GREY, SHADE);
}

static void draw_menu(void) {
    fill(&menu, 0, 0, menu.width, menu.height, GREY);
    for (int line = 0; line < listed_count + APPS; line++) {
        const int app = line - listed_count;
        const uint32_t top = 1 + line * BAR, ink = line == chosen ? BLACK : GREY, paper = line == chosen ? GREY : BLACK;
        const char *name = app < 0 ? listed[line].name : apps[app].name;
        fill(&menu, 1, top, menu.width - 2, BAR, paper);
        write(&menu, MARGIN, top, name, ink, paper);
        if (*name >= 'a' && *name <= 'z')  // it looks better with a capital
            write(&menu, MARGIN, top, (const char[]){ *name + 'A' - 'a', 0 }, ink, paper);
        const char key[] = { 'A', 'l', 't', '+', '1' + app, 0 };
        if (app >= 0)
            write(&menu, TAB, top, key, line == chosen ? DARK : DIM, paper);
    }
    if (listed_count)
        fill(&menu, 1, 1 + listed_count * BAR, menu.width - 2, 1, DARK);
    fill(&menu, menu.width - 1, 0, 1, menu.height, GREY);  // once more, because of long names
}

// Finds out which programs are on the disk.
// shortcut: the menu only has as many as fit on the screen, give it a second column once someone has more
static void open_menu(void) {
    const int count = folder_list("", listed), most = (taskbar.y - 2) / BAR - APPS;
    listed_count = 0;
    for (int i = 0; i < count && listed_count < most; i++) {
        struct item *program = &listed[listed_count];
        *program = listed[i];
        if (!ends_with(program->name, PROGRAM_ENDING))
            continue;
        program->name[strlen(program->name) - strlen(PROGRAM_ENDING)] = 0;
        listed_count++;
    }
    menu.height = (listed_count + APPS) * BAR + 2;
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

static int is_over(struct window *window) {
    return pointer_x - window->x < window->width && pointer_y - window->y < window->height;
}

static void move_pointer(uint32_t x, uint32_t y) {
    uint32_t old_x = pointer_x, old_y = pointer_y;
    pointer_x = x;
    pointer_y = y;
    show_move(old_x, old_y, x, y, POINTER_WIDTH, POINTER_HEIGHT);

    int before = chosen;
    chosen = is_over(&menu) ? (int)within(y - menu.y - 1, menu.height - 3) / BAR : -1;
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

static void copy_selection(void) {
    static char copy[(80 + 1) * ROWS];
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

// Brings an app to the front, and opens it if it isn't open.
static void raise(int app) {
    close(app);
    open[count++] = app;
}

// The Files app may want another app to come to the front.
static void after_filer(int wants) {
    if (wants != FILER_STAYS)
        raise(wants == FILER_EDITOR ? EDITOR : TERMINAL);
}

static void close_window(int app) {
    close(app);
    keyboard_escape |= app == TERMINAL;  // stops what's going on in there
    if (app >= APPS)
        program_close(app - APPS);
}

// Opens another browser. Its window comes on its own, and if not, the terminal says why. Returns which app should come to
// the front now, or -1.
static int open_browser(void) {
    if (program_browse(""))
        return -1;
    print("> ");
    return TERMINAL;
}

// The same for a program from the menu.
static int open_program(const char *name) {
    if (program_run(name, "") > 0)
        return -1;
    print("> ");
    return TERMINAL;
}

// Alt and a number bring an app to the front, in the order of the menu, and after those the programs. Alt+X closes a window.
static void press_alt(char key) {
    int app = key - '1', is_open = 0;
    if (key == 'x') {
        if (count)
            close_window(open[count - 1]);
        show_front();
        return;
    }
    for (int i = 0; i < count; i++) {
        if (app == BROWSER && open[i] >= APPS && program_is_browser(open[i] - APPS))
            app = open[i];
        is_open |= open[i] == app;
    }
    if (app == BROWSER)
        app = open_browser();
    if (app >= 0 && (app < APPS || is_open))
        raise(app);
    show_front();
}

static void press_key(char key) {
    int app = count ? open[count - 1] : -1;
    if (key & KEY_SHIFT && (key & 0x7f) > ' ') {
        press_alt(key & 0x7f);
        return;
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
    if (app == FILER) {
        after_filer(filer_key(key));
        if (open[count - 1] != FILER)
            show_front();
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

// Makes a program's window fill the screen, or small again if it does. There is enough memory for both.
static void resize(int number) {
    struct window *window = &apps[APPS + number];
    const int fills = window->margin;
    uint64_t flags = interrupts_off();  // the program could be about to draw something
    window->margin = !fills;            // a small one still has a frame around it
    window->text.columns = fills ? width / CHAR_W : window->columns;
    window->text.rows = fills ? (taskbar.y - BAR) / CHAR_H : window->rows;
    set_up(window);
    window->x = fills ? 0 : within(100 + number * 40, width - window->width);
    window->y = fills ? 0 : within(80 + number * 40, taskbar.y - window->height);
    memset(window->picture, 0, window->width * window->height * sizeof *window->picture);
    text_clear(&window->text);
    interrupts_restore(flags);
}

// Finds the place in the list of open apps of the one that the pointer is on, or returns -1.
static int under_pointer(void) {
    int i = count - 1;
    while (i >= 0 && !is_over(&apps[open[i]]))
        i--;
    return i;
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
    int app = -1, wants = FILER_STAYS;
    if (menu_open) {
        menu_open = 0;
        if (chosen >= 0)
            app = chosen < listed_count ? open_program(listed[chosen].name) : chosen - listed_count;
        if (app == BROWSER)
            app = open_browser();
    } else if (is_over(&taskbar)) {
        if (pointer_x < TAB)
            open_menu();
        else
            app = app_at(pointer_x / TAB);
    } else {
        int i = under_pointer();
        if (i < 0)
            return;
        app = open[i];
        struct window *window = &apps[app];
        grab_x = pointer_x - window->x;
        grab_y = pointer_y - window->y;
        if (grab_y >= BAR) {
            size_t column, row;
            find_character(window, &column, &row);
            selecting = app != FILER;  // a click in there may bring another app to the front
            if (app == EDITOR)
                editor_click(column, row, 0);
            if (app == FILER)
                wants = filer_click(column, row);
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
        } else if (window->columns && grab_x >= window->width - 2 * CLOSE && program_is_browser(app - APPS)) {
            resize(app - APPS);
        } else {
            dragging = 1;
        }
    }
    if (app >= 0)
        raise(app);
    after_filer(wants);
    show_front();
}

// Gives a program's window another size, and empties it.
static void change_size(struct window *window, size_t columns, size_t rows) {
    struct window new = *window;
    new.text.columns = columns;
    new.text.rows = rows;
    new.text.cursor = 0;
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
            is_new[i] = dragging = selecting = 0;  // those are about the window that was at the front
            raise(APPS + i);
            show_front();
        } else if (window->picture && program_is_over(i)) {
            close(APPS + i);
            wanted[i].rows = is_new[i] = dragging = selecting = 0;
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
            if (dragging)
                drag();
            if (selecting)
                select();
            if (selecting && !button && open[count - 1] >= APPS)
                point(open[count - 1], KEY_LET_GO);
            dragging &= button;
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
            raise(wanted_app);
            wanted_app = -1;
            show_front();
        }
        editor_show();
        filer_show();
        look_after_programs();
        if (ticks >= next_second) {
            next_second = ticks - ticks % TICKS_PER_SECOND + TICKS_PER_SECOND;
            monitor_show(&apps[MONITOR].text);
            draw_taskbar();  // for the clock
            show(&taskbar);
        }
        for (int i = 0; i < count; i++)
            if (apps[open[i]].text.changed) {
                apps[open[i]].text.changed = 0;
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

struct text *desktop_open(int number, const char *name, size_t columns, size_t rows, int fills) {
    if (terminal != &apps[TERMINAL].text)
        return terminal;
    struct window *window = &apps[APPS + number];
    columns = smaller(columns, (width - 2 * MARGIN) / CHAR_W);
    rows = smaller(rows, (taskbar.y - BAR - 2 * MARGIN) / CHAR_H);
    struct window new = { .name = name, .margin = MARGIN, .text = { .columns = columns, .rows = rows, .cursor = 1 } };
    set_up(&new);
    new.x = within(100 + number * 40, width - new.width);
    new.y = within(80 + number * 40, taskbar.y - new.height);
    new.picture = memory_take((fills ? width * taskbar.y : new.width * new.height) * sizeof *new.picture);
    if (!new.picture)
        return NULL;
    if (fills) {
        new.columns = columns;
        new.rows = rows;
    }
    *window = new;
    if (fills)
        resize(number);
    set_up(window);
    text_clear(&window->text);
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

void desktop_edit(void) {
    wanted_app = EDITOR;
}

void desktop_terminal(void) {
    wanted_app = TERMINAL;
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
        window->x = within(app == TERMINAL ? 40 : app == FILER ? 120 : width - window->width - (app == EDITOR ? MARGIN : 40),
                           width - window->width);
        window->y = within(app == MONITOR || app == FILER ? taskbar.y - window->height - 40 : 40, taskbar.y - window->height);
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
        set_up(&apps[app]);
        if (app == TERMINAL) {
            text->at = next;
            text->width = text->columns * CHAR_W;
            text->below = ROWS - text->rows;
        }
        text_clear(text);
    }
    for (uint32_t y = 0; y < height; y++)
        for (uint32_t x = 0; x < width; x++)
            wallpaper.picture[y * width + x] = dot(x, y);

    pointer_x = width / 2;
    pointer_y = height / 2;
    chosen = -1;
    terminal = &apps[TERMINAL].text;
    editor_page = &apps[EDITOR].text;
    filer_page = &apps[FILER].text;
    keyboard_for = FOR_DESKTOP;
    show_all();
    job_start(work, NULL);
    return NULL;
}
