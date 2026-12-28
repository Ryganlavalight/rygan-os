// Reads fonts in the format TrueType. A font has a table for each question: which glyph belongs to a character, how wide it
// is, and what it looks like. Numbers in there are big endian.
#include "draw.h"

static struct font *fonts;
static const struct font *symbols;

static uint32_t u8(const struct font *f, uint32_t at) {
    return at < f->size ? f->data[at] : 0;
}

static uint32_t u16(const struct font *f, uint32_t at) {
    return at + 1 < f->size ? f->data[at] << 8 | f->data[at + 1] : 0;
}

static int s16(const struct font *f, uint32_t at) {
    return (int16_t)u16(f, at);
}

static uint32_t u32(const struct font *f, uint32_t at) {
    return u16(f, at) << 16 | u16(f, at + 2);
}

static uint32_t table(const struct font *f, const char name[4]) {
    for (uint32_t i = 0; i < u16(f, 4); i++) {
        const uint32_t at = 12 + 16 * i;
        if (at + 16 <= f->size && !memcmp(f->data + at, name, 4))
            return u32(f, at + 8) < f->size ? u32(f, at + 8) : 0;
    }
    return 0;
}

// Finds the table with the most characters that this code can read.
static void find_map(struct font *f) {
    const uint32_t start = table(f, "cmap");
    int best = 0;
    for (uint32_t i = 0; start && i < u16(f, start + 2); i++) {
        const uint32_t at = start + u32(f, start + 4 + 8 * i + 4), system = u16(f, start + 4 + 8 * i), kind = u16(f, at);
        const int symbol = system == 3 && !u16(f, start + 4 + 8 * i + 2);
        const int good = kind == 12 ? 3 : kind == 4 && !symbol ? 2 : kind == 4 || kind == 6 || kind == 0 ? 1 : 0;
        if (good > best) {
            best = good;
            f->map = at;
            f->map_kind = kind;
        }
    }
}

static int glyph_in_map(const struct font *f, uint32_t c) {
    const uint32_t m = f->map;
    if (!m)
        return 0;
    if (f->map_kind == 0)
        return c < 256 ? u8(f, m + 6 + c) : 0;
    if (f->map_kind == 6)
        return c >= u16(f, m + 6) && c < u16(f, m + 6) + u16(f, m + 8) ? u16(f, m + 10 + 2 * (c - u16(f, m + 6))) : 0;
    if (f->map_kind == 12) {
        uint32_t low = 0, high = u32(f, m + 12);
        while (low < high) {
            const uint32_t middle = low + (high - low) / 2, at = m + 16 + 12 * middle;
            if (c > u32(f, at + 4))
                low = middle + 1;
            else if (c < u32(f, at))
                high = middle;
            else
                return u32(f, at + 8) + c - u32(f, at);
        }
        return 0;
    }
    const uint32_t count = u16(f, m + 6) / 2, ends = m + 14, begins = ends + 2 * count + 2;
    uint32_t low = 0, high = count;
    if (c > 0xffff)
        return 0;
    while (low < high) {
        const uint32_t middle = (low + high) / 2;
        if (u16(f, ends + 2 * middle) < c)
            low = middle + 1;
        else
            high = middle;
    }
    const uint32_t first = u16(f, begins + 2 * low), more = u16(f, begins + 2 * (count + low));
    const uint32_t place = begins + 2 * (2 * count + low), jump = u16(f, place);
    if (low >= count || c < first)
        return 0;
    if (!jump)
        return (c + more) & 0xffff;
    const uint32_t glyph = u16(f, place + jump + 2 * (c - first));
    return glyph ? (glyph + more) & 0xffff : 0;
}

int font_glyph(const struct font *f, uint32_t character) {
    const int glyph = character < 256 ? f->quick[character] : glyph_in_map(f, character);
    return glyph < f->glyph_count ? glyph : 0;
}

float font_advance(const struct font *f, int glyph) {
    const int row = glyph < f->advance_count ? glyph : f->advance_count - 1;
    return (float)u16(f, f->hmtx + 4 * row) / f->units;
}

static int kern_in_table(const struct font *f, int left, int right) {
    const uint32_t wanted = (uint32_t)left << 16 | right;
    int low = 0, high = f->pair_count;
    while (low < high) {
        const int middle = (low + high) / 2;
        const uint32_t at = f->kern + 6 * middle, pair = u32(f, at);
        if (pair == wanted)
            return s16(f, at + 4);
        if (pair < wanted)
            low = middle + 1;
        else
            high = middle;
    }
    return 0;
}

// Some pairs of letters, like AV, look better when they're closer together.
float font_kern(const struct font *f, int left, int right) {
    return f->pair_count ? (float)kern_in_table(f, left, right) / f->units : 0;
}

struct font *font_add(const uint8_t *data, size_t size, word family, int weight, int italic) {
    struct font *f = calloc(1, sizeof *f);
    if (!f)
        page_failed("There isn't enough memory for that.");
    *f = (struct font){ .data = data, .size = size, .family = family, .weight = weight, .italic = italic };
    const uint32_t head = table(f, "head"), hhea = table(f, "hhea"), maxp = table(f, "maxp"), os2 = table(f, "OS/2");
    const uint32_t kern = table(f, "kern"), post = table(f, "post");
    f->glyf = table(f, "glyf");
    f->loca = table(f, "loca");
    f->hmtx = table(f, "hmtx");
    if (!head || !hhea || !maxp || !f->hmtx || !f->glyf || !f->loca || !u16(f, head + 18) || !u16(f, hhea + 34)) {
        free(f);
        return NULL;
    }
    f->units = u16(f, head + 18);
    f->long_places = u16(f, head + 50);
    f->glyph_count = u16(f, maxp + 4);
    f->advance_count = u16(f, hhea + 34);
    f->ascent = s16(f, hhea + 4);
    f->descent = -s16(f, hhea + 6);
    f->gap = s16(f, hhea + 8);
    if (os2 && u16(f, os2 + 62) & 128) {  // the font would rather have these numbers
        f->ascent = s16(f, os2 + 68);
        f->descent = -s16(f, os2 + 70);
        f->gap = s16(f, os2 + 72);
    }
    f->average = os2 ? s16(f, os2 + 2) : f->units / 2;
    f->widest = s16(f, head + 40) - s16(f, head + 36);
    f->underline = post ? -s16(f, post + 8) : f->units / 10;
    f->underline_size = post ? s16(f, post + 10) : f->units / 20;
    find_map(f);
    for (int c = 0; c < 256; c++)
        f->quick[c] = glyph_in_map(f, c);
    if (kern && u16(f, kern + 2) && u16(f, kern + 8) >> 8 == 0) {
        f->pair_count = u16(f, kern + 10);
        f->kern = kern + 18;
    }
    if (os2 && u16(f, os2) >= 2) {
        f->x_height = s16(f, os2 + 86);
        f->cap_height = s16(f, os2 + 88);
    }
    if (!f->x_height || !f->cap_height) {  // then it's as high as a flat letter
        const uint32_t x = f->glyf + (f->long_places ? u32(f, f->loca + 4 * f->quick['x']) : 2 * u16(f, f->loca + 2 * f->quick['x']));
        const uint32_t h = f->glyf + (f->long_places ? u32(f, f->loca + 4 * f->quick['H']) : 2 * u16(f, f->loca + 2 * f->quick['H']));
        f->x_height = f->quick['x'] ? s16(f, x + 8) : f->units / 2;
        f->cap_height = f->quick['H'] ? s16(f, h + 8) : f->units * 7 / 10;
    }
    f->next = fonts;
    fonts = f;
    return f;
}

const struct font *font_find(word family, int weight, int italic) {
    const struct font *best = NULL;
    int best_distance = 0;
    for (const struct font *f = fonts; f; f = f->next) {
        int distance = abs(f->weight - weight);
        if ((weight >= 600) != (f->weight >= 600))
            distance += 1000;
        distance += f->italic != italic ? 10000 : 0;
        if (f->family == family && (!best || distance < best_distance)) {
            best = f;
            best_distance = distance;
        }
    }
    return best;
}

const struct font *font_symbols(void) {
    return symbols;
}

// Letters look sharper when their lower edge, the top of the small ones and the top of the big ones are exactly between two
// rows of dots. So this stretches them a little. Round letters are a bit higher than flat ones, which only looks blurry.
struct zones { float scale, small, big; int crisp; };

static float place_y(const struct font *f, const struct zones *z, float y) {
    const float over = f->units * 0.018f, x = f->x_height, h = f->cap_height;
    if (!z->crisp)
        return y * z->scale;
    if (y < 0)
        return y > -over ? 0 : (y + over) * z->scale;
    if (y <= x)
        return y / x * z->small;
    if (y <= x + over)
        return z->small;
    if (y <= h)
        return z->small + (y - x - over) / (h - x - over) * (z->big - z->small);
    if (y <= h + over)
        return z->big;
    return z->big + (y - h - over) * z->scale;
}

struct outline {
    const struct font *font;
    struct shape *shape;
    struct zones zones;
    float x, y;
};

static void add_glyph(struct outline *o, int glyph, struct matrix m, int depth);

static struct point place(const struct outline *o, struct matrix m, float x, float y) {
    const float px = x * m.a + y * m.c + m.e, py = x * m.b + y * m.d + m.f;
    return (struct point){ o->x + px * o->zones.scale, o->y - place_y(o->font, &o->zones, py) };
}

static void add_parts(struct outline *o, uint32_t at, struct matrix m, int depth) {
    const struct font *f = o->font;
    enum { WORDS_ = 1, PLACES = 2, SCALE = 8, MORE = 32, TWO_SCALES = 64, FOUR = 128 };
    uint32_t flags;
    do {
        flags = u16(f, at);
        const int glyph = u16(f, at + 2);
        struct matrix part = { 1, 0, 0, 1, 0, 0 };
        at += 4;
        if (flags & PLACES) {
            part.e = flags & WORDS_ ? s16(f, at) : (int8_t)u8(f, at);
            part.f = flags & WORDS_ ? s16(f, at + 2) : (int8_t)u8(f, at + 1);
        }
        at += flags & WORDS_ ? 4 : 2;
        if (flags & SCALE) {
            part.a = part.d = s16(f, at) / 16384.0f;
            at += 2;
        } else if (flags & TWO_SCALES) {
            part.a = s16(f, at) / 16384.0f, part.d = s16(f, at + 2) / 16384.0f;
            at += 4;
        } else if (flags & FOUR) {
            part.a = s16(f, at) / 16384.0f, part.b = s16(f, at + 2) / 16384.0f;
            part.c = s16(f, at + 4) / 16384.0f, part.d = s16(f, at + 6) / 16384.0f;
            at += 8;
        }
        add_glyph(o, glyph, matrix_then(part, m), depth + 1);
    } while (flags & MORE && at < f->size);
}

// An outline has points on it, and others in between that pull the curve to them. If two of these follow each other, the
// point on the outline is in the middle between them.
static void add_contour(struct outline *o, struct matrix m, const struct point *points, const uint8_t *on, int count) {
    if (count < 2)
        return;
    int start = 0;
    while (start < count && !on[start])
        start++;
    const int all_off = start == count;
    struct point first = all_off ? (struct point){ (points[0].x + points[count - 1].x) / 2, (points[0].y + points[count - 1].y) / 2 }
                                 : points[start];
    struct point p = place(o, m, first.x, first.y), pull = { 0, 0 };
    int pulled = 0;
    start = all_off ? -1 : start;
    shape_move(o->shape, p.x, p.y);
    for (int i = 1; i <= count + all_off; i++) {
        const int at = (start + i) % count;
        const int last = i == count + all_off;
        const struct point q = last ? first : points[at];
        const int is_on = last || on[at];
        if (is_on) {
            p = place(o, m, q.x, q.y);
            if (pulled) {
                struct point c = place(o, m, pull.x, pull.y);
                shape_curve(o->shape, c.x, c.y, p.x, p.y);
            } else {
                shape_line(o->shape, p.x, p.y);
            }
            pulled = 0;
        } else {
            if (pulled) {
                struct point c = place(o, m, pull.x, pull.y);
                p = place(o, m, (pull.x + q.x) / 2, (pull.y + q.y) / 2);
                shape_curve(o->shape, c.x, c.y, p.x, p.y);
            }
            pull = q;
            pulled = 1;
        }
    }
    o->shape->parts.items[o->shape->parts.count - 1].closed = 1;
}

static void add_glyph(struct outline *o, int glyph, struct matrix m, int depth) {
    const struct font *f = o->font;
    if (glyph < 0 || glyph >= f->glyph_count || depth > 5)
        return;
    const uint32_t from = f->long_places ? u32(f, f->loca + 4 * glyph) : 2 * u16(f, f->loca + 2 * glyph);
    const uint32_t end = f->long_places ? u32(f, f->loca + 4 * glyph + 4) : 2 * u16(f, f->loca + 2 * glyph + 2);
    uint32_t at = f->glyf + from + 10;
    const int contours = s16(f, f->glyf + from);
    if (end <= from || f->glyf + end > f->size)
        return;
    if (contours < 0) {
        add_parts(o, at, m, depth);
        return;
    }
    const uint32_t ends = at;
    const int count = contours ? u16(f, ends + 2 * (contours - 1)) + 1 : 0;
    if (!count || (uint32_t)count > f->size)
        return;
    at += 2 * contours;
    at += 2 + u16(f, at);  // skips the instructions for old screens
    uint8_t *flags = malloc(count);
    struct point *points = malloc(count * sizeof *points);
    if (!flags || !points)
        page_failed("There isn't enough memory for that.");
    for (int i = 0; i < count;) {
        const int flag = u8(f, at++);
        int times = flag & 8 ? u8(f, at++) + 1 : 1;
        while (times-- && i < count)
            flags[i++] = flag;
    }
    for (int side = 0; side < 2; side++) {  // first all places from left to right, and then all from bottom to top
        const int is_short = side ? 4 : 2, same_or_plus = side ? 32 : 16;
        int place = 0;
        for (int i = 0; i < count; i++) {
            if (flags[i] & is_short) {
                place += flags[i] & same_or_plus ? (int)u8(f, at) : -(int)u8(f, at);
                at++;
            } else if (!(flags[i] & same_or_plus)) {
                place += s16(f, at);
                at += 2;
            }
            *(side ? &points[i].y : &points[i].x) = place;
        }
    }
    for (int i = 0; i < count; i++)
        flags[i] &= 1;
    for (int i = 0, start = 0; i < contours; i++) {
        const int last = u16(f, ends + 2 * i);
        if (last < start || last >= count)
            break;
        add_contour(o, m, points + start, flags + start, last - start + 1);
        start = last + 1;
    }
    free(flags);
    free(points);
}

void font_outline(const struct font *f, int glyph, float size, float x, float y, int crisp, struct shape *shape) {
    const float scale = size / f->units;
    struct outline o = { f, shape, { scale, f->x_height * scale, f->cap_height * scale, crisp }, x, y };
    o.zones.small = max2(1, floorf(o.zones.small + 0.4f));
    o.zones.big = max2(o.zones.small + 1, floorf(o.zones.big + 0.5f));
    add_glyph(&o, glyph, same_place, 0);
}

// Letters come up again and again, so what they cover is kept.
struct drawn {
    struct drawn *next;
    const struct font *font;
    float size;
    int glyph, part, slanted;
    struct mask mask;
};
#define PLACES 4096
static struct drawn *drawn[PLACES];
static size_t kept;

void glyphs_forget(void) {
    for (int i = 0; i < PLACES; i++)
        while (drawn[i]) {
            struct drawn *next = drawn[i]->next;
            free(drawn[i]->mask.cover);
            free(drawn[i]);
            drawn[i] = next;
        }
    kept = 0;
}

static const struct mask *glyph_mask(const struct font *f, int glyph, float size, int part, int slanted) {
    const uint32_t hash = (glyph * 31 + part) * 31 + (uint32_t)(size * 16) + (uint32_t)((uintptr_t)f >> 4) * 7 + slanted;
    struct drawn **place = &drawn[hash % PLACES], *d = *place;
    while (d && (d->font != f || d->glyph != glyph || d->size != size || d->part != part || d->slanted != slanted))
        d = d->next;
    if (d)
        return &d->mask;
    if (kept > (8 << 20)) {
        glyphs_forget();
        place = &drawn[hash % PLACES];
    }
    static struct shape shape;
    shape_clear(&shape);
    font_outline(f, glyph, size, part / 4.0f, 0, 1, &shape);
    d = calloc(1, sizeof *d);
    if (!d)
        page_failed("There isn't enough memory for that.");
    *d = (struct drawn){ .next = *place, .font = f, .size = size, .glyph = glyph, .part = part, .slanted = slanted };
    const struct matrix lean = { 1, 0, slanted ? -0.2f : 0, 1, 0, 0 };
    d->mask = mask_of(&shape, lean, SIMPLE, (struct dots){ -4096, -4096, 8192, 8192 });
    kept += sizeof *d + (size_t)d->mask.at.wide * d->mask.at.high;
    return &(*place = d)->mask;
}

// Letters can be between two dots, in steps of a quarter. Their lower edge is always between two rows.
void draw_glyph(const struct font *f, int glyph, float size, float x, float baseline, int slanted, uint32_t color) {
    const struct paint paint = plain(color);
    const int steps = floorf(x * 4 + 0.5f);
    const struct mask *kept_mask = glyph_mask(f, glyph, size, steps & 3, slanted);
    struct mask mask = *kept_mask;
    mask.at.x += steps >> 2;
    mask.at.y += (int)floorf(baseline + 0.5f);
    draw_area(mask.at, &mask, &paint);
}

// The fonts are files, which the Makefile puts into the program as they are.
#define FONTS(X) \
    X(sans, sans_serif, 400, 0) X(sans_bold, sans_serif, 700, 0) X(sans_italic, sans_serif, 400, 1) \
    X(sans_bold_italic, sans_serif, 700, 1) X(serif, serif, 400, 0) X(serif_bold, serif, 700, 0) \
    X(serif_italic, serif, 400, 1) X(serif_bold_italic, serif, 700, 1) X(mono, monospace, 400, 0) \
    X(mono_bold, monospace, 700, 0) X(mono_italic, monospace, 400, 1) X(mono_bold_italic, monospace, 700, 1)
#define X(name, family, weight, italic) extern const uint8_t font_##name[], font_##name##_end[];
FONTS(X)
#undef X
extern const uint8_t font_symbols_file[], font_symbols_file_end[];

void fonts_start(void) {
#define X(name, family, weight, italic) font_add(font_##name, font_##name##_end - font_##name, W_##family, weight, italic);
    FONTS(X)
#undef X
    symbols = font_add(font_symbols_file, font_symbols_file_end - font_symbols_file, W_symbol, 400, 0);
}
