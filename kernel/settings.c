// The Settings app: the background, the colors and the time zone. It works with the mouse, and with Tab, the arrow keys and Enter.
#include "kernel.h"

#define COLORS_FILE  SETTINGS "colors"      // two names: the color of the desktop, and the one of the windows
#define PICTURE_FILE SETTINGS "background"  // the dots as they are on the screen, and then how many there are in a row and in a column
#define MOST_WIDE    16384                  // or high. No screen is bigger

struct text *settings_page;

static const struct color {
    const char *name;
    struct look desktop;
    uint32_t window;
} colors[] = {  // the first one is what you get if you don't pick any
    { "Green", { 0x0b140b, GREEN, LIT }, 0x8fd08f }, { "Blue", { 0x0b1018, 0x2e5f9b, 0x5599ff }, 0x8ab4f0 },
    { "Purple", { 0x120b16, 0x7a3f9b, 0xbb77ee }, 0xc79ae8 }, { "Red", { 0x160b0b, 0x9b2e2e, RED }, 0xf09090 },
    { "Orange", { 0x16100b, 0xa5621c, 0xff9933 }, 0xf0b070 }, { "Grey", { 0x111111, DIM, 0xcccccc }, GREY },
};
#define COLORS 6

// Everything that you can click on has a number: first the two backgrounds, then the colors of the desktop, those of the windows,
// and the time zones.
enum { NAME, PICTURE, DESKTOP, WINDOW = DESKTOP + COLORS, ZONE = WINDOW + COLORS };
#define ZONE_ROWS 7
#define ZONE_WIDE 21

static int desktop, window = COLORS - 1;  // the colors now
static int has_picture;
static int painter = -1;             // the program that reads the picture, or -1
static int drops_it;                 // someone doesn't want that picture any more
static volatile int got_it;          // and here it is
static const char *volatile message = "";
static int marked = -1;              // what Enter would press, or -1 as long as someone only uses the mouse
static volatile int changed = 1;

static int count(void) {
    int zones = 0;
    while (clock_zone(zones))
        zones++;
    return ZONE + zones;
}

// Finds out where something to click on is, and what it's called. Returns how wide it is.
static size_t place(int number, size_t *column, size_t *row, const char **name) {
    if (number < DESKTOP) {
        *column = number == NAME ? 0 : 17;
        *row = 1;
        *name = number == NAME ? "RYGAN's name" : "Your own picture...";
        return strlen(*name) + 2;
    }
    if (number < ZONE) {
        *column = 0;
        for (int i = 0; i < (number - DESKTOP) % COLORS; i++)
            *column += strlen(colors[i].name) + 5;
        *row = number < WINDOW ? 5 : 8;
        *name = colors[(number - DESKTOP) % COLORS].name;
        return strlen(*name) + 4;
    }
    *column = (number - ZONE) / ZONE_ROWS * ZONE_WIDE;
    *row = 11 + (number - ZONE) % ZONE_ROWS;
    *name = clock_zone(number - ZONE);
    return ZONE_WIDE - 1;
}

static int is_picked(int number) {
    return number < DESKTOP ? has_picture == (number == PICTURE) : number < WINDOW ? number - DESKTOP == desktop
        : number < ZONE ? number - WINDOW == window : clock_is_zone(number - ZONE);
}

static void use_colors(void) {
    desktop_colors(&colors[desktop].desktop, colors[window].window);
}

static void drop_picture(void) {
    const char *problem = file_exists(PICTURE_FILE) ? file_delete(PICTURE_FILE, 0) : NULL;
    message = problem ? problem : "";
    has_picture = 0;
    desktop_background(NULL);
}

static void save_colors(void) {
    char text[32];
    size_t length = 0;
    for (int i = 0; i < 2; i++) {
        const char *name = colors[i ? window : desktop].name;
        memcpy(text + length, name, strlen(name));
        length += strlen(name);
        text[length++] = '\n';
    }
    const char *problem = file_save(COLORS_FILE, text, length);
    message = problem ? problem : "";
}

static int press(int number) {
    message = "";
    changed = 1;
    if (number == NAME && painter >= 0) {
        drops_it = 1;
        program_close(painter);
    } else if (number == NAME) {
        drop_picture();
    } else if (number == PICTURE) {
        if (painter < 0)
            filer_ask(FOR_SETTINGS);
        return painter < 0;
    } else if (number < ZONE) {
        *(number < WINDOW ? &desktop : &window) = (number - DESKTOP) % COLORS;
        use_colors();
        save_colors();
    } else {
        const char *problem = clock_use_zone(number - ZONE);
        message = problem ? problem : "";
    }
    return 0;
}

int settings_click(size_t column, size_t row) {
    marked = -1;
    changed = 1;
    for (int i = 0; i < count(); i++) {
        size_t left, top;
        const char *name;
        const size_t wide = place(i, &left, &top, &name);
        if (row == top && column - left < wide)
            return press(i);
    }
    return 0;
}

// Goes to the closest one in the next row, up or down.
static void go(int down) {
    size_t column, row, left, top;
    const char *name;
    int best = marked;
    size_t best_row = 0, best_way = 0;
    place(marked, &column, &row, &name);
    for (int i = 0; i < count(); i++) {
        place(i, &left, &top, &name);
        const size_t way = left > column ? left - column : column - left;
        if (down ? top <= row : top >= row)
            continue;
        if (best == marked || (down ? top < best_row : top > best_row) || (top == best_row && way < best_way)) {
            best = i;
            best_row = top;
            best_way = way;
        }
    }
    marked = best;
}

int settings_key(char key) {
    const int all = count();
    const int is_back = key == KEY_LEFT || key == (char)('\t' | KEY_SHIFT);
    changed = 1;
    if (key == '\n' && marked >= 0)
        return press(marked);
    if (marked < 0 && (key == '\t' || is_back || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN))
        marked = 0;
    else if (key == '\t' || key == KEY_RIGHT || is_back)
        marked = (marked + (is_back ? all - 1 : 1)) % all;
    else if (key == KEY_UP || key == KEY_DOWN)
        go(key == KEY_DOWN);
    return 0;
}

void settings_get_file(const char *name) {
    uint32_t width, height;
    changed = 1;
    if (!name)
        return;
    screen_size(&width, &height);
    got_it = drops_it = 0;
    const char *problem = program_picture(name, width, height, &painter);
    message = problem ? problem : "RYGAN gets your picture ready...";
}

// The program that reads the picture has it ready. This is still the job of that program.
void settings_get_picture(const uint32_t *dots, uint32_t wide, uint32_t high) {
    uint32_t width, height;
    screen_size(&width, &height);
    if (got_it || wide != width || high != height)
        return;
    const size_t size = (size_t)wide * high * sizeof *dots;
    uint32_t *copy = memory_take((size + 2 * sizeof *dots + SECTOR - 1) / SECTOR * SECTOR);
    if (!copy) {
        message = "There isn't enough memory for that picture.";
        return;
    }
    memcpy(copy, dots, size);
    copy[wide * high] = wide;
    copy[wide * high + 1] = high;
    const char *problem = file_save(PICTURE_FILE, (const char *)copy, size + 2 * sizeof *dots);
    message = problem ? problem : files_stay() ? "" : "It's there until RYGAN restarts, because there is no disk for it.";
    desktop_background(copy);
    got_it = 1;
}

static size_t put(size_t column, size_t row, const char *text, uint32_t ink, uint32_t paper) {
    text_write(settings_page, column, row, text, strlen(text), ink, paper);
    return column + strlen(text);
}

static void show_one(int number) {
    size_t column, row;
    const char *name;
    const size_t wide = place(number, &column, &row, &name), end = column + wide;
    const int picked = is_picked(number);
    const uint32_t ink = picked ? BLACK : WHITE, paper = picked ? WHITE : number < DESKTOP ? DARK : BLACK;
    text_wipe(settings_page, column, row, wide, 1, paper);
    if (number == marked)
        put(column, row, ">", ink, paper);
    column++;
    if (number >= DESKTOP && number < ZONE) {
        const struct color *c = &colors[(number - DESKTOP) % COLORS];
        column = put(column, row, "█ ", number < WINDOW ? c->desktop.lit : c->window, paper) - 2;  // that one has three bytes
    }
    put(column, row, name, ink, paper);
    if (number >= ZONE) {
        char text[9];
        const char *time = clock_zone_time(number - ZONE, text);
        put(column, row, same(name, "utc") ? "UTC" : (const char[]){ *name + 'A' - 'a', 0 }, ink, paper);  // it looks better that way
        put(end - 1 - (text + 8 - time), row, time, picked ? BLACK : GREY, paper);
    }
}

// Has to be called all the time, like the one of the Files app.
void settings_show(void) {
    static uint64_t minute = -1;
    if (painter >= 0 && program_is_over(painter)) {
        program_forget(painter);
        painter = -1;
        has_picture |= got_it;
        if (drops_it)
            drop_picture();
        else if (!got_it && *message == 'R')
            message = "RYGAN can't use that file. It needs a JPEG, PNG, GIF or WebP picture.";
        changed = 1;
    }
    if (!changed && minute == ticks / (10 * TICKS_PER_SECOND))  // for the clocks in the list
        return;
    changed = 0;
    minute = ticks / (10 * TICKS_PER_SECOND);
    text_clear(settings_page);
    put(0, 0, "Background", GREY, BLACK);
    put(0, 4, "Color of the desktop", GREY, BLACK);
    put(0, 7, "Color of the windows", GREY, BLACK);
    put(0, 10, "Time zone: click on the line with your time", GREY, BLACK);
    for (int i = 0; i < count(); i++)
        show_one(i);
    size_t length = 0;  // what went wrong ends with a line break
    while (message[length] && message[length] != '\n')
        length++;
    if (length)
        text_write(settings_page, 0, 2, message, length, WHITE, BLACK);
    else
        put(0, 2, "You choose it in the Files app. It fills the whole screen.", DIM, BLACK);
    put(0, 19, "Not in the list? Type in the terminal, like: timezone +5:45", DIM, BLACK);
}

// Finds the color with the name that starts here, and goes on after it.
static int read_color(const char **at, int usual) {
    for (int i = 0; i < COLORS; i++)
        if (begins(*at, colors[i].name)) {
            *at += strlen(colors[i].name);
            *at += **at == '\n';
            return i;
        }
    return usual;
}

// Gets the picture that was there the last time. If the screen has another size now, it's made to fit.
// shortcut: that only repeats or leaves out dots, so the picture looks a bit rough until someone chooses it again
static uint32_t *load_picture(void) {
    uint32_t width, height;
    size_t size;
    file_load(PICTURE_FILE, NULL, 0, &size);
    const size_t room = (size + SECTOR - 1) / SECTOR * SECTOR, numbers = size / sizeof(uint32_t);
    if (numbers < 3 || size % sizeof(uint32_t))
        return NULL;
    uint32_t *from = memory_take(room);
    if (!from)
        return NULL;
    screen_size(&width, &height);
    const char *problem = file_load(PICTURE_FILE, from, room, &size);
    const uint64_t wide = from[numbers - 2], high = from[numbers - 1];
    if (!problem && wide == width && high == height && numbers == wide * high + 2)
        return from;
    uint32_t *to = problem || !wide || !high || wide > MOST_WIDE || high > MOST_WIDE || numbers != wide * high + 2 ? NULL
        : memory_take((size_t)width * height * sizeof *to);
    const int is_wide = wide * height > high * width;
    const uint64_t part_w = is_wide ? high * width / height : wide, part_h = is_wide ? high : wide * height / width;
    for (uint64_t y = 0; to && y < height; y++)
        for (uint64_t x = 0; x < width; x++)
            to[y * width + x] = from[((high - part_h) / 2 + y * part_h / height) * wide + (wide - part_w) / 2 + x * part_w / width];
    memory_give_back(from);
    return to;
}

void settings_start(void) {
    char text[SECTOR + 1] = "";
    size_t size;
    if (!settings_page)
        return;
    if (!file_load(COLORS_FILE, text, SECTOR, &size)) {
        const char *at = text;
        desktop = read_color(&at, desktop);
        window = read_color(&at, window);
        use_colors();
    }
    uint32_t *dots = load_picture();
    if (dots) {
        has_picture = 1;
        desktop_background(dots);
    }
    changed = 1;
}
