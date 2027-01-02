// How RYGAN starts: dot by dot, its name lights up on a dark screen. Then a wave goes out from the middle and brings all the other
// dots, and the desktop appears. Meanwhile, RYGAN gets everything else ready, so nobody has to wait for this.
#include "font.h"
#include "kernel.h"

#define DOTS    64   // in a row, as on the wallpaper
#define LETTERS 9    // a letter is 8 dots wide, and every ninth column stays dark
#define WAVE    100  // the wave starts after so many ticks, when the last letter is on its way,
#define FADE    185  // the desktop begins to appear,
#define END     235  // and it's all there

int intro_is_name(uint32_t column, uint32_t row, uint32_t rows) {
    column -= (DOTS - 5 * LETTERS + 1) / 2;
    row -= (rows - 14) / 2;
    return column < 5 * LETTERS && row < CHAR_H && font[(uint8_t)"RYGAN"[column / LETTERS]][row] & (0x80 >> column % LETTERS);
}

static uint32_t root(uint32_t square) {
    uint32_t root = 0;
    while ((root + 1) * (root + 1) <= square)
        root++;
    return root;
}

// From one color to another. 0 is the first one, and 256 the second.
static uint32_t mix(uint32_t from, uint32_t to, int part) {
    part = part < 0 ? 0 : part > 256 ? 256 : part;
    const uint32_t red_blue = ((from & 0xff00ff) * (256 - part) + (to & 0xff00ff) * part) >> 8 & 0xff00ff;
    return red_blue | (((from & 0xff00) * (256 - part) + (to & 0xff00) * part) >> 8 & 0xff00);
}

// A dot that started so many ticks ago: it grows, and it's very bright at first.
static uint32_t grow(int age, int size, uint32_t flash, uint32_t color, int fades, int *wide) {
    const int left = age >= 14 ? 0 : 14 - age;  // it gets slower at the end
    *wide = age <= 0 ? 0 : size - size * left * left / (14 * 14);
    return mix(flash, color, age * 256 / fades);
}

int intro_show(uint32_t *canvas, const uint32_t *desktop, const struct look *look, int age) {
    static int before;
    uint32_t width, height;
    screen_size(&width, &height);
    const int size = width / DOTS, rows = (height + size - 1) / size, columns = (width + size - 1) / size, full = size - 2;
    if (!before)
        screen_show(canvas, 0, 0, width, height);  // the bootloader has left something there
    for (int row = 0; row < rows && before < FADE; row++)
        for (int column = 0; column < columns; column++) {
            const int is_name = intro_is_name(column, row, height / size);
            const int x = 2 * column - columns + 1, y = 2 * row - rows + 1, far = root(x * x + y * y);
            // Each dot has its own moment: the letters come from left to right, and a bit at random.
            const int random = (column * 7919 + row * 104729) % 23;
            const int start = is_name ? 8 + (column - 10) * 2 + random : WAVE + far * 7 / 8;
            int wide;
            const uint32_t color = is_name ? grow(age - start, full, WHITE, look->name, 45, &wide)
                : grow(age - start, full, mix(look->panel, look->lit, 150), look->panel, 30, &wide);
            const int left = column * size + 2 + (full - wide) / 2, top = row * size + 2 + (full - wide) / 2;
            if (age < start || before > start + 45)
                continue;
            for (int i = top; i < top + wide && i < (int)height; i++)
                for (int j = left; j < left + wide && j < (int)width; j++)
                    canvas[i * width + j] = color;
            screen_show(canvas, column * size, row * size, size, size);
        }
    if (age >= FADE && age < END) {
        const int from = before < FADE ? FADE : before, part = (age - from) * 256 / (END - from);
        for (uint32_t i = 0; i < width * height; i++)
            canvas[i] = mix(canvas[i], desktop[i], part);
        screen_show(canvas, 0, 0, width, height);
    }
    before = age;
    return age < END;
}
