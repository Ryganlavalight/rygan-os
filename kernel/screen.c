// Text on the screen. Everything printed also goes to the serial port, as a log.
#include "font.h"
#include "kernel.h"
#include "limine.h"

#define COM1   0x3f8  // the first serial port
#define SCALE  2      // screen pixels per font dot: fits 80x25 characters on the VM's 1280x800 screen
#define CHAR_W (8 * SCALE)
#define CHAR_H (16 * SCALE)
#define BLACK  0x000000
#define GREY   0xaaaaaa
#define WHITE  0xffffff

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request screen_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
};

static struct limine_framebuffer *screen;
static size_t columns, rows;     // how many characters fit
static size_t column, row;       // where the next one goes
static uint32_t paper = BLACK;   // the colour behind the text
static int graphics;             // 1 while the desktop has the screen to itself

static volatile uint32_t *pixels_at(size_t x, size_t y) {
    return (uint32_t *)((uint8_t *)screen->address + y * screen->pitch) + x;
}

static void wipe(size_t from_y, size_t to_y) {
    for (size_t y = from_y; y < to_y; y++)
        for (size_t x = 0; x < screen->width; x++)
            pixels_at(0, y)[x] = paper;
}

static void draw(size_t at_column, size_t at_row, char c, uint32_t ink, uint32_t behind) {
    const uint8_t *glyph = font[(uint8_t)c];
    for (size_t y = 0; y < CHAR_H; y++) {
        volatile uint32_t *pixels = pixels_at(at_column * CHAR_W, at_row * CHAR_H + y);
        for (size_t x = 0; x < CHAR_W; x++)
            pixels[x] = glyph[y / SCALE] & (0x80 >> (x / SCALE)) ? ink : behind;
    }
}

// The cursor is a line under a character. Swapping the colours there shows it, and swapping them again takes it away.
static void flip_cursor(void) {
    for (size_t y = CHAR_H - 2 * SCALE; y < CHAR_H; y++)
        for (size_t x = 0; x < CHAR_W; x++)
            pixels_at(column * CHAR_W, row * CHAR_H + y)[x] ^= WHITE ^ paper;
}

// Moves the text up one row. The status bar in row 0 stays put.
static void scroll(void) {
    for (size_t y = CHAR_H; y < (rows - 1) * CHAR_H; y++)
        for (size_t x = 0; x < screen->width; x++)
            pixels_at(0, y)[x] = pixels_at(0, y + CHAR_H)[x];
    wipe((rows - 1) * CHAR_H, rows * CHAR_H);
}

// shortcut: no baud rate setup, add it if RYGAN ever talks to a serial port outside a VM
static void serial_char(char c) {
    while (!(inb(COM1 + 5) & 0x20))  // wait until the port can take another byte
        ;
    outb(COM1, c);
}

int screen_start(void) {
    struct limine_framebuffer_response *answer = screen_request.response;
    if (!answer || !answer->framebuffer_count || answer->framebuffers[0]->bpp != 32)
        return 0;
    screen = answer->framebuffers[0];
    columns = screen->width / CHAR_W;
    rows = screen->height / CHAR_H;
    screen_text();
    return 1;
}

void screen_text(void) {
    graphics = 0;
    screen_fill(BLACK);
    for (size_t i = 0; i < columns; i++)
        draw(i, 0, i < 9 ? "RYGAN 0.5"[i] : ' ', BLACK, GREY);
}

void screen_graphics(void) {
    graphics = 1;
}

void screen_size(uint32_t *width, uint32_t *height) {
    *width = screen->width;
    *height = screen->height;
}

void screen_show(const uint32_t *picture, size_t left, size_t top, size_t wide, size_t high) {
    if (wide > screen->width - left)
        wide = screen->width - left;
    for (size_t y = top; y < top + high && y < screen->height; y++)
        memcpy((void *)pixels_at(left, y), picture + y * screen->width + left, wide * sizeof *picture);
}

void screen_clear(void) {
    wipe(CHAR_H, screen->height);
    column = 0;
    row = 1;
    flip_cursor();
}

void screen_fill(uint32_t color) {
    paper = color;
    wipe(0, CHAR_H);
    screen_clear();
}

void screen_bar(const char *text, size_t from_right) {
    size_t length = 0;
    while (text[length])
        length++;
    uint64_t flags = interrupts_off();  // or the desktop could start halfway, and get the rest of the text on it
    for (size_t i = 0; i < length && !graphics; i++)
        draw(columns - from_right - length + i, 0, text[i], BLACK, GREY);
    interrupts_restore(flags);
}

void screen_move(int distance) {
    flip_cursor();
    size_t place = row * columns + column + distance;
    row = place / columns;
    column = place % columns;
    flip_cursor();
}

void screen_char(char c) {
    if (!screen)
        return;
    flip_cursor();
    if (c != '\n')
        draw(column++, row, c, WHITE, paper);
    if (c == '\n' || column == columns) {
        column = 0;
        row++;
    }
    if (row == rows) {
        scroll();
        row--;
    }
    flip_cursor();
}

void screen_put(size_t at_column, size_t at_row, char c, uint32_t color) {
    flip_cursor();
    if (at_column < columns && at_row < rows - 1)
        draw(at_column, at_row + 1, c, color, paper);
    flip_cursor();
}

size_t screen_columns(void) {
    return columns;
}

size_t screen_rows(void) {
    return rows - 1;
}

void print_char(char c) {
    serial_char(c);
    screen_char(c);
}

void print(const char *text) {
    while (*text)
        print_char(*text++);
}

char *digits(char *end, uint64_t number, int base) {
    do
        *--end = "0123456789abcdef"[number % base];
    while (number /= base);
    return end;
}

static void print_digits(uint64_t number, int base) {
    char text[21] = { 0 };
    print(digits(text + 20, number, base));
}

void print_number(uint64_t number) {
    print_digits(number, 10);
}

void print_hex(uint64_t number) {
    print("0x");
    print_digits(number, 16);
}
