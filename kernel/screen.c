// Text, on the whole screen or in a window. What gets printed also goes to the serial port, as a log.
#include "font.h"
#include "kernel.h"
#include "limine.h"

#define COM1 0x3f8  // the first serial port

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request screen_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
};

static struct limine_framebuffer *screen;
static size_t sharp = 1;   // on a very sharp screen, each of our dots takes so many of its dots next to each other, and as many rows
static int is_swapped;     // some screens have red and blue the other way round
static struct text whole;  // everything on the screen, twice as big as in a window
struct text *terminal = &whole;

void draw_char(volatile uint32_t *at, size_t width, size_t scale, char c, uint32_t ink, uint32_t paper) {
    const uint8_t *glyph = font[(uint8_t)c];
    for (size_t y = 0; y < CHAR_H * scale; y++, at += width)
        for (size_t x = 0; x < CHAR_W * scale; x++)
            at[x] = glyph[y / scale] & (0x80 >> x / scale) ? ink : paper;
}

// Text is in UTF-8: everything that isn't on an American keyboard has 2 to 4 bytes. The first one says how many.
static size_t bytes_of(char first) {
    const uint8_t byte = first;
    return byte < 0xc0 ? 1 : byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4;
}

size_t font_char(const char *at, size_t left, char *looks) {
    static const char known[] =  // the font has these from 128 on, and characters that look like the ones in the last line
        "ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒáíóúñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐"
        "└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀αßΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■"
        "‘’“”–—…•→←↑↓", others[] = "''\"\"--.\x07\x1a\x1b\x18\x19";
    const size_t size = bytes_of(*at);
    *looks = *at & 0x80 ? '?' : *at;
    for (size_t i = 1; i < size; i++)
        if (i == left || (at[i] & 0xc0) != 0x80)
            return 1;  // a part of it is missing, or this isn't UTF-8
    for (size_t place = 0, number = 128; size > 1 && known[place]; place += bytes_of(known[place]), number++)
        if (!memcmp(known + place, at, size))
            *looks = number < 255 ? (char)number : others[number - 255];
    return size;
}

static volatile uint32_t *place(struct text *text, size_t column, size_t row) {
    return text->at + (row * CHAR_H * text->width + column * CHAR_W) * text->scale;
}

// The cursor is a line under a character. Turning the colours there into their opposites shows it, and once more takes it away.
static void flip_cursor(struct text *text) {
    volatile uint32_t *at = place(text, text->column, text->row) + (CHAR_H - 2) * text->scale * text->width;
    for (size_t y = 0; text->cursor && y < 2 * text->scale; y++, at += text->width)
        for (size_t x = 0; x < CHAR_W * text->scale; x++)
            at[x] ^= WHITE;
    text->changed = 1;
}

// How many of these columns or rows there really are from this place on. Whoever asks for more may not know yet that the window is
// smaller now.
static size_t cut(size_t count, size_t from, size_t all) {
    return from > all ? 0 : count > all - from ? all - from : count;
}

static void wipe(struct text *text, size_t column, size_t row, size_t columns, size_t rows, uint32_t color) {
    columns = cut(columns, column, text->columns);
    rows = cut(rows, row, text->rows);
    volatile uint32_t *at = place(text, column, row);
    for (size_t y = 0; y < rows * CHAR_H * text->scale; y++, at += text->width)
        for (size_t x = 0; x < columns * CHAR_W * text->scale; x++)
            at[x] = color;
}

void text_wipe(struct text *text, size_t column, size_t row, size_t columns, size_t rows, uint32_t color) {
    HOLD(text->lock);
    flip_cursor(text);
    wipe(text, column, row, columns, rows, color);
    flip_cursor(text);
}

static void copy(struct text *text, size_t from_column, size_t from_row, size_t column, size_t row, size_t columns, size_t rows) {
    columns = cut(cut(columns, column, text->columns), from_column, text->columns);
    rows = cut(cut(rows, row, text->rows), from_row, text->rows);
    const size_t high = rows * CHAR_H * text->scale;
    for (size_t i = 0; i < high; i++) {
        const size_t line = (row > from_row ? high - 1 - i : i) * text->width;  // the last one first if they move down
        memmove((void *)(place(text, column, row) + line), (const void *)(place(text, from_column, from_row) + line),
                columns * CHAR_W * text->scale * sizeof *text->at);
    }
}

void text_copy(struct text *text, size_t from_column, size_t from_row, size_t column, size_t row, size_t columns, size_t rows) {
    HOLD(text->lock);
    flip_cursor(text);
    copy(text, from_column, from_row, column, row, columns, rows);
    flip_cursor(text);
}

void text_cursor(struct text *text, int shows) {
    HOLD(text->lock);
    flip_cursor(text);
    text->cursor = shows;
    flip_cursor(text);
}

void text_scroll(struct text *text, int rows) {
    uint64_t flags = interrupts_off();
    int back = (int)text->back + rows;
    text->back = back < 0 ? 0 : (size_t)back > text->above ? text->above : (size_t)back;
    text->changed = 1;
    interrupts_restore(flags);
}

// Moves the text up one row. If there is memory for older text, that's done by going down one row in the memory. When that
// gets full, the older half makes room.
static void scroll(struct text *text) {
    size_t row = CHAR_H * text->scale * text->width;
    if (text->above + text->below) {
        if (!text->below) {
            size_t gone = text->above / 2;
            uint64_t flags = interrupts_off();
            text->at -= gone * row;
            if (text->goes_on)
                text->goes_on -= gone;
            text->above -= gone;
            text->below = gone;
            text->back = text->back > text->above ? text->above : text->back;
            interrupts_restore(flags);
            volatile uint32_t *start = text->at - text->above * row;
            memcpy((void *)start, (void *)(start + gone * row), (text->above + text->rows) * row * sizeof *start);
            if (text->goes_on)
                memmove(text->goes_on - text->above, text->goes_on - text->above + gone, text->above + text->rows);
        }
        uint64_t flags = interrupts_off();
        text->at += row;
        text->above++;
        text->below--;
        text->back += text->back && text->back < text->above;  // whoever reads older text keeps seeing the same rows
        interrupts_restore(flags);
        if (text->goes_on)
            (++text->goes_on)[text->rows - 1] = 0;
    } else {
        copy(text, 0, 1, 0, 0, text->columns, text->rows - 1);
    }
    wipe(text, 0, text->rows - 1, text->columns, 1, text->paper);
}

void text_clear(struct text *text) {
    HOLD(text->lock);
    wipe(text, 0, 0, text->columns, text->rows, text->paper);
    if (text->goes_on)
        memset(text->goes_on, 0, text->rows);
    text->column = text->row = 0;
    flip_cursor(text);
}

void text_char(struct text *text, char c) {
    if (!text->at)
        return;
    HOLD(text->lock);
    flip_cursor(text);
    if (c != '\n')
        draw_char(place(text, text->column++, text->row), text->width, text->scale, c, text->ink, text->paper);
    if (c == '\n' || text->column == text->columns) {
        if (text->goes_on)
            text->goes_on[text->row] = c != '\n';
        text->column = 0;
        text->row++;
    }
    if (text->row == text->rows) {
        scroll(text);
        text->row--;
    }
    flip_cursor(text);
}

void text_print(struct text *text, const char *string) {
    while (*string)
        text_char(text, *string++);
}

void text_put(struct text *text, size_t column, size_t row, char c, uint32_t ink) {
    HOLD(text->lock);
    flip_cursor(text);
    if (column < text->columns && row < text->rows)
        draw_char(place(text, column, row), text->width, text->scale, c, ink, text->paper);
    flip_cursor(text);
}

void text_write(struct text *text, size_t column, size_t row, const char *string, size_t length, uint32_t ink, uint32_t paper) {
    HOLD(text->lock);
    flip_cursor(text);
    for (char looks; length && column < text->columns && row < text->rows; column++) {
        const size_t size = font_char(string, length, &looks);
        draw_char(place(text, column, row), text->width, text->scale, looks, ink, paper);
        string += size;
        length -= size;
    }
    flip_cursor(text);
}

// The desktop shows these rows of dots the next time it looks. Interrupts must be off.
static void rows_changed(struct text *text, size_t first, size_t end) {
    text->first = text->changed && text->first < first ? text->first : first;
    text->end = text->changed && text->end > end ? text->end : end;
    text->changed |= 2;
}

void text_picture(struct text *text, const uint32_t *picture, size_t wide, size_t high, size_t first, size_t rows) {
    HOLD(text->lock);
    if (wide != text->columns * CHAR_W || high != text->rows * CHAR_H)
        return;  // its window has another size now
    for (size_t y = first; y < first + rows; y++)
        memcpy((void *)(text->at + y * text->width), picture + y * wide, wide * sizeof *picture);
    uint64_t flags = interrupts_off();
    rows_changed(text, first, first + rows);
    interrupts_restore(flags);
}

void text_dots(struct text *text, int64_t x, int64_t y, const uint32_t *dots, int64_t wide, int64_t high) {
    HOLD(text->lock);
    const int64_t width = text->columns * CHAR_W, height = text->rows * CHAR_H;
    const int64_t left = x < 0 ? 0 : x, top = y < 0 ? 0 : y;
    const int64_t right = x + wide < width ? x + wide : width, bottom = y + high < height ? y + high : height;
    if (left >= right || top >= bottom)
        return;
    for (int64_t row = top; row < bottom; row++)
        memcpy((void *)(text->at + row * text->width + left), dots + (row - y) * wide + left - x, (right - left) * sizeof *dots);
    uint64_t flags = interrupts_off();
    rows_changed(text, top, bottom);
    interrupts_restore(flags);
}

void text_move(struct text *text, int distance) {
    HOLD(text->lock);
    flip_cursor(text);
    const int place = (int)(text->row * text->columns + text->column) + distance, last = (int)(text->rows * text->columns) - 1;
    text->row = (place < 0 ? 0 : place > last ? last : place) / text->columns;
    text->column = (place < 0 ? 0 : place > last ? last : place) % text->columns;
    flip_cursor(text);
}

static volatile uint32_t *dots_of(const struct text *text, size_t column, int row) {  // also in older text, above row 0
    return text->at + row * (int)(CHAR_H * text->width) + column * CHAR_W;
}

// How many columns of this row have something in them.
static size_t length_of(const struct text *text, int row) {
    for (size_t column = text->columns; column; column--) {
        const volatile uint32_t *at = dots_of(text, column - 1, row);
        for (size_t dot = 0; dot < CHAR_W * CHAR_H; dot++)
            if (at[dot / CHAR_W * text->width + dot % CHAR_W] != text->paper)
                return column;
    }
    return 0;
}

// Only the picture of the text is there, so this moves each character's part of it. First it finds out where everything goes, and
// then it does that.
void text_resize(struct text *text, struct text *new, size_t most) {
    flip_cursor(text);
    const size_t before = text->columns, columns = new->columns, rows = new->rows;
    const int cursor_row = (int)text->row, oldest = -(int)text->above;
    int last = (int)text->rows - 1;
    while (last > cursor_row && !length_of(text, last))
        last--;
    size_t total = 0, top = 0, row = 0, column = 0, above = 0, first = 0;  // the first row that there's still memory for
    for (int draws = 0; draws < 2; draws++) {
        size_t to = 0;  // the next row
        for (int start = oldest, end; start <= last; start = end + 1) {
            // A line that was too long for a row goes on in the next one. Where nobody took notes, a full row says that.
            for (end = start; end < last && (text->goes_on ? text->goes_on[end] : length_of(text, end) == before);)
                end++;
            size_t length = (end - start) * before + length_of(text, end);
            if (start <= cursor_row && cursor_row <= end) {
                const size_t place = (cursor_row - start) * before + text->column;
                length = length > place ? length : place + 1;
                row = to + place / columns;
                column = place % columns;
            }
            if (start <= 0 && end >= 0)
                top = to + -start * before / columns;
            for (size_t i = 0; draws && i < length; i++) {
                const size_t at = to + i / columns;
                if (at < first || at >= above + rows)
                    continue;
                const volatile uint32_t *from = dots_of(text, i % before, start + (int)(i / before));
                volatile uint32_t *dots = dots_of(new, i % columns, (int)at - (int)above);
                for (size_t y = 0; y < CHAR_H; y++, from += text->width, dots += new->width)
                    memcpy((void *)dots, (const void *)from, CHAR_W * sizeof *dots);
                if (new->goes_on && i / columns < (length - 1) / columns)
                    new->goes_on[(int)at - (int)above] = 1;
            }
            to += length ? (length - 1) / columns + 1 : 1;
        }
        if (draws)
            break;
        // The end of the text stays visible. If there was room below it, no older text comes back.
        total = to;
        above = total > rows ? total - rows : 0;
        if (last < (int)text->rows - 1 && top > above)
            above = top;
        above = row < above ? row : above;
        first = above + rows > most ? above + rows - most : 0;
        new->at += (above - first) * CHAR_H * new->width;
        if (new->goes_on)
            new->goes_on += above - first;
    }
    new->above = above - first;
    new->below = most - rows - new->above;
    new->row = row - above;
    new->column = column;
    new->back = 0;
    flip_cursor(new);
}

int screen_start(void) {
    struct limine_framebuffer_response *answer = screen_request.response;
    if (!answer || !answer->framebuffer_count || answer->framebuffers[0]->bpp != 32)
        return 0;
    screen = answer->framebuffers[0];
    is_swapped = !screen->red_mask_shift;
    while (screen->width / sharp > 1920 || screen->height / sharp > 1280)
        sharp++;
    const size_t scale = 2 * sharp;
    whole = (struct text){ .at = screen->address, .width = screen->pitch / sizeof(uint32_t), .ink = WHITE, .scale = scale, .cursor = 1,
                           .columns = screen->width / (scale * CHAR_W), .rows = screen->height / (scale * CHAR_H) };
    screen_fill(BLACK);
    return 1;
}

static uint32_t on_screen(uint32_t color) {
    return is_swapped ? (color & 0xff00) | (color & 0xff) << 16 | (color >> 16 & 0xff) : color;
}

void screen_fill(uint32_t color) {
    color = on_screen(color);
    terminal = &whole;
    whole.paper = color;
    for (size_t y = 0; y < screen->height; y++)
        for (size_t x = 0; x < screen->width; x++)
            whole.at[y * whole.width + x] = color;
    text_clear(&whole);
}

void screen_size(uint32_t *width, uint32_t *height) {
    *width = screen->width / sharp;
    *height = screen->height / sharp;
}

void screen_show(const uint32_t *picture, size_t left, size_t top, size_t wide, size_t high) {
    const size_t width = screen->width / sharp, height = screen->height / sharp;
    if (wide > width - left)
        wide = width - left;
    for (size_t y = top; y < top + high && y < height; y++) {
        const uint32_t *from = picture + y * width + left;
        for (size_t row = y * sharp; row < (y + 1) * sharp; row++) {
            volatile uint32_t *to = whole.at + row * whole.width + left * sharp;
            if (sharp == 1 && !is_swapped) {
                memcpy((void *)to, from, wide * sizeof *from);
                continue;
            }
            for (size_t x = 0; x < wide; x++)
                for (size_t i = 0; i < sharp; i++)
                    *to++ = on_screen(from[x]);
        }
    }
}

// A VM's port can take the next byte right away. The one of a real PC is so slow that everything would have to wait for the log. So if
// it isn't ready at once, there is no log.
void log_char(char c) {
    static int is_slow;
    for (int tries = 0; !is_slow && !(inb(COM1 + 5) & 0x20); tries++)
        is_slow = tries > 20;
    if (!is_slow)
        outb(COM1, c);
}

int text_whole(struct text *text, char *c) {
    if (*c & 0x80) {
        text->part[text->parts++] = *c;
        if (text->parts < bytes_of(*text->part))
            return 0;
        font_char(text->part, text->parts, c);
        text->parts = 0;
    }
    return 1;
}

void print_to(struct text *text, char c) {
    if (c == '\r')  // files from Windows have one at the end of each line
        return;
    if (c == '\t') {
        do
            print_to(text, ' ');
        while (text->column % 8);
        return;
    }
    log_char(c);
    if (text->parts && (c & 0xc0) != 0x80) {  // the rest of the last one didn't come
        text->parts = 0;
        text_char(text, '?');
    }
    if (text_whole(text, &c))
        text_char(text, c);
}

void print_log(const char *line) {
    while (*line)
        log_char(*line++);
    log_char('\n');
}

void print_char(char c) {
    print_to(terminal, c);
}

void print(const char *string) {
    while (*string)
        print_char(*string++);
}

void print_in(uint32_t ink, const char *string) {
    const uint32_t before = terminal->ink;
    terminal->ink = ink;
    print(string);
    terminal->ink = before;
}

void print_wide(const char *string, size_t wide) {
    print(string);
    for (size_t i = strlen(string); i < wide; i++)
        print(" ");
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
