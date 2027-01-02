// The viewer for pictures. RYGAN starts the browser with the name "picture" when someone opens one in the Files app, because the browser
// knows how to read them all. It's an ordinary program then, which can't use the internet.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../programs/rygan.h"

// From picture.h, which can't be here, because the browser and rygan.h both have a function with the name length_of().
uint32_t *picture_of_file(const uint8_t *data, size_t size, int *wide, int *high, int *real_w, int *real_h);

enum { WIDE = 110, HIGH = 43 };  // in characters. Below that is a row with the buttons
#define BEHIND 0x60              // the grey behind a picture that lets something through, because black and white can be seen on it

static uint8_t *read_all(const char *name, size_t *size) {
    FILE *file = fopen(name, "rb");
    if (!file)
        return NULL;
    fseek(file, 0, SEEK_END);
    *size = ftell(file);
    rewind(file);
    uint8_t *data = malloc(*size + 1);
    if (data && fread(data, 1, *size, file) != *size) {
        free(data);
        data = NULL;
    }
    fclose(file);
    return data;
}

static void show(const char *name) {
    const char *slash = strrchr(name, '/'), *title = slash ? slash + 1 : name;
    char text[WIDE - 20];
    size_t size;
    window(title, WIDE, HIGH + 1);
    const int room_wide = columns() * 8, last = rows() - 1, room_high = last * 16;  // on a small screen, the window is smaller, too
    clear();
    put_text(1, last, "Reading the picture...", GREY, BLACK);
    int wide = room_wide, high = room_high, real_wide, real_high;
    uint8_t *data = read_all(name, &size);
    uint32_t *dots = data ? picture_of_file(data, size, &wide, &high, &real_wide, &real_high) : NULL;
    free(data);
    clear();
    for (size_t i = 0; dots && i < (size_t)wide * high; i++)
        dots[i] += (255 - (dots[i] >> 24)) * BEHIND / 255 * 0x10101;
    if (dots)
        draw_dots((room_wide - wide) / 2, (room_high - high) / 2, dots, wide, high);
    else
        put_text(1, 1, "This picture is broken, or too big for RYGAN's memory.", WHITE, BLACK);
    free(dots);
    snprintf(text, sizeof text, "%.60s", title);
    if (dots)
        snprintf(text + strlen(text), sizeof text - strlen(text), ", %d x %d", real_wide, real_high);
    put_text(18, last, text, GREY, BLACK);
    button(0, last, 8, 1, "<", KEY_LEFT, DARK);
    button(9, last, 8, 1, ">", KEY_RIGHT, DARK);
}

_Noreturn void view_pictures(const char *first) {
    static char name[104];
    snprintf(name, sizeof name, "%s", first);
    for (;;) {
        show(name);
        char what;
        do
            what = wait_key();
        while ((what != KEY_LEFT && what != KEY_RIGHT && what != ' ') || !ask(ASK_NEXT, (uint64_t)name, what != KEY_LEFT, 0, 0));
    }
}
