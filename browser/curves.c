// Outlines in fonts that came from the world of printers: OpenType files with a table called CFF. Each glyph in there is a small
// program in a language like PostScript, which draws it. Icons often come like that.
#include "font.h"

struct list { uint32_t count, size, places, data; };  // of texts with different lengths

static uint32_t number_of(const struct font *f, uint32_t at, uint32_t bytes) {
    uint32_t number = 0;
    while (bytes--)
        number = number << 8 | u8(f, at++);
    return number;
}

static struct list list_at(const struct font *f, uint32_t at, uint32_t *end) {
    struct list l = { .count = u16(f, at), .size = u8(f, at + 2) & 7, .places = at + 3 };
    l.data = l.places + (l.count + 1) * l.size - 1;
    *end = l.count ? l.data + number_of(f, l.places + l.count * l.size, l.size) : at + 2;
    return l;
}

static uint32_t item_of(const struct font *f, const struct list *l, uint32_t i, uint32_t *end) {
    if (i >= l->count)
        return *end = 0;
    *end = l->data + number_of(f, l->places + (i + 1) * l->size, l->size);
    return l->data + number_of(f, l->places + i * l->size, l->size);
}

static float take_real(const struct font *f, uint32_t *at) {  // like "0.001", with two signs in each byte
    static const char *const signs[] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "e", "e-", "", "-" };
    char text[64] = "";
    size_t length = 0;
    for (int i = 0; i < 60; i++) {
        const uint32_t sign = u8(f, *at) >> (i & 1 ? 0 : 4) & 15;
        *at += i & 1;
        if (sign == 15) {
            *at += !(i & 1);
            break;
        }
        for (const char *s = signs[sign]; *s && length < sizeof text - 1; s++)
            text[length++] = *s;
    }
    return strtof(text, NULL);
}

static int take_number(const struct font *f, uint32_t *at, float *number) {  // 0 if that isn't one
    const int first = u8(f, *at), second = u8(f, *at + 1);
    if (first < 32 && first != 28)
        return 0;
    *number = first == 28 ? s16(f, *at + 1) : first < 247 ? first - 139 : first < 251 ? (first - 247) * 256 + second + 108 : -(first - 251) * 256 - second - 108;
    *at += first == 28 ? 3 : first < 247 ? 1 : 2;
    return 1;
}

// Properties are numbers with a word behind them. Returns how many there are before this word.
static int read_property(const struct font *f, uint32_t at, uint32_t end, int wanted, float numbers[6]) {
    int count = 0;
    while (at < end && at < f->size) {
        const int first = u8(f, at);
        float number = 0;
        if (first == 29) {
            number = (int32_t)u32(f, at + 1);
            at += 5;
        } else if (first == 30) {
            at++;
            number = take_real(f, &at);
        } else if (!take_number(f, &at, &number)) {
            const int name = first == 12 ? 1200 + (int)u8(f, at + 1) : first;
            if (name == wanted)
                return count;
            at += first == 12 ? 2 : 1;
            count = 0;
            continue;
        }
        if (count < 6)
            numbers[count++] = number;
    }
    return 0;
}

enum { PARTS = 17, OWN = 18, OWN_PARTS = 19, MATRIX = 1207, FAMILIES = 1236, FAMILY_OF = 1237 };

struct artist {
    const struct outline *o;
    float numbers[64], x, y, scale;
    int count, stems, is_started, is_done, depth;
    struct list parts, own_parts;  // that programs can use: those of all glyphs, and those of this kind
};

static void place(struct artist *a, float x, float y, struct point *to) {
    a->x += x, a->y += y;
    *to = outline_place(a->o, same_place, a->x * a->scale, a->y * a->scale);
}

static void close_part(struct artist *a) {
    if (a->is_started)
        a->o->shape->parts.items[a->o->shape->parts.count - 1].closed = 1;
}

static void move(struct artist *a, float x, float y) {
    struct point p;
    close_part(a);
    place(a, x, y, &p);
    shape_move(a->o->shape, p.x, p.y);
    a->is_started = 1;
}

static void line(struct artist *a, float x, float y) {
    struct point p;
    if (!a->is_started)
        move(a, 0, 0);
    place(a, x, y, &p);
    shape_line(a->o->shape, p.x, p.y);
}

static void curve(struct artist *a, float ax, float ay, float bx, float by, float x, float y) {
    struct point one, two, p;
    if (!a->is_started)
        move(a, 0, 0);
    place(a, ax, ay, &one);
    place(a, bx, by, &two);
    place(a, x, y, &p);
    shape_cubic(a->o->shape, one.x, one.y, two.x, two.y, p.x, p.y);
}

// Curves that start and end straight: across, then down, then across again, and so on. The last one can have one number more.
static void take_turns(struct artist *a, int is_across) {
    const float *n = a->numbers;
    for (int i = 0; i + 4 <= a->count; i += 4, is_across = !is_across) {
        const float last = a->count - i == 5 ? n[i + 4] : 0;
        if (is_across)
            curve(a, n[i], 0, n[i + 1], n[i + 2], last, n[i + 3]);
        else
            curve(a, 0, n[i], n[i + 1], n[i + 2], n[i + 3], last);
    }
}

static void bend(struct artist *a, int how) {  // two curves in one
    const float *n = a->numbers;
    const int least[] = { 7, 12, 9, 11 };
    if (how < 34 || how > 37 || a->count < least[how - 34])
        return;
    if (how == 34) {
        curve(a, n[0], 0, n[1], n[2], n[3], 0);
        curve(a, n[4], 0, n[5], -n[2], n[6], 0);
    } else if (how == 35) {
        curve(a, n[0], n[1], n[2], n[3], n[4], n[5]);
        curve(a, n[6], n[7], n[8], n[9], n[10], n[11]);
    } else if (how == 36) {
        curve(a, n[0], n[1], n[2], n[3], n[4], 0);
        curve(a, n[5], 0, n[6], n[7], n[8], -n[1] - n[3] - n[7]);
    } else {
        const float x = n[0] + n[2] + n[4] + n[6] + n[8], y = n[1] + n[3] + n[5] + n[7] + n[9];
        const int is_wide = fabsf(x) > fabsf(y);
        curve(a, n[0], n[1], n[2], n[3], n[4], n[5]);
        curve(a, n[6], n[7], n[8], n[9], is_wide ? n[10] : -x, is_wide ? -y : n[10]);
    }
}

static void draw(struct artist *a, uint32_t at, uint32_t end);

static void use_part(struct artist *a, const struct list *parts) {
    const int number = a->count ? (int)a->numbers[--a->count] + (parts->count < 1240 ? 107 : parts->count < 33900 ? 1131 : 32768) : -1;
    uint32_t end, at = number < 0 ? 0 : item_of(a->o->font, parts, number, &end);
    if (at && a->depth < 10) {
        a->depth++;
        draw(a, at, end);
        a->depth--;
    }
}

static void do_step(struct artist *a, int step, uint32_t *at) {
    const float *n = a->numbers;
    const int count = a->count;
    int i = 0;
    switch (step) {
    case 1: case 3: case 18: case 23:  // hints for old screens
        a->stems += count / 2;
        break;
    case 19: case 20:
        a->stems += count / 2;
        *at += (a->stems + 7) / 8;
        break;
    case 21:                     // the first move can have a number in front that's about how wide the glyph is
        if (count >= 2)
            move(a, n[count - 2], n[count - 1]);
        break;
    case 22: case 4:
        if (count)
            move(a, step == 22 ? n[count - 1] : 0, step == 22 ? 0 : n[count - 1]);
        break;
    case 5:
        for (; i + 2 <= count; i += 2)
            line(a, n[i], n[i + 1]);
        break;
    case 6: case 7:
        for (; i < count; i++)
            line(a, (step == 6) ^ (i & 1) ? n[i] : 0, (step == 6) ^ (i & 1) ? 0 : n[i]);
        break;
    case 8: case 24:
        for (; i + 6 <= count; i += 6)
            curve(a, n[i], n[i + 1], n[i + 2], n[i + 3], n[i + 4], n[i + 5]);
        if (step == 24 && i + 2 <= count)
            line(a, n[i], n[i + 1]);
        break;
    case 25:
        for (; i + 8 <= count; i += 2)
            line(a, n[i], n[i + 1]);
        if (i + 6 <= count)
            curve(a, n[i], n[i + 1], n[i + 2], n[i + 3], n[i + 4], n[i + 5]);
        break;
    case 26: case 27:
        for (i = count & 1; i + 4 <= count; i += 4) {
            const float side = i == 1 ? n[0] : 0;
            if (step == 26)
                curve(a, side, n[i], n[i + 1], n[i + 2], 0, n[i + 3]);
            else
                curve(a, n[i], side, n[i + 1], n[i + 2], n[i + 3], 0);
        }
        break;
    case 30: case 31:
        take_turns(a, step == 31);
        break;
    case 14:
        a->is_done = 1;
        break;
    }
    a->count = 0;
}

static void draw(struct artist *a, uint32_t at, uint32_t end) {
    const struct font *f = a->o->font;
    while (at < end && at < f->size && !a->is_done) {
        const int step = u8(f, at);
        float number;
        page_steps(1);
        if (step == 255) {
            number = (int32_t)u32(f, at + 1) / 65536.0f;
            at += 5;
        } else if (!take_number(f, &at, &number)) {
            at++;
            if (step == 11)
                return;
            if (step == 10 || step == 29) {
                use_part(a, step == 10 ? &a->own_parts : &a->parts);
            } else if (step == 12) {
                bend(a, u8(f, at++));
                a->count = 0;
            } else {
                do_step(a, step, &at);
            }
            continue;
        }
        if (a->count < 64)
            a->numbers[a->count++] = number;
    }
}

static struct list parts_in(const struct font *f, uint32_t at, uint32_t end) {  // of the glyphs that have these properties
    float numbers[6];
    uint32_t after;
    if (read_property(f, at, end, OWN, numbers) < 2)
        return (struct list){ 0 };
    const uint32_t own = f->cff + (uint32_t)numbers[1], size = numbers[0];
    return read_property(f, own, own + size, OWN_PARTS, numbers) ? list_at(f, own + (uint32_t)numbers[0], &after) : (struct list){ 0 };
}

static int family_of(const struct font *f, uint32_t at, int glyph) {  // some fonts have several kinds of glyphs
    if (!u8(f, at))
        return u8(f, at + 1 + glyph);
    for (uint32_t i = 0; i < u16(f, at + 1); i++)
        if (glyph < (int)u16(f, at + 3 + 3 * i + 3))
            return u8(f, at + 3 + 3 * i + 2);
    return 0;
}

void curves_outline(const struct outline *o, int glyph) {
    const struct font *f = o->font;
    struct artist a = { .o = o, .scale = 1 };
    float numbers[6];
    uint32_t end, stop, after;
    list_at(f, f->cff + u8(f, f->cff + 2), &end);
    const struct list all = list_at(f, end, &after);
    const uint32_t top = item_of(f, &all, 0, &stop);
    list_at(f, after, &end);     // names
    a.parts = list_at(f, end, &after);
    if (read_property(f, top, stop, MATRIX, numbers) == 6 && numbers[0] > 0)
        a.scale = numbers[0] * f->units;
    if (read_property(f, top, stop, FAMILIES, numbers)) {
        const struct list families = list_at(f, f->cff + (uint32_t)numbers[0], &after);
        const int family = read_property(f, top, stop, FAMILY_OF, numbers) ? family_of(f, f->cff + (uint32_t)numbers[0], glyph) : 0;
        const uint32_t at = item_of(f, &families, family, &end);
        a.own_parts = parts_in(f, at, end);
    } else {
        a.own_parts = parts_in(f, top, stop);
    }
    if (!read_property(f, top, stop, PARTS, numbers))
        return;
    const struct list glyphs = list_at(f, f->cff + (uint32_t)numbers[0], &after);
    const uint32_t at = item_of(f, &glyphs, glyph, &end);
    draw(&a, at, end);
    close_part(&a);
}
