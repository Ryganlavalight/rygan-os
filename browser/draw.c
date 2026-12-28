// Draws the window: letters, boxes and pictures.
#include "browser.h"
#include "font.h"

// Reading pictures is Sean Barrett's work. A strange picture could break it, but only this program would notice.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_GIF
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#include <stb_image.h>

#define MOST_DOTS (12 << 20)  // of a picture. More than that doesn't fit in the browser's memory

static uint32_t *window;
static int width, height, top;

void draw_start(int wide, int high) {
    width = wide;
    height = high;
    window = calloc((size_t)wide * high, sizeof *window);
    if (!window)
        exit(1);
}

void draw_from(int row) {
    top = row;
}

void draw_show(void) {
    ask(ASK_DRAW, (uint64_t)window, 0, 0, 0);
}

void draw_box(int x, int y, int wide, int high, uint32_t color) {
    for (int row = y < top ? top : y; row < y + high && row < height; row++)
        for (int column = x < 0 ? 0 : x; column < x + wide && column < width; column++)
            window[row * width + column] = color;
}

void draw_picture(int x, int y, int wide, int high, const struct picture *picture) {
    for (int row = y < top ? top : y; row < y + high && row < height; row++) {
        const uint32_t *dots = picture->dots + (int64_t)(row - y) * picture->high / high * picture->wide;
        for (int column = x < 0 ? 0 : x; column < x + wide && column < width; column++)
            window[row * width + column] = dots[(int64_t)(column - x) * picture->wide / wide];
    }
}

uint16_t letter_of(uint32_t character) {
    size_t low = 0, high = sizeof font / sizeof *font;
    while (high - low > 1) {
        size_t middle = (low + high) / 2;
        *(font[middle].character <= character ? &low : &high) = middle;
    }
    return font[low].character == character ? low : 0;
}

uint32_t character_of(uint16_t letter) {
    return font[letter].character;
}

void draw_letters(int x, int y, const uint16_t *letters, size_t count, int scale, int slanted, uint32_t ink) {
    if (y + LETTER_H * scale <= top || y >= height)
        return;
    for (; count--; letters++, x += LETTER_W * scale)
        for (int dot = 0; dot < LETTER_W * LETTER_H; dot++) {
            int row = dot / LETTER_W, lean = slanted ? (LETTER_H - 1 - row) / 4 - 1 : 0;
            if (font[*letters].rows[dot / 64] >> (63 - dot % 64) & 1)
                draw_box(x + (dot % LETTER_W + lean) * scale, y + row * scale, scale, scale, ink);
        }
}

// Each dot of the result is the average of those that it stands for. What you can see through turns white, like paper.
uint32_t *picture_read(const uint8_t *data, size_t size, int most, int *wide, int *high) {
    int w, h, unused;
    if (size > INT32_MAX || !stbi_info_from_memory(data, size, &w, &h, &unused))
        return NULL;
    if (w < 1 || h < 1 || (int64_t)w * h > MOST_DOTS)
        return NULL;
    if (!*wide && !*high)
        *wide = w < most ? w : most;
    if (!*wide)
        *wide = (int64_t)w * *high / h;
    if (!*high)
        *high = (int64_t)h * *wide / w;
    if (*wide > most) {
        *high = (int64_t)*high * most / *wide;
        *wide = most;
    }
    *wide += !*wide;
    *high += !*high;
    uint8_t *from = stbi_load_from_memory(data, size, &w, &h, &unused, 4);
    uint32_t *dots = from ? malloc((size_t)*wide * *high * sizeof *dots) : NULL;
    for (int row = 0; dots && row < *high; row++)
        for (int column = 0; column < *wide; column++) {
            int left = (int64_t)column * w / *wide, right = (int64_t)(column + 1) * w / *wide;
            int above = (int64_t)row * h / *high, below = (int64_t)(row + 1) * h / *high;
            uint64_t sum[3] = { 0 }, count = 0;
            for (int y = above; y < below || y == above; y++)
                for (int x = left; x < right || x == left; x++, count++) {
                    const uint8_t *dot = from + ((size_t)y * w + x) * 4;
                    for (int i = 0; i < 3; i++)
                        sum[i] += (dot[i] * dot[3] + 255 * (255 - dot[3])) / 255;
                }
            dots[(size_t)row * *wide + column] = sum[0] / count << 16 | sum[1] / count << 8 | sum[2] / count;
        }
    free(from);
    return dots;
}
