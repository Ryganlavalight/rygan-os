// Text in columns, like in a newspaper. First, everything goes below each other. Then that's cut into pieces that stand side by side.
// shortcut: a table, a flex box or a grid is never cut, and nothing goes over all columns. That's only visible with very high ones.
#include "layout.h"

struct slice {                             // this can't be cut
    float from, bottom;                    // a column can begin at `from`
    const struct lines *lines;             // it's a line of these, or the first two
    size_t line;
};
static LIST(struct slice) slices;
static LIST(float) tops;                   // of the columns
static const struct box *all;              // the box with the columns
static float step, column_high, top_of_all;

static int is_whole(const struct box *b) {
    return b != all && (b->kind != FLOW_BOX || b->own_flow || b->style->break_inside == W_avoid || b->style->break_inside == W_avoid_column);
}

static void add_slices(const struct box *b, float y, float from) {
    const size_t before = slices.count;
    if (b->has_lines && b->lines && !is_whole(b)) {
        const size_t count = b->lines->count;
        for (size_t i = 0; i < count; i++) {
            const struct line *l = &b->lines->items[i];
            if (i != 1)                    // the first two lines stay together
                ADD(&slices) = (struct slice){ i ? y + l->y : from, 0, b->lines, i };
            slices.items[slices.count - 1].bottom = y + l->y + l->h;
        }
    }
    for (const struct box *c = b->has_lines || is_whole(b) ? NULL : b->first; c; c = c->next)
        if (!is_out(c) && c->style->floats == W_none && (c->h || c->first))
            add_slices(c, y + c->y, slices.count > before ? y + c->y : from);
    if (slices.count == before)
        ADD(&slices) = (struct slice){ from, 0, NULL, 0 };
    if (b != all)
        slices.items[slices.count - 1].bottom = max2(slices.items[slices.count - 1].bottom, y + b->h);
}

// Returns whether columns that are this high are enough. `more` is how much higher they have to be for anything to change.
static int find_tops(float high, int count, float *more) {
    float top = top_of_all;
    size_t first = 0;                      // slice in this column
    int fits = 1;
    *more = INFINITY;
    tops.count = 0;
    ADD(&tops) = top;
    for (size_t i = 0; i < slices.count; i++) {
        const struct slice *s = &slices.items[i];
        if (s->bottom - top <= high + 0.02f)
            continue;
        *more = min2(*more, s->bottom - top - high);
        if (s->from > top + 0.02f) {
            const size_t before = slices.items[first].lines == s->lines ? slices.items[first].line : 0;
            if (s->lines && s->line >= before + 3 && s->line == s->lines->count - 1)  // the last two lines stay together, too, if that works
                s--;
            first = s - slices.items;
            ADD(&tops) = top = s->from;
            if (s->bottom - top <= high + 0.02f)
                continue;
            *more = min2(*more, s->bottom - top - high);
        }
        fits = 0;
    }
    return fits && (int)tops.count <= count;
}

static int column_of(float y) {
    int column = tops.count - 1;
    while (column && tops.items[column] > y + 0.02f)
        column--;
    return column;
}

// The box was at `y`, and it's already in its column, which moved it by dx and dy.
static void move_parts(struct box *b, float y, float dx, float dy) {
    if (is_whole(b))
        return;
    for (size_t i = 0; b->has_lines && b->lines && i < b->lines->count; i++) {
        struct line *l = &b->lines->items[i];
        const int column = column_of(y + l->y);
        const float x_by = column * step - dx, y_by = top_of_all - tops.items[column] - dy;
        l->column = column;
        l->y += y_by;
        for (uint32_t k = l->first; k < l->first + l->count; k++) {
            struct piece *p = &b->lines->pieces[k];
            p->x += x_by, p->y += y_by;
            if (p->box->kind != INLINE_BOX && p->box->kind != TEXT_BOX)
                p->box->x += x_by, p->box->y += y_by;
        }
    }
    for (struct box *c = b->has_lines ? NULL : b->first; c; c = c->next) {
        const float at = y + c->y;
        const int column = column_of(at);
        const float x_by = column * step, y_by = top_of_all - tops.items[column];
        c->x += x_by - dx, c->y += y_by - dy;
        if (is_out(c))
            continue;
        move_parts(c, at, x_by, y_by);
        const int last = column_of(at + c->h - 0.05f);
        if (last <= column || is_whole(c))
            continue;
        c->part_count = last - column + 1;
        c->parts = pool_take(&layout_pool, c->part_count * sizeof *c->parts);
        for (int k = column; k <= last; k++) {
            const float from = max2(at, tops.items[k]), to = k == last ? at + c->h : tops.items[k] + column_high;
            c->parts[k - column] = (struct stretch){ (k - column) * step, from - tops.items[k] - (at - tops.items[column]), max2(to - from, 0) };
        }
        c->h = c->parts[0].h;
    }
}

// What's in the box was already laid out, with the width of one column, and it's `inside` high. Returns how high it is in the end.
float cut_into_columns(struct box *b, float inside, int count, float width_and_gap, float most_h) {
    float more;
    all = b;
    top_of_all = b->border[TOP] + b->padding[TOP];
    step = width_and_gap;
    slices.count = 0;
    add_slices(b, 0, top_of_all);
    column_high = inside / count;
    for (int tries = 0; tries < 1000 && !find_tops(column_high, count, &more); tries++)
        column_high += max2(more, 1 / 64.0f);  // the lowest height that's enough for everything
    column_high = min2(column_high, most_h);
    find_tops(column_high, count, &more);
    move_parts(b, 0, 0, 0);
    return column_high;
}
