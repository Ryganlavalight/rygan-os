// Filters: pictures that get blurred, moved, colored and put together again. Colors in here are multiplied by alpha.
// shortcut: in "url(#filter)", lamps, matrices of dots and pictures from elsewhere aren't known, until websites need them.
#include "paint.h"

static void *room_for(size_t size) {
    void *new = malloc(size + 1);
    if (!new)
        page_failed("There isn't enough memory for that.");
    return new;
}

static size_t dots_in(struct dots at) { return (size_t)at.wide * at.high; }
static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }

struct mask mask_of_layer(const struct layer *l, int by_light) {
    if (draw_notes)
        return mask_noted(l->at, WHAT(by_light, uint64_t, layer_what(l)));
    struct mask mask = { .at = l->at, .cover = room_for(dots_in(l->at)) };
    for (size_t i = 0; i < dots_in(l->at); i++)
        mask.cover[i] = by_light ? (54 * (l->dots[i] >> 16 & 255) + 183 * (l->dots[i] >> 8 & 255) + 19 * (l->dots[i] & 255)) >> 8 : l->dots[i] >> 24;
    return mask;
}

// Four numbers with 16 bits each, for the four parts of a color. So all of them can be added and multiplied at once.
#define PARTS 0x00ff00ff00ff00ffull
#define EACH 0x0001000100010001ull

static inline uint64_t spread(uint32_t color) {
    const uint64_t two = (color | (uint64_t)color << 16) & 0x0000ffff0000ffff;
    return (two | two << 8) & PARTS;
}

static inline uint32_t gather(uint64_t parts) {
    parts = (parts | parts >> 8) & 0x0000ffff0000ffff;
    return parts | parts >> 16;
}

static inline uint64_t scaled(uint64_t parts, uint32_t by) {  // `by` is that much of 65536
    const uint64_t low = 0x0000ffff0000ffff, half = 0x0000800000008000;
    return (((parts & low) * by + half) >> 16 & low) | (((parts >> 16 & low) * by + half) & ~low);
}

// One step of a blur: everything becomes the average of what's around it, first in the rows, and then in the columns.
static void average(uint64_t *dots, uint64_t *between, int wide, int high, int across, int down) {
    const uint32_t scale = (65536 + across / 2) / across, scale_down = (65536 + down / 2) / down;
    for (int y = 0; y < high; y++) {
        const uint64_t *from = dots + (size_t)y * wide;
        uint64_t sum = 0, *to = between + (size_t)y * wide;
        for (int x = -(across / 2); x < wide; x++) {
            sum += x + across / 2 < wide ? from[x + across / 2] : 0;
            sum -= x > across / 2 ? from[x - across / 2 - 1] : 0;
            if (x >= 0)
                to[x] = scaled(sum, scale);
        }
    }
    uint64_t *sums = room_for(wide * sizeof *sums);  // going through the rows is much quicker than going down each column
    memset(sums, 0, wide * sizeof *sums);
    for (int y = -(down / 2); y < high; y++) {
        const uint64_t *in = y + down / 2 < high ? between + (size_t)(y + down / 2) * wide : NULL;
        const uint64_t *out = y > down / 2 ? between + (size_t)(y - down / 2 - 1) * wide : NULL;
        for (int x = 0; in && x < wide; x++)
            sums[x] += in[x];
        for (int x = 0; out && x < wide; x++)
            sums[x] -= out[x];
        for (int x = 0; y >= 0 && x < wide; x++)
            dots[(size_t)y * wide + x] = scaled(sums[x], scale_down);
    }
    free(sums);
}

static int inside(int at, int count) {  // the number of the dot that's there, like in a mirror at both ends
    at = at < 0 ? -1 - at : at;
    at %= 2 * count;
    return at < count ? at : 2 * count - 1 - at;
}

// Like mask_blur(), but for colors. There's nothing around the picture, or the same once more, like in a mirror.
static void blur_dots(uint32_t *dots, struct dots at, float across, float down, int is_mirrored) {
    const float radius = min2(across, down), size = 3 * sqrtf(2 * (float)M_PI) / 4;
    const int shift = radius >= 32 ? 3 : radius >= 16 ? 2 : radius >= 8 ? 1 : 0, by = 1 << shift;
    const int size_x = (int)(min2(across, MOST_BLUR) / by * size + 0.5f) | 1, size_y = (int)(min2(down, MOST_BLUR) / by * size + 0.5f) | 1;
    if ((size_x < 2 && size_y < 2) || !at.wide || !at.high)
        return;
    // The squares that become one dot are always in the same places of the window. So a part of a picture looks like all of it.
    const int left = at.x & (by - 1), top = at.y & (by - 1), more_x = size_x / 2 * 3 + 1, more_y = size_y / 2 * 3 + 1;
    const int small_x = (left + at.wide + by - 1) >> shift, small_y = (top + at.high + by - 1) >> shift;
    const int wide = small_x + 2 * more_x, high = small_y + 2 * more_y;
    uint64_t *small = room_for((size_t)wide * high * sizeof *small), *between = room_for((size_t)wide * high * sizeof *between);
    memset(small, 0, (size_t)wide * high * sizeof *small);
    for (int y = is_mirrored ? -top : 0; y < (is_mirrored ? (small_y << shift) - top : at.high); y++) {
        const uint32_t *from = dots + (size_t)inside(y, at.high) * at.wide;
        uint64_t *to = small + (size_t)((y + top) >> shift) * wide + (size_t)more_y * wide + more_x;
        for (int x = 0; x < at.wide; x++)
            to[(x + left) >> shift] += spread(from[x]);
        for (int x = 1; is_mirrored && x <= left; x++)
            to[0] += spread(from[inside(-x, at.wide)]);
        for (int x = at.wide; is_mirrored && x < (small_x << shift) - left; x++)
            to[small_x - 1] += spread(from[inside(x, at.wide)]);
    }
    for (size_t i = 0; shift && i < (size_t)wide * high; i++)
        small[i] = (small[i] + (EACH << (2 * shift - 1))) >> 2 * shift & PARTS;
    for (int y = 0; is_mirrored && y < high; y++) {
        const uint64_t *from = small + (size_t)(inside(y - more_y, small_y) + more_y) * wide + more_x;
        uint64_t *to = small + (size_t)y * wide;
        if (y < more_y || y >= more_y + small_y)
            memcpy(to + more_x, from, small_x * sizeof *to);
        for (int x = 0; x < more_x; x++)
            to[x] = from[inside(x - more_x, small_x)], to[more_x + small_x + x] = from[inside(small_x + x, small_x)];
    }
    for (int round = 0; round < 3; round++)
        average(small, between, wide, high, size_x, size_y);
    for (int y = 0; y < at.high; y++) {  // each dot is somewhere between four of the small picture
        const int below = 2 * (y + top) + 1 + by, part = (below & (2 * by - 1)) << 3 >> shift;
        const uint64_t *b = small + (size_t)((below >> (shift + 1)) + more_y) * wide + more_x - 1, *a = b - wide;
        uint32_t *to = dots + (size_t)y * at.wide;
        for (int x = 0; x < small_x + 2; x++)
            between[x] = a[x] * (16 - part) + b[x] * part;
        for (int x = 0; x < at.wide; x++) {
            const int right = 2 * (x + left) + 1 + by;
            const uint64_t *i = between + (right >> (shift + 1));
            to[x] = gather((i[0] * 16 + (i[1] - i[0]) * ((right & (2 * by - 1)) << 3 >> shift) + (EACH << 7)) >> 8 & PARTS);
        }
    }
    free(small);
    free(between);
}

static void change_colors(struct layer *l, const float m[9], float more) {  // `more` is added to each color
    uint32_t last = 0, new = 0;
    for (size_t i = 0; i < dots_in(l->at); i++) {
        const uint32_t c = l->dots[i];
        const float alpha = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
        if (c != last)           // many dots next to each other have the same color
            new = c & 0xff000000;
        for (int k = 0; c != last && k < 3; k++)
            new |= (uint32_t)(max2(0, min2(alpha, m[3 * k] * r + m[3 * k + 1] * g + m[3 * k + 2] * b + more * alpha)) + 0.5f) << (16 - 8 * k);
        l->dots[i] = new;
        last = c;
    }
}

static struct paint picture_of(const uint32_t *dots, struct dots at) {
    return (struct paint){ .kind = PICTURE, .alpha = 1, .dots = dots, .wide = at.wide, .high = at.high, .from_window = { 1, 0, 0, 1, -at.x, -at.y } };
}

static void drop_shadow(struct layer *l, uint32_t color, float x, float y, float across, float down) {
    struct mask mask = mask_of_layer(l, 0);
    struct layer both;
    const struct paint paint = plain(color), own = picture_of(l->dots, l->at);
    mask_blur(&mask, across, down);
    mask.at.x += roundf(x), mask.at.y += roundf(y);
    layer_start(&both, l->at);
    draw_area(mask.at, &mask, &paint);
    draw_area(l->at, NULL, &own);
    layer = both.below;
    free(mask.cover);
    free(l->dots);
    l->dots = both.dots;
}

static void use_filter(struct layer *l, const struct filter *f, float scale) {
    const float a = f->amount, c = cosf(a), n = sinf(a), r = 0.2126f, g = 0.7152f, b = 0.0722f;
    float grey = 1 - min2(a, 1);
    switch (f->kind) {
    case W_blur:
        blur_dots(l->dots, l->at, a * scale, a * scale, l->is_mirrored);
        break;
    case W_drop_shadow:
        if (f->shadow)
            drop_shadow(l, f->shadow->color, f->shadow->x * scale, f->shadow->y * scale, f->shadow->blur * scale, f->shadow->blur * scale);
        break;
    case W_brightness:
        change_colors(l, (float[9]){ a, 0, 0, 0, a, 0, 0, 0, a }, 0);
        break;
    case W_contrast:
        change_colors(l, (float[9]){ a, 0, 0, 0, a, 0, 0, 0, a }, 0.5f - a / 2);
        break;
    case W_invert:
        change_colors(l, (float[9]){ 1 - 2 * a, 0, 0, 0, 1 - 2 * a, 0, 0, 0, 1 - 2 * a }, a);
        break;
    case W_saturate:
        grey = a;
        __attribute__((fallthrough));
    case W_grayscale:
        change_colors(l, (float[9]){ r + (1 - r) * grey, g - g * grey, b - b * grey, r - r * grey, g + (1 - g) * grey, b - b * grey,
                                     r - r * grey, g - g * grey, b + (1 - b) * grey }, 0);
        break;
    case W_sepia:
        change_colors(l, (float[9]){ 0.393f + 0.607f * grey, 0.769f * (1 - grey), 0.189f * (1 - grey), 0.349f * (1 - grey), 0.686f + 0.314f * grey,
                                     0.168f * (1 - grey), 0.272f * (1 - grey), 0.534f * (1 - grey), 0.131f + 0.869f * grey }, 0);
        break;
    case W_hue_rotate:
        change_colors(l, (float[9]){ r + c * (1 - r) - n * r, g - c * g - n * g, b - c * b + n * (1 - b), r - c * r + n * 0.143f,
                                     g + c * (1 - g) + n * 0.140f, b - c * b - n * 0.283f, r - c * r - n * (1 - r), g - c * g + n * g,
                                     b + c * (1 - b) + n * b }, 0);
        break;
    case W_opacity:
        for (size_t i = 0; i < dots_in(l->at); i++)
            for (int part = 0; part < 32; part += 8) {
                const uint32_t old = l->dots[i] >> part & 255;
                l->dots[i] += ((uint32_t)(old * min2(a, 1) + 0.5f) - old) << part;
            }
        break;
    }
}

// "url(#filter)": a part of a drawing with steps, and each step makes a picture out of the ones before it.
struct result {
    const char *name;            // NULL if it has none
    uint32_t *dots;
    struct dots where;           // there's nothing outside of that
    int is_linear;               // its colors say how much light there is, not how bright that looks
};
struct chain {
    const struct node *filter;
    struct area box;             // around what gets filtered
    struct sight in;
    struct matrix m;             // from these numbers to the window
    float by_x, by_y;            // how big one unit of the steps is in the window
    struct dots at, region;      // what the pictures show, and what of it isn't cut off
    const uint32_t *source;
    struct result results[24];
    int count;
};

static int is_value(const struct node *n, word name, const char *value) {
    const char *own = node_value(n, name);
    return own && same(own, strlen(own), value);
}

static void change_light(uint32_t *dots, size_t count, int is_linear) {
    static uint8_t tables[2][256];
    if (!tables[0][255])
        for (int i = 0; i < 256; i++) {
            const float v = i / 255.0f;
            tables[1][i] = 255 * (v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f)) + 0.5f;
            tables[0][i] = 255 * (v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f) + 0.5f;
        }
    for (size_t i = 0; i < count; i++) {
        const uint32_t a = dots[i] >> 24;
        uint32_t new = a << 24;
        for (int part = 0; a && part < 24; part += 8)
            new |= (tables[is_linear][least(255, ((dots[i] >> part & 255) * 255 + a / 2) / a)] * a + 127) / 255 << part;
        dots[i] = new;
    }
}

static struct dots in_dots(const struct chain *c, struct area a) {
    const struct edges e = turned_edges((struct edges){ a.x, a.y, a.x + a.wide, a.y + a.high }, c->m);
    return dots_of((struct area){ e.left, e.top, e.right - e.left, e.bottom - e.top });
}

// The area that a filter or one of its steps says, in the numbers of what gets filtered.
static struct area area_said(const struct node *n, const struct chain *c, int by_box, struct area usual) {
    const struct area b = by_box ? c->box : (struct area){ 0, 0, 1, 1 };
    const float w = by_box ? 1 : c->in.w, h = by_box ? 1 : c->in.h;
    const float x = svg_amount(n, W_x, w, NOTHING), y = svg_amount(n, W_y, h, NOTHING), wide = svg_amount(n, W_width, w, NOTHING), high = svg_amount(n, W_height, h, NOTHING);
    return (struct area){ x == NOTHING ? usual.x : b.x + x * b.wide, y == NOTHING ? usual.y : b.y + y * b.high,
                          wide == NOTHING ? usual.wide : wide * b.wide, high == NOTHING ? usual.high : high * b.high };
}

static struct area region_of(const struct chain *c) {
    const int by_box = !is_value(c->filter, W_filterunits, "userSpaceOnUse");
    const struct area b = by_box ? c->box : (struct area){ 0, 0, c->in.w, c->in.h };
    return area_said(c->filter, c, by_box, (struct area){ b.x - b.wide / 10, b.y - b.high / 10, b.wide * 1.2f, b.high * 1.2f });
}

static int goes_by_light(const struct node *step) {
    for (const struct node *n = step; n && n->space == SVG; n = n->parent) {
        const char *own = node_value(n, W_color_interpolation_filters), *style = node_value(n, W_style);
        style = style ? strstr(style, "color-interpolation-filters") : NULL;
        if (own || style)
            return own ? !same(own, strlen(own), "sRGB") : !strstr(style, "sRGB") && !strstr(style, "srgb");
    }
    return 1;
}

// A copy of what a step gets.
static uint32_t *given(const struct chain *c, const struct node *n, word name, int is_linear, struct dots *where) {
    const struct result *from = c->count ? &c->results[c->count - 1] : NULL;
    const size_t count = dots_in(c->at);
    uint32_t *dots = room_for(count * sizeof *dots);
    const int only_alpha = is_value(n, name, "SourceAlpha");
    for (int i = c->count - 1; i >= 0; i--)
        if (c->results[i].name && node_value(n, name) && !strcmp(c->results[i].name, node_value(n, name))) {
            from = &c->results[i];
            break;
        }
    if (only_alpha || is_value(n, name, "SourceGraphic"))
        from = NULL;
    memcpy(dots, from ? from->dots : c->source, count * sizeof *dots);
    for (size_t i = 0; only_alpha && i < count; i++)
        dots[i] &= 0xff000000;
    if ((from && from->is_linear) != is_linear && !only_alpha)
        change_light(dots, count, is_linear);
    *where = from ? from->where : c->region;
    return dots;
}

static uint32_t *moved_dots(uint32_t *old, struct dots at, int by_x, int by_y) {
    uint32_t *new = room_for(dots_in(at) * sizeof *new);
    for (int y = 0; y < at.high; y++)
        for (int x = 0; x < at.wide; x++) {
            const int from_x = x - by_x, from_y = y - by_y;
            new[(size_t)y * at.wide + x] = from_x >= 0 && from_y >= 0 && from_x < at.wide && from_y < at.high ? old[(size_t)from_y * at.wide + from_x] : 0;
        }
    free(old);
    return new;
}

static uint32_t together(uint32_t a, uint32_t b, uint32_t by_a, uint32_t by_b) {  // so many 255ths of both
    uint32_t all = 0;
    for (int part = 0; part < 32; part += 8)
        all |= least(255, ((a >> part & 255) * by_a + (b >> part & 255) * by_b + 127) / 255) << part;
    return all;
}

static void compose(uint32_t *a, const uint32_t *b, size_t count, const struct node *step) {  // `a` is the upper one
    float k[4] = { 0 };
    const word names[4] = { W_k1, W_k2, W_k3, W_k4 };
    const char *how = step ? node_value(step, W_operator) : NULL;
    for (int i = 0; i < 4 && step; i++)
        svg_numbers(step, names[i], &k[i], 1);
    how = how ? how : "over";
    for (size_t i = 0; i < count; i++) {
        const uint32_t own = a[i] >> 24, other = b[i] >> 24;
        if (!strcmp(how, "arithmetic")) {
            uint32_t new = 0;
            float most = 1;
            for (int part = 24; part >= 0; part -= 8) {
                const float x = (a[i] >> part & 255) / 255.0f, y = (b[i] >> part & 255) / 255.0f, v = max2(0, min2(most, k[0] * x * y + k[1] * x + k[2] * y + k[3]));
                most = part == 24 ? v : most;
                new |= (uint32_t)(v * 255 + 0.5f) << part;
            }
            a[i] = new;
            continue;
        }
        a[i] = !strcmp(how, "in") ? together(a[i], b[i], other, 0) : !strcmp(how, "out") ? together(a[i], b[i], 255 - other, 0)
             : !strcmp(how, "atop") ? together(a[i], b[i], other, 255 - own) : !strcmp(how, "xor") ? together(a[i], b[i], 255 - other, 255 - own)
             : !strcmp(how, "lighter") ? together(a[i], b[i], 255, 255) : together(a[i], b[i], 255, 255 - own);
    }
}

static uint32_t *blend_dots(uint32_t *a, uint32_t *b, struct dots at, const char *mode) {
    struct layer l;
    const struct paint paint = picture_of(a, at);
    layer_start(&l, at);
    memcpy(l.dots, b, dots_in(at) * sizeof *b);
    layer->blend = mode && strcmp(mode, "normal") ? word_of(mode, strlen(mode)) : 0;
    draw_area(at, NULL, &paint);
    layer = l.below;
    free(a);
    free(b);
    return l.dots;
}

// How much there is of red, green, blue and alpha, from 0 to 1 and not multiplied, and back.
static void take_apart(uint32_t dot, float parts[4]) {
    const uint32_t a = dot >> 24;
    for (int i = 0; i < 3; i++)
        parts[i] = a ? min2(1, (float)(dot >> (16 - 8 * i) & 255) / a) : 0;
    parts[3] = a / 255.0f;
}

static uint32_t put_together(const float parts[4]) {
    const float a = max2(0, min2(1, parts[3]));
    uint32_t dot = (uint32_t)(a * 255 + 0.5f) << 24;
    for (int i = 0; i < 3; i++)
        dot |= (uint32_t)(max2(0, min2(1, parts[i])) * a * 255 + 0.5f) << (16 - 8 * i);
    return dot;
}

static void color_matrix(uint32_t *dots, size_t count, const struct node *step) {
    float v[20] = { 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0 }, given[20];
    const char *type = node_value(step, W_type);
    const int got = svg_numbers(step, W_values, given, 20);
    if (type && !strcmp(type, "saturate")) {
        const float s = got ? given[0] : 1;
        const float m[9] = { 0.213f + 0.787f * s, 0.715f - 0.715f * s, 0.072f - 0.072f * s, 0.213f - 0.213f * s, 0.715f + 0.285f * s, 0.072f - 0.072f * s,
                             0.213f - 0.213f * s, 0.715f - 0.715f * s, 0.072f + 0.928f * s };
        for (int i = 0; i < 9; i++)
            v[i / 3 * 5 + i % 3] = m[i];
    } else if (type && !strcmp(type, "hueRotate")) {
        const float turn = (got ? given[0] : 0) * (float)M_PI / 180, c = cosf(turn), s = sinf(turn);
        const float m[9] = { 0.213f + c * 0.787f - s * 0.213f, 0.715f - c * 0.715f - s * 0.715f, 0.072f - c * 0.072f + s * 0.928f,
                             0.213f - c * 0.213f + s * 0.143f, 0.715f + c * 0.285f + s * 0.140f, 0.072f - c * 0.072f - s * 0.283f,
                             0.213f - c * 0.213f - s * 0.787f, 0.715f - c * 0.715f + s * 0.715f, 0.072f + c * 0.928f + s * 0.072f };
        for (int i = 0; i < 9; i++)
            v[i / 3 * 5 + i % 3] = m[i];
    } else if (type && !strcmp(type, "luminanceToAlpha")) {
        memset(v, 0, sizeof v);
        v[15] = 0.2125f, v[16] = 0.7154f, v[17] = 0.0721f;
    } else if (got == 20) {
        memcpy(v, given, sizeof v);
    }
    for (size_t i = 0; i < count; i++) {
        float p[4], new[4];
        take_apart(dots[i], p);
        for (int k = 0; k < 4; k++)
            new[k] = v[5 * k] * p[0] + v[5 * k + 1] * p[1] + v[5 * k + 2] * p[2] + v[5 * k + 3] * p[3] + v[5 * k + 4];
        dots[i] = put_together(new);
    }
}

// <feFuncR> and the others say what becomes of each strength of a color.
static void change_strengths(uint32_t *dots, size_t count, const struct node *step) {
    static const word names[4] = { W_fefuncr, W_fefuncg, W_fefuncb, W_fefunca };
    float tables[4][256];
    for (int k = 0; k < 4; k++) {
        const struct node *own = NULL;
        for (const struct node *c = step->first; c; c = c->after)
            own = c->kind == ELEMENT && c->name == names[k] ? c : own;
        float values[64], slope = 1, more = 0, big = 1, power = 1, offset = 0;
        const char *type = own ? node_value(own, W_type) : NULL;
        const int got = own ? svg_numbers(own, W_tablevalues, values, 64) : 0;
        if (own) {
            svg_numbers(own, W_slope, &slope, 1), svg_numbers(own, W_intercept, &more, 1);
            svg_numbers(own, W_amplitude, &big, 1), svg_numbers(own, W_exponent, &power, 1), svg_numbers(own, W_offset, &offset, 1);
        }
        for (int i = 0; i < 256; i++) {
            const float v = i / 255.0f;
            float new = v;
            if (type && !strcmp(type, "linear")) {
                new = slope * v + more;
            } else if (type && !strcmp(type, "gamma")) {
                new = big * powf(v, power) + offset;
            } else if (type && !strcmp(type, "discrete") && got) {
                new = values[least(got - 1, v * got)];
            } else if (type && !strcmp(type, "table") && got) {
                const int at = least(got - 1, v * (got - 1));
                new = at + 1 < got ? values[at] + (v * (got - 1) - at) * (values[at + 1] - values[at]) : values[at];
            }
            tables[k][i] = new;
        }
    }
    for (size_t i = 0; i < count; i++) {
        float p[4];
        take_apart(dots[i], p);
        for (int k = 0; k < 4; k++)
            p[k] = tables[k][(int)(p[k] * 255 + 0.5f)];
        dots[i] = put_together(p);
    }
}

static uint32_t stronger(uint32_t a, uint32_t b, int or_weaker) {
    uint32_t all = 0;
    for (int part = 0; part < 32; part += 8) {
        const uint32_t x = a >> part & 255, y = b >> part & 255;
        all |= (or_weaker == (y < x) ? y : x) << part;
    }
    return all;
}

// Everything gets thicker, or thinner.
static void change_thickness(uint32_t *dots, struct dots at, int across, int down, int is_thinner) {
    uint32_t *row = room_for((at.wide + at.high + 200) * sizeof *row);
    for (int way = 0; way < 2; way++) {
        const int reach = way ? down < 100 ? down : 100 : across < 100 ? across : 100, step = way ? at.wide : 1, count = way ? at.high : at.wide;
        for (int line = 0; reach > 0 && line < (way ? at.wide : at.high); line++) {
            uint32_t *first = dots + (way ? (size_t)line : (size_t)line * at.wide);
            page_steps(count);
            memset(row, 0, (count + 2 * reach) * sizeof *row);
            for (int i = 0; i < count; i++)
                row[reach + i] = first[(size_t)i * step];
            // Each dot goes by more and more of the ones behind it, until it's all that are in reach.
            for (int have = 1, more; have < 2 * reach + 1; have += more) {
                more = min2(have, 2 * reach + 1 - have);
                for (int i = 0; i + more < count + 2 * reach; i++)
                    row[i] = stronger(row[i], row[i + more], is_thinner);
            }
            for (int i = 0; i < count; i++)
                first[(size_t)i * step] = row[i];
        }
    }
    free(row);
}

// Noise, like grain, clouds or marble. All browsers make the same one out of the same numbers.
#define GRID 256
static uint8_t lattice[2 * GRID + 2];
static float slopes[2 * GRID + 2][4][2];

static long next_random(long seed) {
    const long result = 16807 * (seed % 127773) - 2836 * (seed / 127773);
    return result <= 0 ? result + 2147483647 : result;
}

static void start_noise(long seed) {
    static float own[4][GRID][2];
    seed = seed <= 0 ? -(seed % 2147483646) + 1 : seed > 2147483646 ? 2147483646 : seed;
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < GRID; i++) {
            float *s = own[k][i];
            lattice[i] = i;
            for (int j = 0; j < 2; j++)
                s[j] = (float)((seed = next_random(seed)) % (2 * GRID) - GRID) / GRID;
            const float length = sqrtf(s[0] * s[0] + s[1] * s[1]);
            s[0] /= length, s[1] /= length;
        }
    for (int i = GRID - 1; i > 0; i--) {
        const int other = (seed = next_random(seed)) % GRID, before = lattice[i];
        lattice[i] = lattice[other];
        lattice[other] = before;
    }
    for (int i = 0; i < 2 * GRID + 2; i++) {
        lattice[i] = lattice[i % GRID];
        for (int k = 0; k < 4; k++)
            memcpy(slopes[i][k], own[k][i % GRID], sizeof own[k][0]);
    }
}

static void add_noise(float x, float y, float strength, int is_smooth, float all[4]) {
    const float fx = floorf(x), fy = floorf(y), rx = x - fx, ry = y - fy, sx = rx * rx * (3 - 2 * rx), sy = ry * ry * (3 - 2 * ry);
    const int x0 = (int)fx & 255, y0 = (int)fy & 255, x1 = (x0 + 1) & 255, y1 = (y0 + 1) & 255;
    const int i = lattice[x0], j = lattice[x1];
    const float (*a)[2] = slopes[lattice[i + y0]], (*b)[2] = slopes[lattice[j + y0]], (*c)[2] = slopes[lattice[i + y1]], (*d)[2] = slopes[lattice[j + y1]];
    for (int k = 0; k < 4; k++) {
        const float u = rx * a[k][0] + ry * a[k][1], v = (rx - 1) * b[k][0] + ry * b[k][1], top = u + sx * (v - u);
        const float s = rx * c[k][0] + (ry - 1) * c[k][1], t = (rx - 1) * d[k][0] + (ry - 1) * d[k][1], low = s + sx * (t - s), noise = top + sy * (low - top);
        all[k] += (is_smooth ? noise : fabsf(noise)) * strength;
    }
}

static struct { float key[14]; uint32_t *dots; } noise;  // the last one, because it takes long, and pages often have it over everything

void filters_forget(void) {
    free(noise.dots);
    memset(&noise, 0, sizeof noise);
}

static uint32_t *noise_dots(const struct chain *c, const struct node *step, struct dots where) {
    const size_t count = dots_in(c->at);
    float often[2] = { 0 }, layers = 1, seed = 0;
    if (svg_numbers(step, W_basefrequency, often, 2) == 1)
        often[1] = often[0];
    svg_numbers(step, W_numoctaves, &layers, 1);
    svg_numbers(step, W_seed, &seed, 1);
    const int is_smooth = is_value(step, W_type, "fractalNoise");
    const struct matrix back = matrix_back(c->m);
    const float left = c->at.x * back.a + c->at.y * back.c + back.e, top = c->at.x * back.b + c->at.y * back.d + back.f;
    const float key[14] = { often[0], often[1], layers, seed, is_smooth, c->at.wide, c->at.high, back.a, back.b, back.c, back.d, left, top, where.wide + 1e4f * where.high };
    uint32_t *dots = room_for(count * sizeof *dots);
    if (noise.dots && !memcmp(key, noise.key, sizeof key)) {
        memcpy(dots, noise.dots, count * sizeof *dots);
        return dots;
    }
    memset(dots, 0, count * sizeof *dots);
    start_noise(seed);
    for (int y = where.y; y < where.y + where.high; y++) {
        for (int x = where.x; x < where.x + where.wide; x++) {
            const float px = x * back.a + y * back.c + back.e, py = x * back.b + y * back.d + back.f;
            float all[4] = { 0 }, strength = 1, bigger = 1;
            for (int i = 0; i < min2(layers, 9); i++, strength /= 2, bigger *= 2)
                add_noise(px * often[0] * bigger, py * often[1] * bigger, strength, is_smooth, all);
            for (int k = 0; is_smooth && k < 4; k++)
                all[k] = (all[k] + 1) / 2;
            dots[(size_t)(y - c->at.y) * c->at.wide + x - c->at.x] = put_together(all);
        }
        page_steps(where.wide * 10);
    }
    filters_forget();
    memcpy(noise.key, key, sizeof key);
    noise.dots = memcpy(room_for(count * sizeof *dots), dots, count * sizeof *dots);
    return dots;
}

static int channel_of(const struct node *step, word name) {
    const char *own = node_value(step, name), *all = "RGBA", *place = own && *own ? strchr(all, *own) : NULL;
    return place ? (int)(place - all) : 3;
}

static uint32_t *displaced(uint32_t *a, uint32_t *map, const struct chain *c, const struct node *step) {
    uint32_t *new = room_for(dots_in(c->at) * sizeof *new);
    const int by_x = channel_of(step, W_xchannelselector), by_y = channel_of(step, W_ychannelselector), wide = c->at.wide, high = c->at.high;
    float scale = 0, p[4];
    svg_numbers(step, W_scale, &scale, 1);
    for (int y = 0; y < high; y++)
        for (int x = 0; x < wide; x++) {
            take_apart(map[(size_t)y * wide + x], p);
            const int from_x = floorf(x + scale * c->by_x * (p[by_x] - 0.5f) + 0.5f), from_y = floorf(y + scale * c->by_y * (p[by_y] - 0.5f) + 0.5f);
            new[(size_t)y * wide + x] = from_x >= 0 && from_y >= 0 && from_x < wide && from_y < high ? a[(size_t)from_y * wide + from_x] : 0;
        }
    free(a);
    free(map);
    return new;
}

static uint32_t *tiled(uint32_t *a, struct dots at, struct dots tile) {
    uint32_t *new = room_for(dots_in(at) * sizeof *new);
    memset(new, 0, dots_in(at) * sizeof *new);
    for (int y = 0; y < at.high && tile.wide > 0 && tile.high > 0; y++)
        for (int x = 0; x < at.wide; x++) {
            const int from_x = ((x + at.x - tile.x) % tile.wide + tile.wide) % tile.wide + tile.x - at.x, from_y = ((y + at.y - tile.y) % tile.high + tile.high) % tile.high + tile.y - at.y;
            if (from_x >= 0 && from_y >= 0 && from_x < at.wide && from_y < at.high)
                new[(size_t)y * at.wide + x] = a[(size_t)from_y * at.wide + from_x];
        }
    free(a);
    return new;
}

static void cut_dots(uint32_t *dots, struct dots at, struct dots where) {
    for (int y = 0; y < at.high; y++)
        for (int x = 0; x < at.wide; x++)
            if (x + at.x < where.x || y + at.y < where.y || x + at.x >= where.x + where.wide || y + at.y >= where.y + where.high)
                dots[(size_t)y * at.wide + x] = 0;
}

static int needs_later(const struct node *step, const char *name) {
    for (const struct node *n = step->after; n && name; n = n->after)
        for (const struct node *part = n; part; part = part == n ? n->first : part->after)
            for (int i = 0; i < 2; i++) {
                const char *own = part->kind == ELEMENT ? node_value(part, i ? W_in2 : W_in) : NULL;
                if (own && !strcmp(own, name))
                    return 1;
            }
    return 0;
}

static float number_of(const struct node *n, word name, float usual) {
    svg_numbers(n, name, &usual, 1);
    return usual;
}

static void run_step(struct chain *c, const struct node *step) {
    const int by_box = is_value(c->filter, W_primitiveunits, "objectBoundingBox"), is_linear = goes_by_light(step);
    const size_t count = dots_in(c->at);
    const struct dots where = dots_both(in_dots(c, area_said(step, c, by_box, region_of(c))), c->region);
    const struct style *s = step->style;
    const uint32_t color = s ? (s->stop_color & 0xffffff) | (uint32_t)((s->stop_color >> 24) * max2(0, min2(1, s->stop_opacity)) + 0.5f) << 24 : 0xff000000;
    const float x = c->by_x * number_of(step, W_dx, step->name == W_fedropshadow ? 2 : 0), y = c->by_y * number_of(step, W_dy, step->name == W_fedropshadow ? 2 : 0);
    struct dots from, other;
    uint32_t *a = NULL;
    float by[2] = { step->name == W_fedropshadow ? 2 : 0 };
    if (svg_numbers(step, step->name == W_femorphology ? W_radius : W_stddeviation, by, 2) < 2)
        by[1] = by[0];
    by[0] *= c->by_x, by[1] *= c->by_y;
    switch (step->name) {
    case W_feflood: {
        uint32_t dot = multiplied(color);
        if (is_linear)
            change_light(&dot, 1, 1);
        a = room_for(count * sizeof *a);
        for (size_t i = 0; i < count; i++)
            a[i] = dot;
        break;
    }
    case W_feturbulence:
        a = noise_dots(c, step, where);
        break;
    case W_feimage:
        a = memset(room_for(count * sizeof *a), 0, count * sizeof *a);
        break;
    case W_femerge:
        a = memset(room_for(count * sizeof *a), 0, count * sizeof *a);
        for (const struct node *n = step->first; n; n = n->after)
            if (n->kind == ELEMENT && n->name == W_femergenode) {
                uint32_t *next = given(c, n, W_in, is_linear, &from);
                compose(next, a, count, NULL);
                free(a);
                a = next;
            }
        break;
    default:
        a = given(c, step, W_in, is_linear, &from);
        if (step->name == W_feoffset) {
            a = moved_dots(a, c->at, roundf(x), roundf(y));
        } else if (step->name == W_fegaussianblur && by[0] >= 0 && by[1] >= 0) {
            blur_dots(a, c->at, by[0], by[1], 0);
        } else if (step->name == W_fedropshadow) {
            struct layer l = { .at = c->at, .dots = a };
            uint32_t dot = color | 0xff000000;
            if (is_linear)
                change_light(&dot, 1, 1);
            drop_shadow(&l, (dot & 0xffffff) | (color & 0xff000000), x, y, by[0], by[1]);
            a = l.dots;
        } else if (step->name == W_fecolormatrix) {
            color_matrix(a, count, step);
        } else if (step->name == W_fecomponenttransfer) {
            change_strengths(a, count, step);
        } else if (step->name == W_femorphology) {
            change_thickness(a, c->at, roundf(by[0]), roundf(by[1]), !is_value(step, W_operator, "dilate"));
        } else if (step->name == W_fetile) {
            a = tiled(a, c->at, from);
        } else if (step->name == W_fecomposite || step->name == W_feblend || step->name == W_fedisplacementmap) {
            uint32_t *b = given(c, step, W_in2, is_linear, &other);
            if (step->name == W_feblend)
                a = blend_dots(a, b, c->at, node_value(step, W_mode));
            else if (step->name == W_fedisplacementmap)
                a = displaced(a, b, c, step);
            else
                compose(a, b, count, step), free(b);
        }
    }
    cut_dots(a, c->at, where);
    int left = 0;
    for (int i = 0; i < c->count; i++)
        if (needs_later(step, c->results[i].name) && left < 23)
            c->results[left++] = c->results[i];
        else
            free(c->results[i].dots);
    c->results[left] = (struct result){ node_value(step, W_result), a, where, is_linear };
    c->count = left + 1;
}

static struct chain chain_of(const struct node *filter, struct area box, struct sight in, struct matrix m) {
    struct chain c = { .filter = filter, .box = box, .in = in, .m = m };
    const int by_box = is_value(filter, W_primitiveunits, "objectBoundingBox");
    c.by_x = sqrtf(m.a * m.a + m.b * m.b) * (by_box ? box.wide : 1);
    c.by_y = sqrtf(m.c * m.c + m.d * m.d) * (by_box ? box.high : 1);
    return c;
}

static const struct node *filter_of(const struct filter *f, const struct node *n) {
    const struct node *from = f->kind == W_url && n ? svg_linked(n, f->address, f->length) : NULL;
    return from && from->name == W_filter && from->space == SVG ? from : NULL;
}

uint64_t filters_what(const struct filter *filters, int count) {
    static uint64_t changes;
    uint64_t what = count;
    for (int i = 0; i < count; i++) {
        const struct filter *f = &filters[i];
        const struct shadow *d = f->shadow;
        what = WHAT(WHAT(what, uint64_t, f->kind, d ? d->color : 0), float, f->amount, d ? d->x : 0, d ? d->y : 0, d ? d->blur : 0);
        if (f->kind == W_url)    // shortcut: something in that drawing could be different now, so this gets painted again each time
            what = WHAT(what, uint64_t, ++changes);
    }
    return what;
}

void filter_layer(struct layer *l, const struct filter *filters, int count, const struct node *n, struct area box, struct sight in, struct matrix m) {
    if (draw_notes && count)
        layer_join(l, filters_what(filters, count));
    for (int i = 0; i < count && !draw_notes; i++) {
        const struct node *filter = filter_of(&filters[i], n);
        use_filter(l, &filters[i], sqrtf(fabsf(m.a * m.d - m.b * m.c)));
        if (!filter)
            continue;
        struct chain c = chain_of(filter, box, in, m);
        c.at = l->at;
        c.region = dots_both(in_dots(&c, region_of(&c)), c.at);
        c.source = l->dots;
        cut_dots(l->dots, c.at, c.region);
        for (const struct node *step = filter->first; step; step = step->after)
            if (step->kind == ELEMENT && !strncmp(word_text(step->name), "fe", 2))
                run_step(&c, step);
        if (!c.count) {              // it makes nothing, so there's nothing to see
            memset(l->dots, 0, dots_in(l->at) * sizeof *l->dots);
            continue;
        }
        for (int k = 0; k < c.count - 1; k++)
            free(c.results[k].dots);
        free(l->dots);
        l->dots = c.results[c.count - 1].dots;
        if (c.results[c.count - 1].is_linear)
            change_light(l->dots, dots_in(l->at), 0);
    }
}

float filters_need(const struct style *s, const struct node *n, struct area box, struct sight in, struct matrix m) {
    const float scale = sqrtf(fabsf(m.a * m.d - m.b * m.c));
    float more = 0;
    for (int i = 0; i < s->filter_count; i++) {
        const struct filter *f = &s->filters[i];
        const struct node *filter = filter_of(f, n);
        const struct shadow *d = f->kind == W_drop_shadow ? f->shadow : NULL;
        more += blur_reach((f->kind == W_blur ? f->amount : d ? d->blur : 0) * scale) + (d ? max2(fabsf(d->x), fabsf(d->y)) * scale : 0);
        const struct chain c = filter ? chain_of(filter, box, in, m) : (struct chain){ 0 };
        for (const struct node *step = filter ? filter->first : NULL; step; step = step->after) {
            static const word names[] = { W_stddeviation, W_dx, W_dy, W_radius, W_scale, 0 };
            for (const word *w = names; step->kind == ELEMENT && *w; w++) {
                const float by = fabsf(number_of(step, *w, 0)) * max2(c.by_x, c.by_y);
                more += *w == W_stddeviation ? blur_reach(by) : by;
            }
        }
    }
    return min2(more, 2000);
}

struct edges filters_reach(const struct style *s, const struct node *n, struct area box, struct sight in, struct matrix m, struct edges ink) {
    const float scale = sqrtf(fabsf(m.a * m.d - m.b * m.c));
    for (int i = 0; i < s->filter_count; i++) {
        const struct filter *f = &s->filters[i];
        const struct node *filter = filter_of(f, n);
        const struct shadow *d = f->kind == W_drop_shadow ? f->shadow : NULL;
        const float blur = (f->kind == W_blur ? f->amount : d ? d->blur : 0) * 3 * scale;
        const float x = d ? d->x * scale : 0, y = d ? d->y * scale : 0;
        ink = (struct edges){ ink.left + min2(0, x - blur), ink.top + min2(0, y - blur), ink.right + max2(0, x + blur), ink.bottom + max2(0, y + blur) };
        if (filter) {
            const struct chain c = chain_of(filter, box, in, m);
            const struct dots r = in_dots(&c, region_of(&c));
            ink = (struct edges){ min2(ink.left, r.x), min2(ink.top, r.y), max2(ink.right, r.x + r.wide), max2(ink.bottom, r.y + r.high) };
        }
    }
    return ink;
}
