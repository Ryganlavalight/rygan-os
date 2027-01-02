// What a program can ask RYGAN for. It can't get at the screen, the keyboard or the disk itself. If you also use the C library,
// include this file last.
#pragma once
#include <stddef.h>
#include "ask.h"
#include "colors.h"

static inline size_t length_of(const char *text) {
    size_t length = 0;
    while (text[length])
        length++;
    return length;
}

static inline void print(const char *text) {
    ask(ASK_PRINT, (uint64_t)text, length_of(text), 0, 0);
}

static inline void print_number(uint64_t number) {
    char text[21], *start = text + 20;
    *start = 0;
    do
        *--start = '0' + number % 10;
    while (number /= 10);
    print(start);
}

// Draws one character anywhere in the window. The place at the top left is 0, 0.
static inline void put(int column, int row, char c, uint32_t color) {
    ask(ASK_PUT, column, row, c, color);
}

// Writes a text anywhere in the window, in one color on another.
static inline void put_text(int column, int row, const char *text, uint32_t color, uint32_t behind) {
    ask(ASK_WRITE, (uint64_t)text, length_of(text), (uint32_t)column | (uint64_t)row << 32, color | (uint64_t)behind << 32);
}

// Fills a part of the window with a color.
static inline void fill(int column, int row, int wide, int high, uint32_t color) {
    for (int y = row; y < row + high; y++)
        for (int x = column; x < column + wide; x++)
            put_text(x, y, " ", color, color);
}

// Draws a picture anywhere in the window, with its top left corner at x, y. All of these count in dots: a character is 8 of them
// wide and 16 high. The dots are colors like those in colors.h, row by row.
static inline void draw_dots(int x, int y, const uint32_t *dots, int wide, int high) {
    ask(ASK_DOTS, (uint64_t)dots, (uint32_t)wide | (uint64_t)high << 32, (uint32_t)x | (uint64_t)(uint32_t)y << 32, 0);
}

static inline int columns(void) {
    return ask(ASK_COLUMNS, 0, 0, 0, 0);
}

static inline int rows(void) {
    return ask(ASK_ROWS, 0, 0, 0, 0);
}

// Where the last click was, or the place that the mouse was dragged to. "weak" means that all files of a program share these.
__attribute__((weak)) int mouse_column, mouse_row;

__attribute__((weak)) struct { int column, row, wide, high; char key; } rygan_buttons[100];
__attribute__((weak)) int rygan_button_count, rygan_pressed;

// Gives the program a window with this name and this size. From now on, buttons and the mouse work, and the window closes when
// the program ends.
static inline void window(const char *name, int columns, int rows) {
    rygan_button_count = 0;
    ask(ASK_WINDOW, (uint64_t)name, length_of(name), columns, rows);
}

// Draws a button. A click on it is the same as pressing this key.
static inline void button(int column, int row, int wide, int high, const char *text, char key, uint32_t color) {
    int width = 0, i = 0;
    for (const char *c = text; *c; c++)
        width += (*c & 0xc0) != 0x80;  // the other bytes belong to a character like é
    fill(column, row, wide, high, color);
    put_text(column + (wide - width) / 2, row + (high - 1) / 2, text, WHITE, color);
    while (i < rygan_button_count && (rygan_buttons[i].column != column || rygan_buttons[i].row != row))
        i++;  // a new button at the same place replaces the old one
    if (i == sizeof rygan_buttons / sizeof *rygan_buttons)
        return;
    rygan_button_count += i == rygan_button_count;
    rygan_buttons[i].column = column;
    rygan_buttons[i].row = row;
    rygan_buttons[i].wide = wide;
    rygan_buttons[i].high = high;
    rygan_buttons[i].key = key;
}

// Takes everything out of the window, also the buttons.
static inline void clear(void) {
    rygan_button_count = 0;
    ask(ASK_CLEAR, 0, 0, 0, 0);
}

// The next key, or 0 if there is none. calls.h has names for those that aren't characters, and for what the mouse does.
static inline char key(void) {
    const uint64_t news = ask(ASK_KEY, 0, 0, 0, 0);
    const char what = news;
    if (what != KEY_CLICK && what != KEY_DRAG)
        return what;
    mouse_column = (news >> 8 & 0xfff) / 8;
    mouse_row = (news >> 20) / 16;
    if (what == KEY_DRAG)
        return rygan_pressed ? 0 : what;
    rygan_pressed = 0;
    for (int i = 0; i < rygan_button_count; i++)
        if (mouse_column >= rygan_buttons[i].column && mouse_column < rygan_buttons[i].column + rygan_buttons[i].wide
            && mouse_row >= rygan_buttons[i].row && mouse_row < rygan_buttons[i].row + rygan_buttons[i].high) {
            rygan_pressed = 1;
            return rygan_buttons[i].key;
        }
    return what;
}

// Waits for the next key or click.
static inline char wait_key(void) {
    char next;
    while (!(next = key()))
        ask(ASK_SLEEP, 1, 0, 0, 0);
    return next;
}

// Whether this key is down right now, for games. Besides characters and the names in calls.h, there are HELD_SHIFT, HELD_CONTROL and
// HELD_ALT. Esc doesn't end a program any more that uses this.
static inline int is_held(int key) {
    return ask(ASK_HELD, (uint8_t)key, 0, 0, 0);
}

// Plays sound after what's playing already. Each sample is two numbers, for the left and the right, and SOUND_RATE of them make a
// second. Returns how many of them there was room for, so that you can try again with the others, or -1 if there's no sound card.
static inline int play_sound(const int16_t *samples, int count) {
    return ask(ASK_SOUND, (uint64_t)samples, count, 0, 0);
}

static inline int sound_waiting(void) {  // how many samples haven't been played yet
    return ask(ASK_WAITING, 0, 0, 0, 0);
}

#ifndef _UNISTD_H  // the C library has its own sleep(), and that one counts in seconds
static inline void sleep(uint64_t count) {  // in ticks
    ask(ASK_SLEEP, count, 0, 0, 0);
}
#endif

static inline uint64_t ticks(void) {  // since RYGAN started
    return ask(ASK_TICKS, 0, 0, 0, 0);
}

#if !__STDC_HOSTED__
// Every program without the C library has this, and it's where RYGAN starts it.
void main(void);
__attribute__((section(".start"), used)) static void start(void) {
    main();
    ask(ASK_END, 0, 0, 0, 0);
}
#endif
