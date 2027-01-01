// Draws into the window, or into a layer that's put into the window later.
#include "draw.h"

struct layer *layer;
note_list *FLEETING draw_notes;

// Two dots, or how much eight of them are covered. Taking them at once is much quicker.
typedef uint64_t __attribute__((may_alias, aligned(1))) several;

// Multiplies all four parts of a color, or of two of them, with a number from 0 to 255, and divides them by 255.
static inline uint64_t times(uint64_t colors, uint32_t by) {
    const uint64_t parts = 0x00ff00ff00ff00ff, half = 0x0080008000800080;
    const uint64_t a = (colors & parts) * by + half, b = (colors >> 8 & parts) * by + half;
    return ((a + (a >> 8 & parts)) >> 8 & parts) | ((b + (b >> 8 & parts)) & ~parts);
}

static inline uint32_t over(uint32_t below, uint32_t color) {
    return color + times(below, 255 - (color >> 24));
}

// What comes out where two colors meet. Both go from 0 to 1.
static float met(word how, float below, float own) {
    const float deep = below <= 0.25f ? ((16 * below - 12) * below + 4) * below : sqrtf(below);
    switch (how) {
    case W_multiply:
        return below * own;
    case W_screen:
        return below + own - below * own;
    case W_overlay:
        return met(W_hard_light, own, below);
    case W_hard_light:
        return own <= 0.5f ? 2 * below * own : 1 - 2 * (1 - below) * (1 - own);
    case W_soft_light:
        return own <= 0.5f ? below - (1 - 2 * own) * below * (1 - below) : below + (2 * own - 1) * (deep - below);
    case W_darken:
        return min2(below, own);
    case W_lighten:
        return max2(below, own);
    case W_color_dodge:
        return below <= 0 ? 0 : own >= 1 ? 1 : min2(1, below / (1 - own));
    case W_color_burn:
        return below >= 1 ? 1 : own <= 0 ? 0 : 1 - min2(1, (1 - below) / own);
    case W_difference:
        return fabsf(below - own);
    case W_exclusion:
        return below + own - 2 * below * own;
    default:                     // shortcut: hue, saturation, color and luminosity just cover it, they'd need all three parts at once
        return own;
    }
}

static uint32_t blended(uint32_t below, uint32_t own, word how) {
    const float a = (below >> 24) / 255.0f, b = (own >> 24) / 255.0f;
    if (a <= 0 || b <= 0)
        return over(below, own);
    uint32_t all = (uint32_t)((a + b - a * b) * 255 + 0.5f) << 24;
    for (int part = 0; part < 24; part += 8) {
        const float x = (below >> part & 255) / 255.0f, y = (own >> part & 255) / 255.0f;
        const float sum = how == W_plus_lighter ? x + y : x * (1 - b) + y * (1 - a) + a * b * met(how, min2(1, x / a), min2(1, y / b));
        all |= (uint32_t)(max2(0, min2(1, sum)) * 255 + 0.5f) << part;
    }
    return all;
}

uint32_t multiplied(uint32_t color) {
    const uint32_t alpha = color >> 24;
    return alpha == 255 ? color : alpha << 24 | (times(color, alpha) & 0xffffff);
}

struct paint plain(uint32_t color) {
    return (struct paint){ .kind = PLAIN, .color = color, .alpha = 1 };
}

// A dot of a picture, or nothing outside of it.
static inline uint32_t dot_at(const struct paint *p, int x, int y) {
    return x >= 0 && y >= 0 && x < p->wide && y < p->high ? p->dots[(size_t)y * p->wide + x] : 0;
}

static uint32_t mix(uint32_t a, uint32_t b, uint32_t by) {  // `by` goes from 0 to 256
    return (((a & 0xff00ff) * (256 - by) + (b & 0xff00ff) * by) >> 8 & 0xff00ff)
           | (((a >> 8 & 0xff00ff) * (256 - by) + (b >> 8 & 0xff00ff) * by) & 0xff00ff00);
}

static float wrap(float at, float step) {
    at = fmodf(at, step);
    return at < 0 ? at + step : at;
}

static void picture_row(const struct paint *p, float x, float y, int count, uint32_t *to) {
    const struct matrix *m = &p->from_window;
    const int exact = m->a == 1 && !m->b && !m->c && m->d == 1 && m->e == floorf(m->e) && m->f == floorf(m->f);
    if (exact && !p->repeats_x) {
        const int left = floorf(x + m->e), line = floorf(p->repeats_y ? wrap(y + m->f, p->step_y) : y + m->f);
        const int from = left < 0 ? -left : 0, end = left + count > p->wide ? p->wide - left : count;
        memset(to, 0, count * sizeof *to);
        if (line >= 0 && line < p->high && from < end)
            memcpy(to + from, p->dots + (size_t)line * p->wide + left + from, (end - from) * sizeof *to);
        return;
    }
    for (int i = 0; i < count; i++, x++) {
        float px = x * m->a + y * m->c + m->e, py = x * m->b + y * m->d + m->f;
        if (p->repeats_x)
            px = wrap(px, p->step_x);
        if (p->repeats_y)
            py = wrap(py, p->step_y);
        if (exact) {
            to[i] = dot_at(p, floorf(px), floorf(py));
            continue;
        }
        px -= 0.5f, py -= 0.5f;
        int left = floorf(px), top = floorf(py);
        uint32_t bx = (px - left) * 256, by = (py - top) * 256;
        int right = left + 1, bottom = top + 1;
        if (m->b == 0 && m->c == 0) {  // a picture that's only bigger or smaller keeps its sharp edges
            left = left < 0 ? 0 : left, top = top < 0 ? 0 : top;
            right = right >= p->wide ? p->wide - 1 : right, bottom = bottom >= p->high ? p->high - 1 : bottom;
        }
        to[i] = mix(mix(dot_at(p, left, top), dot_at(p, right, top), bx), mix(dot_at(p, left, bottom), dot_at(p, right, bottom), bx), by);
    }
}

static void gradient_row(const struct paint *p, float x, float y, int count, uint32_t *to) {
    const struct matrix *m = &p->from_window;
    const double first = p->last > p->first ? p->first : 0, by = (SHADES - 1) / (p->last > p->first ? p->last - first : 1);
    const double step = m->a * by, start = (0.5 * m->a + y * m->c + m->e - first) * by + 0.5;
    if (p->kind == LINEAR && !p->repeats && !p->reflects && fabs(step) < 1 << 16 && fabs(start) < 1 << 30) {
        const int64_t more = step * 4294967296;  // the most usual one, in whole numbers
        int64_t at = (int64_t)(start * 4294967296) + (int64_t)x * more;
        for (int i = 0; i < count; i++, at += more)
            to[i] = p->colors[at < 0 ? 0 : at >> 32 > SHADES - 1 ? SHADES - 1 : at >> 32];
        return;
    }
    for (int i = 0; i < count; i++, x++) {
        float px = x * m->a + y * m->c + m->e, py = x * m->b + y * m->d + m->f, at;
        if (p->kind == LINEAR)
            at = px;
        else if (p->kind == RADIAL)
            at = sqrtf(px * px + py * py);
        else
            at = wrap(atan2f(px, -py) / (2 * (float)M_PI), 1);
        if (p->last > p->first)
            at = (at - p->first) / (p->last - p->first);
        if (p->reflects)
            at = 1 - fabsf(wrap(at, 2) - 1);
        else if (p->repeats)
            at = wrap(at, 1);
        at = at > 0 ? at < 1 ? at : 1 : 0;
        to[i] = p->colors[(int)(at * (SHADES - 1) + 0.5f)];
    }
}

// Puts one color, or a row of them, on top of what's there. `alpha` is how much of the row is seen.
static void put(uint32_t *to, const uint32_t *row, uint32_t color, uint32_t alpha, int count) {
    int i = 0;
    if (row) {
        for (; i < count; i++) {
            const uint32_t from = alpha == 255 ? row[i] : times(row[i], alpha);
            to[i] = from >> 24 == 255 ? from : over(to[i], from);
        }
    } else if (color >> 24 == 255) {
        for (; i < count; i++)
            to[i] = color;
    } else {
        for (; i < count - 1; i += 2)
            *(several *)(to + i) = (color | (uint64_t)color << 32) + times(*(several *)(to + i), 255 - (color >> 24));
        if (i < count)
            to[i] = over(to[i], color);
    }
}

// What it looks like, as a number.
static uint64_t paint_what(const struct paint *p) {
    const uint64_t kind = WHAT(WHAT(p->kind, uint32_t, p->color), float, p->alpha);
    if (p->kind == PLAIN)
        return kind;
    const uint64_t place = hash_more(kind, &p->from_window, sizeof p->from_window);
    if (p->kind == PICTURE)
        return WHAT(WHAT(place, uint64_t, p->what), float, p->wide, p->high, p->repeats_x ? p->step_x : 0, p->repeats_y ? p->step_y : 0);
    return hash_more(WHAT(place, float, p->first, p->last, p->repeats, p->reflects), p->colors, SHADES * sizeof *p->colors);
}

static void note(struct dots at, uint64_t what) {
    at = dots_both(at, layer->clip);
    if (at.wide && at.high && layer->fade > 0)
        ADD(draw_notes) = (struct note){ at, WHAT(WHAT(what, uint64_t, layer->mask ? layer->mask->what : 0, layer->blend), float, layer->fade) };
}

uint64_t layer_what(const struct layer *l) {
    uint64_t what = 0;
    if (!draw_notes)
        return 0;
    what = hash_more(draw_notes->count - l->first, draw_notes->items + l->first, (draw_notes->count - l->first) * sizeof (struct note));
    draw_notes->count = l->first;
    return what;
}

void layer_join(const struct layer *l, uint64_t more) {
    const int is_empty = draw_notes->count == l->first;
    const uint64_t what = WHAT(more, uint64_t, layer_what(l));
    if (!is_empty)
        ADD(draw_notes) = (struct note){ l->at, what };
}

struct mask mask_noted(struct dots at, uint64_t what) {
    const struct mask mask = { at, malloc(1), what };  // the byte says that there's something, and gets freed like all masks
    if (!mask.cover)
        page_failed("There isn't enough memory for that.");
    return mask;
}

// Puts the notes about a layer into the one below.
static void notes_end(const struct layer *done, uint64_t more, struct dots limit) {
    const uint64_t cut = WHAT(WHAT(more, uint64_t, layer->mask ? layer->mask->what : 0, layer->blend), float, layer->fade);
    for (size_t i = done->first; i < draw_notes->count; i++) {
        struct note *n = &draw_notes->items[i];
        n->at = dots_both(n->at, dots_both(limit, layer->clip));
        n->what = WHAT(n->what, uint64_t, cut);
    }
}

static inline uint64_t eight(const uint8_t *cover, int x) { return cover ? *(several *)(cover + x) : ~0ull; }

void draw_area(struct dots at, const struct mask *mask, const struct paint *paint) {
    at = dots_both(at, layer->clip);
    if (mask)
        at = dots_both(at, mask->at);
    const float fade = paint->alpha * layer->fade;
    if (!at.wide || !at.high || (mask && !mask->cover) || fade <= 0)
        return;
    const uint32_t alpha = fade >= 1 ? 255 : fade * 255 + 0.5f;
    const uint32_t color = times(multiplied(paint->color), alpha);
    uint32_t *row = NULL;
    if (paint->kind == PLAIN && !(color >> 24))
        return;
    if (draw_notes) {
        note(at, WHAT(paint_what(paint), uint64_t, mask ? mask->what : 0, mask ? mask->at.x : 0, mask ? mask->at.y : 0));
        return;
    }
    if (paint->kind != PLAIN && !(row = malloc(at.wide * sizeof *row)))
        page_failed("There isn't enough memory for that.");
    for (int y = at.y; y < at.y + at.high; y++) {
        uint32_t *to = layer->dots + (size_t)(y - layer->at.y) * layer->at.wide + at.x - layer->at.x;
        const uint8_t *cover = mask ? mask->cover + (size_t)(y - mask->at.y) * mask->at.wide + at.x - mask->at.x : NULL;
        const struct mask *m = layer->mask;
        const uint8_t *limit = m ? m->cover + (size_t)(y - m->at.y) * m->at.wide + at.x - m->at.x : NULL;
        if (paint->kind == PICTURE)
            picture_row(paint, at.x + 0.5f, y + 0.5f, at.wide, row);
        else if (row)
            gradient_row(paint, at.x + 0.5f, y + 0.5f, at.wide, row);
        for (int x = 0, count; x < at.wide; x += count) {
            const int is_short = at.wide - x < 8;
            const uint64_t a = is_short ? 1 : eight(cover, x), b = is_short ? 1 : eight(limit, x);
            count = is_short ? at.wide - x : 8;
            if (!a || !b)            // there's nothing
                continue;
            if (!(~a | ~b) && !layer->blend) {  // all of it is there, and maybe of what comes next, too
                while (at.wide - x - count >= 8 && !(~eight(cover, x + count) | ~eight(limit, x + count)))
                    count += 8;
                put(to + x, row ? row + x : NULL, color, alpha, count);
                continue;
            }
            for (int i = x; i < x + count; i++) {
                const uint32_t c = (cover ? cover[i] : 255) * (limit ? limit[i] : 255) / 255;
                uint32_t from = row ? alpha == 255 ? row[i] : times(row[i], alpha) : color;
                if (!c)
                    continue;
                if (c < 255)
                    from = times(from, c);
                to[i] = layer->blend ? blended(to[i], from, layer->blend) : from >> 24 == 255 ? from : over(to[i], from);
            }
        }
    }
    free(row);
}

void draw_box(struct area area, uint32_t color) {
    const struct paint paint = plain(color);
    draw_area(dots_of(area), NULL, &paint);
}

void draw_shape(const struct shape *shape, struct matrix matrix, enum filling filling, const struct paint *paint) {
    struct mask mask = mask_of(shape, matrix, filling, layer->clip);
    draw_area(mask.at, &mask, paint);
    free(mask.cover);
}

int is_round(const float radii[8]) {
    for (int i = 0; radii && i < 8; i++)
        if (radii[i] > 0)
            return 1;
    return 0;
}

// Only the rows with the corners need a mask.
void draw_round(struct area area, const float radii[8], const struct paint *paint) {
    const struct dots at = dots_of(area);
    if (!is_round(radii)) {
        draw_area(at, NULL, paint);
        return;
    }
    if (draw_notes) {
        note(at, hash_more(WHAT(paint_what(paint), int, at.x, at.y, at.wide, at.high), radii, 8 * sizeof *radii));
        return;
    }
    struct shape shape = { 0 };
    shape_round(&shape, (struct area){ at.x, at.y, at.wide, at.high }, radii);
    int above = ceilf(max2(radii[1], radii[3])), below = ceilf(max2(radii[5], radii[7]));
    if (above + below > at.high)
        above = at.high, below = 0;
    for (int end = 0; end < 2; end++) {
        const struct dots rows = { at.x, end ? at.y + at.high - below : at.y, at.wide, end ? below : above };
        struct mask mask = mask_of(&shape, same_place, SIMPLE, dots_both(rows, layer->clip));
        draw_area(mask.at, &mask, paint);
        free(mask.cover);
    }
    draw_area((struct dots){ at.x, at.y + above, at.wide, at.high - above - below }, NULL, paint);
    shape_free(&shape);
}

void layer_start(struct layer *new, struct dots at) {
    *new = (struct layer){ .at = at, .clip = at, .fade = 1, .below = layer, .first = draw_notes ? draw_notes->count : 0 };
    if (!draw_notes && !(new->dots = calloc((size_t)at.wide * at.high + 1, sizeof *new->dots)))
        page_failed("There isn't enough memory for that.");
    layer = new;
}

void layer_end(float alpha, const struct matrix *matrix) {
    struct layer *done = layer;
    struct paint paint = { .kind = PICTURE, .alpha = alpha, .dots = done->dots, .wide = done->at.wide, .high = done->at.high };
    const struct matrix from = matrix ? matrix_back(*matrix) : same_place;
    layer = done->below;
    paint.from_window = matrix_then(from, (struct matrix){ 1, 0, 0, 1, -done->at.x, -done->at.y });
    struct dots at = done->at;
    if (matrix) {  // everything that a corner of it could reach
        float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
        for (int i = 0; i < 4; i++) {
            float x = done->at.x + (i & 1 ? done->at.wide : 0), y = done->at.y + (i & 2 ? done->at.high : 0);
            float px = x * matrix->a + y * matrix->c + matrix->e, py = x * matrix->b + y * matrix->d + matrix->f;
            left = min2(left, px), right = max2(right, px), top = min2(top, py), bottom = max2(bottom, py);
        }
        at = dots_of((struct area){ left - 1, top - 1, right - left + 2, bottom - top + 2 });
    }
    if (draw_notes && !matrix) {
        notes_end(done, WHAT(0, float, alpha), at);
        return;
    }
    if (draw_notes)
        paint.what = layer_what(done);
    draw_area(at, NULL, &paint);
    free(done->dots);
}

void layer_end_masked(float alpha, const struct mask *mask) {
    struct layer *done = layer;
    const struct paint paint = { .kind = PICTURE, .alpha = alpha, .dots = done->dots, .wide = done->at.wide, .high = done->at.high,
                                 .from_window = { 1, 0, 0, 1, -done->at.x, -done->at.y } };
    layer = done->below;
    if (draw_notes)
        notes_end(done, WHAT(mask->what, float, alpha), dots_both(done->at, mask->at));
    else
        draw_area(done->at, mask, &paint);
    free(done->dots);
}

void layer_cut(struct layer *l, const struct mask *mask) {
    for (size_t i = l->first; draw_notes && i < draw_notes->count; i++)
        draw_notes->items[i].what = WHAT(draw_notes->items[i].what, uint64_t, mask->what);
    for (size_t i = 0; !draw_notes && i < (size_t)l->at.wide * l->at.high; i++)
        for (int part = 0; part < 32; part += 8) {
            const uint32_t old = l->dots[i] >> part & 255;
            l->dots[i] -= (old - old * mask->cover[i] / 255) << part;
        }
}

struct clip clip_to_mask(struct mask mask) {
    const struct clip before = { layer->clip, layer->mask };
    struct mask *new = malloc(sizeof *new);
    if (!new)
        page_failed("There isn't enough memory for that.");
    *new = mask;
    layer->clip = dots_both(layer->clip, mask.at);
    if (before.mask)
        new->what = WHAT(mask.what, uint64_t, before.mask->what);
    for (int y = layer->clip.y; before.mask && !draw_notes && y < layer->clip.y + layer->clip.high; y++)
        for (int x = layer->clip.x; x < layer->clip.x + layer->clip.wide; x++) {
            uint8_t *cover = &new->cover[(size_t)(y - mask.at.y) * mask.at.wide + x - mask.at.x];
            const struct mask *b = before.mask;
            *cover = *cover * b->cover[(size_t)(y - b->at.y) * b->at.wide + x - b->at.x] / 255;
        }
    layer->mask = new;
    return before;
}

struct clip clip_to_shape(const struct shape *shape, struct matrix matrix, enum filling filling) {
    struct mask mask = mask_of(shape, matrix, filling, layer->clip);
    if (!mask.cover)
        mask.at = (struct dots){ layer->clip.x, layer->clip.y, 0, 0 };
    return clip_to_mask(mask);
}

struct clip clip_to(struct area area, const float radii[8]) {
    const struct clip before = { layer->clip, layer->mask };
    const struct dots at = dots_of(area);
    if (!is_round(radii)) {
        layer->clip = dots_both(layer->clip, at);
        return before;
    }
    if (draw_notes)
        return clip_to_mask(mask_noted(at, hash_more(WHAT(0, int, at.x, at.y, at.wide, at.high), radii, 8 * sizeof *radii)));
    struct shape shape = { 0 };
    shape_round(&shape, (struct area){ at.x, at.y, at.wide, at.high }, radii);
    struct mask mask = mask_of(&shape, same_place, SIMPLE, layer->clip);
    shape_free(&shape);
    return clip_to_mask(mask);
}

void clip_back(struct clip before) {
    if (layer->mask != before.mask) {
        free(layer->mask->cover);
        free(layer->mask);
    }
    layer->clip = before.clip;
    layer->mask = before.mask;
}

// A blurred box. The same ones come up again and again, so the last ones are kept.
static struct mask shadow_of(int wide, int high, const float radii[8], float blur) {
    static struct { float key[11]; struct mask mask; } kept[24];
    static int next;
    float key[11] = { wide, high, blur };
    memcpy(key + 3, radii ? radii : (float[8]){ 0 }, 8 * sizeof *key);
    for (int i = 0; i < 24; i++)
        if (kept[i].mask.cover && !memcmp(kept[i].key, key, sizeof key))
            return kept[i].mask;
    struct shape shape = { 0 };
    shape_round(&shape, (struct area){ 0, 0, wide, high }, radii);
    struct mask mask = mask_of(&shape, same_place, SIMPLE, (struct dots){ 0, 0, wide, high });
    shape_free(&shape);
    mask_blur(&mask, blur / 2, blur / 2);
    next = (next + 1) % 24;
    free(kept[next].mask.cover);
    memcpy(kept[next].key, key, sizeof key);
    return kept[next].mask = mask;
}

// The shadow of a big box looks the same all along its edges. So this only blurs a small box, and stretches its middle.
void draw_shadow(struct area area, const float radii[8], float blur, uint32_t color, struct area without, const float without_radii[8]) {
    const struct paint paint = plain(color);
    if (area.wide <= 0 || area.high <= 0 || !(color >> 24))
        return;
    struct dots at = dots_of(area);
    if (!at.wide || !at.high)    // it's thinner than a dot
        return;
    float most = 0;
    for (int i = 0; radii && i < 8; i++)
        most = max2(most, radii[i]);
    blur = min2(blur, MOST_SHADOW);
    const int edge = ceilf(blur * 1.5f + most) + 3, reach = ceilf(blur * 1.5f) + 6;
    const struct dots all = dots_both((struct dots){ at.x - reach, at.y - reach, at.wide + 2 * reach, at.high + 2 * reach }, layer->clip);
    if (!all.wide || !all.high)
        return;
    if (draw_notes) {
        const uint64_t what = WHAT(WHAT(color, float, area.x, area.y, area.wide, area.high, blur), float, without.x, without.y, without.wide, without.high);
        note(all, hash_more(radii ? hash_more(what, radii, 8 * sizeof *radii) : what, without_radii, 8 * sizeof *without_radii));
        return;
    }
    const struct dots small = { 0, 0, at.wide < 2 * edge + 1 ? at.wide : 2 * edge + 1, at.high < 2 * edge + 1 ? at.high : 2 * edge + 1 };
    const struct mask mask = shadow_of(small.wide, small.high, radii, blur);
    struct mask big = { .at = all, .cover = calloc(all.wide, all.high) };
    if (!big.cover || !mask.cover)
        page_failed("There isn't enough memory for that.");
    for (int y = all.y; y < all.y + all.high; y++) {
        int from_y = y - at.y;
        from_y = from_y < edge ? from_y : from_y >= at.high - edge ? from_y - at.high + small.high : small.high < 2 * edge + 1 ? from_y : edge;
        from_y -= mask.at.y;
        if (from_y < 0 || from_y >= mask.at.high)
            continue;
        for (int x = all.x; x < all.x + all.wide; x++) {
            int from_x = x - at.x;
            from_x = from_x < edge ? from_x : from_x >= at.wide - edge ? from_x - at.wide + small.wide : small.wide < 2 * edge + 1 ? from_x : edge;
            from_x -= mask.at.x;
            if (from_x >= 0 && from_x < mask.at.wide)
                big.cover[(size_t)(y - all.y) * all.wide + x - all.x] = mask.cover[(size_t)from_y * mask.at.wide + from_x];
        }
    }
    // The shadow isn't under the box itself, which could be see-through.
    struct shape hole = { 0 };
    const struct dots inside = dots_of(without);
    shape_round(&hole, (struct area){ inside.x, inside.y, inside.wide, inside.high }, without_radii);
    struct mask cut = mask_of(&hole, same_place, SIMPLE, all);
    shape_free(&hole);
    for (int y = 0; cut.cover && y < cut.at.high; y++)
        for (int x = 0; x < cut.at.wide; x++) {
            uint8_t *cover = &big.cover[(size_t)(y + cut.at.y - all.y) * all.wide + x + cut.at.x - all.x];
            *cover = *cover * (255 - cut.cover[(size_t)y * cut.at.wide + x]) / 255;
        }
    draw_area(all, &big, &paint);
    free(cut.cover);
    free(big.cover);
}

// A shadow inside of a box: everything around the hole is dark.
void draw_inner_shadow(struct area area, const float radii[8], struct area hole, const float hole_radii[8], float blur, uint32_t color) {
    const struct paint paint = plain(color);
    blur = min2(blur, MOST_SHADOW);
    const int more = ceilf(blur * 1.5f) + 6;
    const struct dots at = dots_of(area), seen = dots_both(at, layer->clip);
    if (!seen.wide || !seen.high || !(color >> 24))
        return;
    if (draw_notes) {
        const uint64_t what = WHAT(WHAT(color, float, area.x, area.y, area.wide, area.high, blur), float, hole.x, hole.y, hole.wide, hole.high);
        note(seen, hash_more(hash_more(what, radii, 8 * sizeof *radii), hole_radii, 8 * sizeof *hole_radii));
        return;
    }
    struct shape shape = { 0 };
    const struct dots around = { seen.x - more, seen.y - more, seen.wide + 2 * more, seen.high + 2 * more };
    shape_round(&shape, (struct area){ around.x, around.y, around.wide, around.high }, NULL);
    shape_round(&shape, hole, hole_radii);
    struct mask mask = mask_of(&shape, same_place, EVEN_ODD, around);
    shape_free(&shape);
    mask_blur(&mask, blur / 2, blur / 2);
    const struct clip before = clip_to(area, radii);
    draw_area(mask.at, &mask, &paint);
    clip_back(before);
    free(mask.cover);
}
