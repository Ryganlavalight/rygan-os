// "clip-path": only what's inside of a shape can be seen.
#include "paint.h"

static const word cut_boxes[] = { W_border_box, W_padding_box, W_content_box, W_margin_box, W_fill_box, W_stroke_box, W_view_box, 0 };

word cut_box(struct tokens t) {
    word box;
    for (; t.at < t.end; t.at += t.at->kind == FUNCTION ? t.at->length + 2 : 1)
        if (read_word(&t, cut_boxes, &box))
            return box;
    return W_border_box;
}

const struct token *cut_link(struct tokens t) {
    const struct token *link = t.at < t.end && t.at->kind == FUNCTION && t.at->name == W_url ? t.at + 1 : t.at;
    return link < t.end && (link->kind == ADDRESS || (link > t.at && link->kind == STRING)) ? link : NULL;
}

// A box, maybe with "round 5px" for its corners.
static int cut_round(struct tokens *t, const struct context *c, struct area whole, struct area area, struct shape *shape) {
    struct length corners[8];
    float radii[8] = { 0 };
    if (t->at < t->end && t->at->name == W_round) {
        t->at++;
        if (!read_radii(t, c, corners))
            return 0;
        for (int i = 0; i < 8; i++)
            radii[i] = max2(0, length_of(corners[i], i % 2 ? whole.high : whole.wide));
        fit_radii(radii, area);
    }
    shape_round(shape, area, radii);
    return 1;
}

static int cut_oval(struct tokens *t, const struct context *c, int is_circle, struct area a, struct shape *shape) {
    static const word sides[] = { W_closest_side, W_farthest_side, 0 };
    struct { struct length given; word side; } r[2] = { { .side = W_closest_side }, { .side = W_closest_side } };
    struct position middle = { { .part = 0.5f }, { .part = 0.5f } };
    int count = 0;
    while (count < 2 - is_circle && (read_length(t, c, NOT_NEGATIVE, &r[count].given) ? r[count].side = 0, 1 : read_word(t, sides, &r[count].side)))
        count++;
    if (!is_circle && count == 1)
        return 0;
    if (t->at < t->end && t->at->name == W_at && (t->at++, !read_position(t, c, &middle)))
        return 0;
    const float at[2] = { length_of(middle.x, a.wide), length_of(middle.y, a.high) }, size[2] = { a.wide, a.high };
    float near[2], far[2], reach[2];
    for (int i = 0; i < 2; i++)
        near[i] = min2(fabsf(at[i]), fabsf(size[i] - at[i])), far[i] = max2(fabsf(at[i]), fabsf(size[i] - at[i]));
    for (int i = 0; i < 2; i++) {
        const int other = is_circle ? !i : i;
        reach[i] = !r[i].side ? length_of(r[i].given, is_circle ? sqrtf((a.wide * a.wide + a.high * a.high) / 2) : size[i])
                 : r[i].side == W_farthest_side ? max2(far[i], far[other]) : min2(near[i], near[other]);
    }
    shape_oval(shape, a.x + at[0], a.y + at[1], reach[0], reach[is_circle ? 0 : 1]);
    return 1;
}

static void cut_filling(struct tokens *t, enum filling *filling) {  // "evenodd,"
    static const word ways[] = { W_nonzero, W_evenodd, 0 };
    word way = W_nonzero;
    if (read_word(t, ways, &way))
        read_mark(t, ',');
    *filling = way == W_evenodd ? EVEN_ODD : NOT_ZERO;
}

static int cut_one(word name, struct tokens *t, const struct context *c, struct area a, struct shape *shape, enum filling *filling) {
    struct length l[4];
    int count = 0;
    switch (name) {
    case W_polygon:
        cut_filling(t, filling);
        while (t->at < t->end) {
            struct tokens one = css_split(t, ',');
            if (!read_length(&one, c, 0, &l[0]) || !read_length(&one, c, 0, &l[1]) || one.at < one.end)
                return 0;
            (count++ ? shape_line : shape_move)(shape, a.x + length_of(l[0], a.wide), a.y + length_of(l[1], a.high));
        }
        return count > 0;
    case W_path: {
        cut_filling(t, filling);
        if (t->at >= t->end || t->at->kind != STRING)
            return 0;
        svg_path(shape, t->at->text, t->at->length);
        for (size_t i = 0; i < shape->points.count; i++)
            shape->points.items[i].x += a.x, shape->points.items[i].y += a.y;
        t->at++;
        return 1;
    }
    case W_inset:
        while (count < 4 && read_length(t, c, 0, &l[count]))
            count++;
        if (!count)
            return 0;
        for (; count < 4; count++)
            l[count] = l[count == 1 ? 0 : count - 2];
        const float x = length_of(l[LEFT], a.wide), y = length_of(l[TOP], a.high);
        return cut_round(t, c, a, (struct area){ a.x + x, a.y + y, max2(0, a.wide - x - length_of(l[RIGHT], a.wide)), max2(0, a.high - y - length_of(l[BOTTOM], a.high)) }, shape);
    case W_rect: case W_xywh: {
        while (count < 4 && read_length(t, c, name == W_rect ? CAN_AUTO : count > 1 ? NOT_NEGATIVE : 0, &l[count]))
            count++;
        if (count < 4)
            return 0;
        float v[4];
        for (int i = 0; i < 4; i++) {
            const float whole = i % 2 == (name == W_xywh) ? a.high : a.wide;
            v[i] = l[i].kind != AUTO ? length_of(l[i], whole) : i == RIGHT || i == BOTTOM ? whole : 0;
        }
        const struct area area = name == W_xywh ? (struct area){ a.x + v[0], a.y + v[1], v[2], v[3] }
                                                : (struct area){ a.x + v[LEFT], a.y + v[TOP], max2(0, v[RIGHT] - v[LEFT]), max2(0, v[BOTTOM] - v[TOP]) };
        return cut_round(t, c, a, area, shape);
    }
    case W_circle: case W_ellipse:
        return cut_oval(t, c, name == W_circle, a, shape);
    }
    return 0;  // shortcut: shape() and round corners of a polygon aren't known, add them once websites use them
}

int cut_shape(struct tokens t, const struct context *c, struct area area, const float radii[8], struct shape *shape, enum filling *filling) {
    int has_shape = 0, has_box = 0;
    word box;
    *filling = SIMPLE;
    while (t.at < t.end) {
        if (!has_box && read_word(&t, cut_boxes, &box)) {
            has_box = 1;
            continue;
        }
        if (has_shape || t.at->kind != FUNCTION)
            return 0;
        const word name = t.at->name;
        struct tokens in = { t.at + 1, t.at + 1 + t.at->length };
        t.at = in.end + 1;
        has_shape = 1;
        if (!cut_one(name, &in, c, area, shape, filling) || in.at < in.end)
            return 0;
    }
    if (!has_shape)
        shape_round(shape, area, radii);
    return has_shape || has_box;
}
