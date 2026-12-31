// Draws into the window, or into a layer that's put into the window later.
#include "draw.h"

struct layer *layer;

// Multiplies all four parts of a color with a number from 0 to 255, two parts at a time, and divides them by 255.
static inline uint32_t times(uint32_t color, uint32_t by) {
    const uint32_t a = (color & 0xff00ff) * by + 0x800080, b = (color >> 8 & 0xff00ff) * by + 0x800080;
    return ((a + (a >> 8 & 0xff00ff)) >> 8 & 0xff00ff) | ((b + (b >> 8 & 0xff00ff)) & 0xff00ff00);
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
    if (paint->kind != PLAIN && !(row = malloc(at.wide * sizeof *row)))
        page_failed("There isn't enough memory for that.");
    if (paint->kind == PLAIN && !(color >> 24))
        return;
    for (int y = at.y; y < at.y + at.high; y++) {
        uint32_t *to = layer->dots + (size_t)(y - layer->at.y) * layer->at.wide + at.x - layer->at.x;
        const uint8_t *cover = mask ? mask->cover + (size_t)(y - mask->at.y) * mask->at.wide + at.x - mask->at.x : NULL;
        const struct mask *m = layer->mask;
        const uint8_t *limit = m ? m->cover + (size_t)(y - m->at.y) * m->at.wide + at.x - m->at.x : NULL;
        if (paint->kind == PICTURE)
            picture_row(paint, at.x + 0.5f, y + 0.5f, at.wide, row);
        else if (row)
            gradient_row(paint, at.x + 0.5f, y + 0.5f, at.wide, row);
        if (!cover && !limit && !row && color >> 24 == 255 && !layer->blend) {
            for (int x = 0; x < at.wide; x++)
                to[x] = color;
            continue;
        }
        for (int x = 0; x < at.wide; x++) {
            uint32_t c = cover ? cover[x] : 255;
            if (limit)
                c = c * limit[x] / 255;
            if (!c)
                continue;
            uint32_t from = row ? alpha == 255 ? row[x] : times(row[x], alpha) : color;
            if (c < 255)
                from = times(from, c);
            to[x] = layer->blend ? blended(to[x], from, layer->blend) : from >> 24 == 255 ? from : over(to[x], from);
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
    *new = (struct layer){ .at = at, .clip = at, .fade = 1, .below = layer };
    new->dots = calloc((size_t)at.wide * at.high + 1, sizeof *new->dots);
    if (!new->dots)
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
    draw_area(at, NULL, &paint);
    free(done->dots);
}

void layer_end_masked(float alpha, const struct mask *mask) {
    struct layer *done = layer;
    const struct paint paint = { .kind = PICTURE, .alpha = alpha, .dots = done->dots, .wide = done->at.wide, .high = done->at.high,
                                 .from_window = { 1, 0, 0, 1, -done->at.x, -done->at.y } };
    layer = done->below;
    draw_area(done->at, mask, &paint);
    free(done->dots);
}

struct clip clip_to_mask(struct mask mask) {
    const struct clip before = { layer->clip, layer->mask };
    struct mask *new = malloc(sizeof *new);
    if (!new)
        page_failed("There isn't enough memory for that.");
    *new = mask;
    layer->clip = dots_both(layer->clip, mask.at);
    for (int y = layer->clip.y; before.mask && y < layer->clip.y + layer->clip.high; y++)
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

// The shadow of a big box looks the same all along its edges. So this only blurs a small box, and stretches its middle.
void draw_shadow(struct area area, const float radii[8], float blur, uint32_t color, struct area without, const float without_radii[8]) {
    const struct paint paint = plain(color);
    if (area.wide <= 0 || area.high <= 0 || !(color >> 24))
        return;
    struct dots at = dots_of(area);
    float most = 0;
    for (int i = 0; radii && i < 8; i++)
        most = max2(most, radii[i]);
    const int edge = ceilf(blur * 1.5f + most) + 3, reach = ceilf(blur * 1.5f) + 6;
    const struct dots all = dots_both((struct dots){ at.x - reach, at.y - reach, at.wide + 2 * reach, at.high + 2 * reach }, layer->clip);
    if (!all.wide || !all.high)
        return;
    const struct dots small = { 0, 0, at.wide < 2 * edge + 1 ? at.wide : 2 * edge + 1, at.high < 2 * edge + 1 ? at.high : 2 * edge + 1 };
    struct shape shape = { 0 };
    shape_round(&shape, (struct area){ 0, 0, small.wide, small.high }, radii);
    struct mask mask = mask_of(&shape, same_place, SIMPLE, small);
    shape_free(&shape);
    mask_blur(&mask, blur / 2, blur / 2);
    struct mask big = { all, calloc(all.wide, all.high) };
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
    free(mask.cover);
    free(big.cover);
}

// A shadow inside of a box: everything around the hole is dark.
void draw_inner_shadow(struct area area, const float radii[8], struct area hole, const float hole_radii[8], float blur, uint32_t color) {
    const struct paint paint = plain(color);
    const int more = ceilf(blur * 1.5f) + 6;
    const struct dots at = dots_of(area), seen = dots_both(at, layer->clip);
    if (!seen.wide || !seen.high || !(color >> 24))
        return;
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
