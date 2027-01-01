// Reads fonts in the format TrueType. A font has a table for each question: which glyph belongs to a character, how wide it
// is, and what it looks like.
#include "style.h"
#include "font.h"

static struct font *fonts, *likes;
static const struct font *symbols;
static struct font *emojis;

uint32_t font_table(const struct font *f, const char name[4]) {
    for (uint32_t i = 0; i < u16(f, 4); i++) {
        const uint32_t at = 12 + 16 * i;
        if (at + 16 <= f->size && !memcmp(f->data + at, name, 4))
            return u32(f, at + 8) < f->size ? u32(f, at + 8) : 0;
    }
    return 0;
}

// Finds the table with the most characters that this code can read.
static void find_map(struct font *f) {
    const uint32_t start = font_table(f, "cmap");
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
    return (u16(f, f->hmtx + 4 * row) + (f->axis_count ? roundf(vary_advance(f, glyph)) : 0)) / f->units;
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
    return pairs_know(f) ? pairs_kern(f, left, right) / f->units : f->pair_count ? kern_in_table(f, left, right) / f->units : 0;
}

static uint32_t outline_of(const struct font *f, int glyph) {  // where it is, or 0 if there's nothing to see
    const uint32_t from = f->long_places ? u32(f, f->loca + 4 * glyph) : 2 * u16(f, f->loca + 2 * glyph);
    const uint32_t end = f->long_places ? u32(f, f->loca + 4 * glyph + 4) : 2 * u16(f, f->loca + 2 * glyph + 2);
    return end <= from || (uint64_t)f->glyf + end > f->size ? 0 : f->glyf + from;
}

static float top_of(const struct font *f, char letter) {
    const int glyph = f->quick[(uint8_t)letter];
    if (f->cff && glyph) {
        struct shape shape = { 0 };
        float top = 0;
        curves_outline(&(struct outline){ f, &shape, { .scale = 1 }, 0, 0 }, glyph);
        for (size_t i = 0; i < shape.points.count; i++)
            top = max2(top, -shape.points.items[i].y);
        shape_free(&shape);
        return top;
    }
    const uint32_t outline = glyph ? outline_of(f, glyph) : 0;
    return outline ? s16(f, outline + 8) : 0;
}

// How far letters reach up and down. It's in there up to three times, and not every font has all of them.
static void read_heights(struct font *f, uint32_t hhea, uint32_t os2) {
    f->ascent = s16(f, hhea + 4);
    f->descent = abs(s16(f, hhea + 6));  // some fonts have the wrong sign
    f->gap = s16(f, hhea + 8);
    if (os2 && (u16(f, os2 + 62) & 128 || (!f->ascent && !f->descent))) {  // it would rather have these numbers
        f->ascent = s16(f, os2 + 68);
        f->descent = -s16(f, os2 + 70);
        f->gap = s16(f, os2 + 72);
    }
    if (os2 && !f->ascent && !f->descent) {
        f->ascent = u16(f, os2 + 74);
        f->descent = u16(f, os2 + 76);
    }
    if (os2 && u16(f, os2) >= 2) {
        f->x_height = s16(f, os2 + 86);
        f->cap_height = s16(f, os2 + 88);
    }
    const float x = top_of(f, 'x'), h = top_of(f, 'H');
    f->x_height = f->x_height > 0 ? f->x_height : x > 0 ? x : f->ascent * 0.56f;
    f->cap_height = f->cap_height > 0 ? f->cap_height : h > 0 ? h : f->ascent;
    f->is_crisp = x > 0 && h > 0 && f->cap_height > f->x_height + f->units * 0.05f;  // icons would only get crooked
}

static void make_room_for_pairs(struct font *f) {
    f->known_pairs = pairs_know(f) ? calloc(KNOWN_PAIRS, sizeof *f->known_pairs) : NULL;
    if (pairs_know(f) && !f->known_pairs)
        page_failed("There isn't enough memory for that.");
}

struct font *font_read(const uint8_t *data, size_t size) {
    struct font *f = calloc(1, sizeof *f);
    if (!f)
        page_failed("There isn't enough memory for that.");
    *f = (struct font){ .data = data, .size = size };
    const uint32_t head = font_table(f, "head"), hhea = font_table(f, "hhea"), maxp = font_table(f, "maxp"), os2 = font_table(f, "OS/2");
    const uint32_t kern = font_table(f, "kern");
    f->glyf = font_table(f, "glyf");
    f->loca = font_table(f, "loca");
    f->hmtx = font_table(f, "hmtx");
    f->cff = f->glyf ? 0 : font_table(f, "CFF ");
    f->cpal = font_table(f, "CPAL");
    f->colr = f->cpal ? font_table(f, "COLR") : 0;
    if (!head || !hhea || !maxp || !f->hmtx || (!f->cff && (!f->glyf || !f->loca)) || !u16(f, head + 18) || !u16(f, hhea + 34)) {
        free(f);
        return NULL;
    }
    f->units = u16(f, head + 18);
    f->long_places = u16(f, head + 50);
    f->glyph_count = u16(f, maxp + 4);
    f->advance_count = u16(f, hhea + 34);
    f->is_bold = os2 && u16(f, os2 + 4) >= 600;
    f->average = os2 ? s16(f, os2 + 2) : f->units / 2;
    f->widest = s16(f, head + 40) - s16(f, head + 36);
    find_map(f);
    for (int c = 0; c < 256; c++)
        f->quick[c] = glyph_in_map(f, c);
    read_heights(f, hhea, os2);
    if (kern && u16(f, kern + 2) && u16(f, kern + 8) >> 8 == 0) {
        f->pair_count = u16(f, kern + 10);
        f->kern = kern + 18;
    }
    f->pairs = pairs_read(f);
    make_room_for_pairs(f);
    vary_read(f);
    return f;
}

void font_free(struct font *f) {
    if (!f)
        return;
    pairs_free(f->pairs);
    free(f->known_pairs);
    free(f);
}

static struct font *font_add(const uint8_t *data, size_t size, word family, int weight, int italic) {
    struct font *f = font_read(data, size);
    f->family = family, f->weight = weight, f->italic = italic;
    f->next = fonts;
    return fonts = f;
}

// What the page wants on each axis of the font: "wght" 500, "FILL" 1
static void set_axes(struct font *f, const struct face *face, const struct wish *wish) {
    vary_set(f, TAG('w', 'g', 'h', 't'), face->is_open ? wish->weight : max2(face->weight[0], min2(wish->weight, face->weight[1])));
    vary_set(f, TAG('w', 'd', 't', 'h'), face->is_any_width ? wish->wide : max2(face->wide[0], min2(wish->wide, face->wide[1])));
    vary_set(f, TAG('s', 'l', 'n', 't'), wish->italic && face->italic ? -14 : 0);
    if (wish->size)
        vary_set(f, TAG('o', 'p', 's', 'z'), wish->size);
    for (int i = 0; i < wish->axis_count; i++)
        vary_set(f, wish->axes[i].name, wish->axes[i].value);
}

const struct font *font_like(const struct font *f, const struct face *face, const struct wish *wish) {
    struct font like = *f;
    like.base = f;
    like.units = f->units / face->scale;
    like.ascent = face->up == NOTHING ? f->ascent : face->up * f->units;
    like.descent = face->down == NOTHING ? f->descent : face->down * f->units;
    like.gap = face->gap == NOTHING ? f->gap : face->gap * f->units;
    like.italic = f->italic || face->italic || wish->no_fakes & 2;
    like.is_bolder = wish->weight >= 600 && face->weight[1] < 600 && !(wish->no_fakes & 1)
                     && !(face->is_open && (f->is_bold || vary_has(f, TAG('w', 'g', 'h', 't'))));
    if (like.axis_count) {
        set_axes(&like, face, wish);
        like.x_height += vary_height(&like, TAG('x', 'h', 'g', 't'));
        like.cap_height += vary_height(&like, TAG('c', 'p', 'h', 't'));
        like.ascent += face->up == NOTHING ? vary_height(&like, TAG('h', 'a', 's', 'c')) : 0;
        like.descent -= face->down == NOTHING ? vary_height(&like, TAG('h', 'd', 's', 'c')) : 0;
        like.gap += face->gap == NOTHING ? vary_height(&like, TAG('h', 'l', 'g', 'p')) : 0;
    }
    for (const struct font *l = likes; l; l = l->next)
        if (l->base == f && l->units == like.units && l->ascent == like.ascent && l->descent == like.descent && l->gap == like.gap && l->italic == like.italic
            && l->is_bolder == like.is_bolder && !memcmp(l->places, like.places, sizeof like.places))
            return l;
    struct font *new = malloc(sizeof *new);
    if (!new)
        page_failed("There isn't enough memory for that.");
    like.next = likes;
    *new = like;
    likes = new;
    make_room_for_pairs(new);
    return new;
}

void font_forget_likes(void) {
    while (likes) {
        struct font *next = likes->next;
        free(likes->known_pairs);
        free(likes);
        likes = next;
    }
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

int font_layers(const struct font *f, int glyph, uint32_t *first) {
    const uint32_t list = f->colr + u32(f, f->colr + 4);
    int low = 0, high = f->colr ? u16(f, f->colr + 2) : 0;
    while (low < high) {
        const int middle = (low + high) / 2, other = u16(f, list + 6 * middle);
        if (other == glyph) {
            *first = u16(f, list + 6 * middle + 2);
            return u16(f, list + 6 * middle + 4);
        }
        *(other < glyph ? &low : &high) = other < glyph ? middle + 1 : middle;
    }
    return 0;
}

int font_layer(const struct font *f, uint32_t number, uint32_t *color) {
    const uint32_t at = f->colr + u32(f, f->colr + 8) + 4 * number, name = u16(f, at + 2);
    const uint32_t from = f->cpal + u32(f, f->cpal + 8) + 4 * (u16(f, f->cpal + 12) + name);
    if (name != 0xffff)
        *color = u8(f, from + 3) << 24 | u8(f, from + 2) << 16 | u8(f, from + 1) << 8 | u8(f, from);
    return u16(f, at);
}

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

static void add_glyph(struct outline *o, int glyph, struct matrix m, int depth);

struct point outline_place(const struct outline *o, struct matrix m, float x, float y) {
    const float px = x * m.a + y * m.c + m.e, py = x * m.b + y * m.d + m.f;
    return (struct point){ o->x + px * o->zones.scale, o->y - place_y(o->font, &o->zones, py) };
}

enum { WORDS_ = 1, PLACES = 2, SCALE = 8, MORE = 32, TWO_SCALES = 64, FOUR = 128 };

static int count_parts(const struct font *f, uint32_t at) {
    uint32_t flags = MORE;
    int count = 0;
    for (; flags & MORE && at < f->size; count++) {
        flags = u16(f, at);
        at += 4 + (flags & WORDS_ ? 4 : 2) + (flags & SCALE ? 2 : flags & TWO_SCALES ? 4 : flags & FOUR ? 8 : 0);
    }
    return count;
}

static struct point *room_for_points(int count) {
    struct point *points = calloc(count + 4, sizeof *points);  // the four more are for vary_points()
    if (!points)
        page_failed("There isn't enough memory for that.");
    return points;
}

float font_widening(const struct font *f, int glyph) {
    const uint32_t at = outline_of(f, glyph);
    const int contours = s16(f, at), count = !at ? 0 : contours < 0 ? count_parts(f, at + 10) : contours ? (int)u16(f, at + 8 + 2 * contours) + 1 : 0;
    struct point *points = room_for_points(count);
    vary_points(f, glyph, points, count, NULL, 0);
    const float by = points[count + 1].x - points[count].x;
    free(points);
    return by;
}

static void add_parts(struct outline *o, int whole, uint32_t at, struct matrix m, int depth) {
    const struct font *f = o->font;
    uint32_t flags;
    struct point *moves = NULL;
    if (f->axis_count) {
        const int count = count_parts(f, at);
        moves = room_for_points(count);
        vary_points(f, whole, moves, count, NULL, 0);
    }
    int number = 0;
    do {
        flags = u16(f, at);
        const int glyph = u16(f, at + 2);
        struct matrix part = { 1, 0, 0, 1, 0, 0 };
        at += 4;
        if (flags & PLACES) {
            part.e = flags & WORDS_ ? s16(f, at) : (int8_t)u8(f, at);
            part.f = flags & WORDS_ ? s16(f, at + 2) : (int8_t)u8(f, at + 1);
            part.e += moves ? moves[number].x : 0;
            part.f += moves ? moves[number].y : 0;
        }
        number++;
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
    free(moves);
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
    struct point p = outline_place(o, m, first.x, first.y), pull = { 0, 0 };
    int pulled = 0;
    start = all_off ? -1 : start;
    shape_move(o->shape, p.x, p.y);
    for (int i = 1; i <= count + all_off; i++) {
        const int at = (start + i) % count;
        const int last = i == count + all_off;
        const struct point q = last ? first : points[at];
        const int is_on = last || on[at];
        if (is_on) {
            p = outline_place(o, m, q.x, q.y);
            if (pulled) {
                struct point c = outline_place(o, m, pull.x, pull.y);
                shape_curve(o->shape, c.x, c.y, p.x, p.y);
            } else {
                shape_line(o->shape, p.x, p.y);
            }
            pulled = 0;
        } else {
            if (pulled) {
                struct point c = outline_place(o, m, pull.x, pull.y);
                p = outline_place(o, m, (pull.x + q.x) / 2, (pull.y + q.y) / 2);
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
    if (f->cff) {
        curves_outline(o, glyph);
        return;
    }
    uint32_t at = outline_of(f, glyph);
    const int contours = s16(f, at);
    if (!at)
        return;
    at += 10;
    if (contours < 0) {
        add_parts(o, glyph, at, m, depth);
        return;
    }
    const uint32_t ends = at;
    const int count = contours ? u16(f, ends + 2 * (contours - 1)) + 1 : 0;
    if (!count || (uint32_t)count > f->size)
        return;
    at += 2 * contours;
    at += 2 + u16(f, at);  // skips the instructions for old screens
    uint8_t *flags = malloc(count);
    uint16_t *stops = malloc(contours * sizeof *stops);
    struct point *points = room_for_points(count);
    if (!flags || !stops)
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
    int good = 0;
    for (int start = 0; good < contours; start = stops[good++] + 1) {
        const int last = stops[good] = u16(f, ends + 2 * good);
        if (last < start || last >= count)
            break;
    }
    if (f->axis_count)
        vary_points(f, glyph, points, count, stops, good);
    for (int i = 0, start = 0; i < good; start = stops[i++] + 1)
        add_contour(o, m, points + start, flags + start, stops[i] - start + 1);
    free(flags);
    free(stops);
    free(points);
}

void font_outline(const struct font *f, int glyph, float size, float x, float y, int crisp, struct shape *shape) {
    const float scale = size / f->units;
    struct outline o = { f, shape, { scale, f->x_height * scale, f->cap_height * scale, crisp && f->is_crisp }, x, y + f->down * size };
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
#define EVERYWHERE (struct dots){ -4096, -4096, 8192, 8192 }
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

// A font that isn't bold becomes it with a line around each letter. That line is as thick as in other browsers.
static void make_bolder(struct mask *mask, const struct shape *shape, struct matrix lean, float size) {
    const float part = 1 / 24.0f + (max2(9, min2(size, 36)) - 9) / 27 * (1 / 32.0f - 1 / 24.0f);
    struct shape line = { 0 };
    shape_stroke(&line, shape, &(struct stroke){ .width = size * part, .miter = 4, .cap = W_butt, .join = W_miter });
    const struct mask bold = mask_of(&line, lean, NOT_ZERO, EVERYWHERE);
    shape_free(&line);
    for (int y = 0; bold.cover && mask->cover && y < mask->at.high; y++)
        for (int x = 0; x < mask->at.wide; x++) {
            const int to_x = mask->at.x + x - bold.at.x, to_y = mask->at.y + y - bold.at.y;
            const uint8_t cover = mask->cover[y * mask->at.wide + x];
            if (to_x >= 0 && to_y >= 0 && to_x < bold.at.wide && to_y < bold.at.high && cover > bold.cover[to_y * bold.at.wide + to_x])
                bold.cover[to_y * bold.at.wide + to_x] = cover;
        }
    free(mask->cover);
    *mask = bold;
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
    note_list *const notes = draw_notes;
    static struct shape shape;
    draw_notes = NULL;           // this one is really needed
    shape_clear(&shape);
    font_outline(f, glyph, size, part / 4.0f, 0, 1, &shape);
    d = calloc(1, sizeof *d);
    if (!d)
        page_failed("There isn't enough memory for that.");
    *d = (struct drawn){ .next = *place, .font = f, .size = size, .glyph = glyph, .part = part, .slanted = slanted };
    const struct matrix lean = { 1, 0, slanted ? -0.25f : 0, 1, 0, 0 };
    d->mask = mask_of(&shape, lean, SIMPLE, EVERYWHERE);
    if (f->is_bolder)
        make_bolder(&d->mask, &shape, lean, size);
    d->mask.what = WHAT(WHAT((uintptr_t)f, float, size), int, glyph, part, slanted);
    draw_notes = notes;
    kept += sizeof *d + (size_t)d->mask.at.wide * d->mask.at.high;
    return &(*place = d)->mask;
}

// Letters can be between two dots, in steps of a quarter. Their lower edge is always between two rows.
static void draw_one(const struct font *f, int glyph, float size, float x, float baseline, int slanted, uint32_t color) {
    const struct paint paint = plain(color);
    const int steps = floorf(x * 4 + 0.5f);
    struct mask mask = *glyph_mask(f, glyph, size, steps & 3, slanted);
    mask.at.x += steps >> 2;
    mask.at.y += (int)floorf(baseline + 0.5f);
    draw_area(mask.at, &mask, &paint);
}

void draw_glyph(const struct font *f, int glyph, float size, float x, float baseline, int slanted, uint32_t color, int is_plain) {
    uint32_t first;
    if (glyph < 0)               // the letter before has it, too
        return;
    const int count = font_layers(f, glyph, &first), is_faded = count && !is_plain && color >> 24 < 255;
    const struct dots around = dots_of((struct area){ x - size, baseline - 2 * size, 3 * size, 3 * size });
    struct layer all;
    if (!count)
        draw_one(f, glyph, size, x, baseline, slanted, color);
    if (is_faded)                // what's below its parts mustn't shine through
        layer_start(&all, dots_both(around, layer->clip));
    for (int i = 0; i < count; i++) {
        uint32_t own = color | 0xff000000;
        const int part = font_layer(f, first + i, &own);
        page_steps(1);
        draw_one(f, part, size, x, baseline, slanted, is_plain ? color : own);
    }
    if (is_faded)
        layer_end((color >> 24) / 255.0f, NULL);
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
extern const uint8_t font_symbols_file[], font_symbols_file_end[], font_emojis_file[], font_emojis_file_end[];

void fonts_start(void) {
#define X(name, family, weight, italic) font_add(font_##name, font_##name##_end - font_##name, W_##family, weight, italic);
    FONTS(X)
#undef X
    symbols = font_add(font_symbols_file, font_symbols_file_end - font_symbols_file, W_symbol, 400, 0);
}

// This one is packed, because most pages don't need it. Its emojis get as big as those of other browsers, and stand as high.
const struct font *font_emojis(void) {
    size_t size;
    if (emojis)
        return emojis;
    const uint8_t *data = font_unpack(font_emojis_file, font_emojis_file_end - font_emojis_file, &size);
    struct font *f = font_read(data, size);
    f->emoji_sign = font_glyph(f, 0xfe0f);
    f->units *= 109 / 118.0f;
    f->down = 22 / 109.0f - 64 / f->units;
    f->ascent = 0.9277f * f->units, f->descent = 0.2441f * f->units, f->gap = 0;
    return emojis = f;
}
