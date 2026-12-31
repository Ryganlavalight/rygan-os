// Text in columns, like in a newspaper. First, everything goes below each other, as if there were one very long column. Then that's cut
// into pieces that stand side by side. What goes across all columns parts them into rows.
// shortcut: a table, a flex box, a grid and what's cut off are never parted. That's only visible with very high ones.
#include "layout.h"

struct slice {
    float from, bottom;                    // a column can begin at `from`
    const struct box *box;                 // it's a line of this one, or it goes across all columns
    int line;                              // -1 if it isn't one
    float ended;                           // if a column has to begin with it: where what's before it ends, with the margin
    uint8_t is_new, is_held, is_empty;     // a column has to begin with it. It should stay with what's before it. It can be cut anywhere
    uint8_t is_beside;                     // that's true, and it floats, so the text beside it says where it's cut
};
static LIST(struct slice) slices;
static LIST(float) tops;                   // of the columns in one row
struct strip { float from, high, x, y; int is_across; };  // where it begins in the long one, and where it really is
static LIST(struct strip) columns;
static LIST(struct stretch) rules;         // the lines between them
static const struct box *all;              // the box with the columns

enum { NEW = 1, HELD = 2 };

static int is_whole(const struct box *b) {
    if (b == all)
        return 0;
    if (b->kind != FLOW_BOX || b->style->apart & APART_HEIGHT)
        return 1;
    return b->style->floats != W_none ? cuts_off(b, 1) || (b->node && b->node->name == W_img) : b->own_flow && b->style->display != W_flow_root;
}

static const struct box *in_flow(const struct box *b, int is_back) {
    while (b && is_loose(b))
        b = is_back ? b->before : b->next;
    return b;
}

// Whether a new column should begin before a box or after it, or in no case. The first or last one in it can also say that.
static int wish(const struct box *b, int is_end) {
    int result = 0;
    for (; b; b = is_whole(b) || b->has_lines ? NULL : in_flow(is_end ? b->last : b->first, is_end)) {
        const word way = is_end ? b->style->break_after : b->style->break_before;
        if (way == W_column)
            return NEW;
        result = way == W_avoid || way == W_avoid_column ? HELD : result;
    }
    return result;
}

static void add_slice(struct slice s, int wishes) {
    s.is_new = wishes & NEW;
    s.is_held = !!(wishes & HELD);
    ADD(&slices) = s;
}

static void add_slices(const struct box *b, float y, float from, float ended, int wishes, int is_tight);

static void add_float(const struct box *b, float y, float from, float ended, int wishes, int is_tight) {
    size_t i = slices.count;
    for (add_slices(b, y, from, ended, wishes, is_tight); i < slices.count; i++)
        slices.items[i].is_beside = slices.items[i].is_empty;
}

static void add_floats_in(const struct box *b, float y, float from, float line, float bottom, int *wishes) {  // those that begin in this line
    for (const struct box *c = b->first; c; c = c->next) {
        if (c->kind == INLINE_BOX)
            add_floats_in(c, y, from, line, bottom, wishes);
        else if (c->style->floats != W_none && c->y + 0.02f >= line && c->y + 0.02f < bottom) {
            add_float(c, y + c->y, from, from, *wishes, 0);
            *wishes = slices.items[slices.count - 1].is_empty ? 0 : HELD;
        }
    }
}

// Everything in `b`, which begins at y. A column that begins with it begins at `from`.
static void add_slices(const struct box *b, float y, float from, float ended, int wishes, int is_tight) {
    const size_t before = slices.count;
    const struct box *last = NULL;
    is_tight |= b->style->break_inside == W_avoid || b->style->break_inside == W_avoid_column;
    for (size_t i = 0; b->has_lines && b->lines && !is_whole(b) && i < b->lines->count; i++) {
        const struct line *l = &b->lines->items[i];
        const float bottom = i + 1 < b->lines->count ? l[1].y : INFINITY;
        const size_t had = slices.count;
        int held = i ? is_tight ? HELD : 0 : wishes;
        add_floats_in(b, y, i ? y + l->y : from, i ? l->y : -INFINITY, bottom, &held);
        add_slice((struct slice){ .from = i || slices.count > had ? y + l->y : from, .bottom = y + l->y + l->h, .box = b, .line = i, .ended = ended }, held);
    }
    if (b->has_lines && !is_whole(b) && (!b->lines || !b->lines->count))
        add_floats_in(b, y, from, -INFINITY, INFINITY, &wishes);
    for (const struct box *c = b->has_lines || is_whole(b) ? NULL : b->first; c; c = c->next) {
        if (is_out(c))
            continue;
        const int is_first = slices.count == before;
        const float at = y + c->y, end = last ? y + last->y + last->h + last->margin[BOTTOM] : ended;
        if (c->style->floats != W_none) {
            add_float(c, at, is_first ? from : at, ended, is_first ? wishes : is_tight ? HELD : 0, is_tight);
            continue;
        }
        if (c->goes_across) {
            if (is_first && at > from + 0.02f)  // the border and the padding above it
                add_slice((struct slice){ .from = from, .bottom = at, .line = -1, .ended = ended }, wishes);
            ADD(&slices) = (struct slice){ .from = at, .bottom = at + c->h, .box = c, .line = -1 };
        } else {
            int own = last && !last->goes_across ? wish(last, 1) | wish(c, 0) : wishes;
            own = own & NEW ? NEW : own | (is_tight && last ? HELD : 0);
            add_slices(c, at, own & NEW && last ? at - max2(c->margin[TOP], 0) : is_first ? from : at, end, own, is_tight);
        }
        last = c;
    }
    if (b == all)
        return;
    const float bottom = y + b->h;
    struct slice *end = slices.count > before ? &slices.items[slices.count - 1] : NULL;
    const float inside = bottom - b->border[BOTTOM] - b->padding[BOTTOM];
    if (!end)
        add_slice((struct slice){ .from = from, .bottom = bottom, .line = -1, .ended = ended, .is_empty = !is_whole(b) && !is_tight }, wishes);
    else if (inside > end->bottom + 0.02f && (b->style->height.kind != AUTO || b->has_lines) && !is_tight)  // there's nothing in the rest of it, so it can be cut anywhere
        add_slice((struct slice){ .from = end->bottom, .bottom = bottom, .line = -1, .is_empty = 1 }, 0);
    else if (bottom > end->bottom && end->box && end->box->goes_across)
        add_slice((struct slice){ .from = end->bottom, .bottom = bottom, .line = -1 }, 0);
    else
        end->bottom = max2(end->bottom, bottom);
}

// Slice i doesn't fit in the column that began with `first`. Returns which one is best for beginning the next one, or `first` if none is good.
static size_t next_start(size_t first, size_t i) {
    const struct slice *f = &slices.items[first], *all_of_them = slices.items;
    for (size_t at = i; at > first; at--) {
        const struct slice *s = &all_of_them[at];
        if (s->is_held || s->line <= 0) {
            if (!s->is_held)
                return at;
            continue;
        }
        // So many lines have to stay together at the end of this column, and at the start of the next one.
        const int orphans = s->box->style->orphans, widows = s->box->style->widows, count = s->box->lines->count;
        const int start = f->line > 0 && f->box == s->box ? f->line : 0, here = s->line - start;
        if (here < (start && widows > orphans ? widows : orphans) || (at < i && count - s->line < widows))
            continue;
        const int better = count - widows > start + orphans ? count - widows : start + orphans;
        while (at > first && (all_of_them[at].is_held || all_of_them[at].line > better))
            at--;
        return at;
    }
    return first;
}

// Where the columns of a row begin if they are this high. Returns whether that's enough. `more` is how much higher they have to be
// for anything to change.
static int find_tops(size_t first, size_t end, float from, float bottom, float high, int count, float *more) {
    float top = from, beside = from;       // how far floats go that can be cut anywhere
    size_t start = first;                  // the first slice in this column
    int fits = 1;
    *more = INFINITY;
    tops.count = 0;
    ADD(&tops) = top;
    for (size_t i = first; i < end && tops.count < 5000; i++) {
        const struct slice *s = &slices.items[i];
        page_steps(1);
        if (s->is_beside) {
            beside = max2(beside, s->bottom);
            continue;
        }
        for (; min2(s->from, beside) > top + high + 0.02f && tops.count < 5000; start = i)
            ADD(&tops) = top += high;
        if (s->is_new && i > start) {
            ADD(&tops) = top = s->from;
            start = i;
        }
        if (s->bottom - top <= high + 0.02f)
            continue;
        if (s->is_empty) {
            while (s->bottom - top > high + 0.02f && tops.count < 5000)
                ADD(&tops) = top += high;
            start = i;
            continue;
        }
        *more = min2(*more, s->bottom - top - high);
        size_t at = next_start(start, i);
        if (at == start) {
            fits = 0;
            at = i;
        }
        if (at > start) {
            ADD(&tops) = top = slices.items[at].from;
            start = at;
            i = at - 1;                    // it starts again from there
        }
    }
    while (beside > top + high + 0.02f && tops.count < 5000)
        ADD(&tops) = top += high;
    if ((int)tops.count > count)
        *more = min2(*more, (bottom - tops.items[count]) / count);
    return fits && (int)tops.count <= count;
}

// How high the columns have to be at least. Each part between two breaks that have to be there gets as many of them as it needs most.
static float least_height(size_t first, size_t end, float from, float bottom, int *count) {
    static LIST(struct run { float high; int count; }) runs;
    float top = from, high = 0, tallest = 0;
    runs.count = 0;
    for (size_t i = first; i < end; i++) {
        const struct slice *s = &slices.items[i];
        if (s->is_new && i > first) {
            ADD(&runs) = (struct run){ s->ended - top, 1 };
            top = s->from;
        }
        if (!s->is_empty && i + 1 < end && slices.items[i + 1].from >= s->from)
            tallest = max2(tallest, min2(s->bottom, slices.items[i + 1].from) - s->from);
    }
    ADD(&runs) = (struct run){ bottom - top, 1 };
    for (int left = *count - (int)runs.count; left >= 0; left--) {
        struct run *most = &runs.items[0];
        for (size_t i = 1; i < runs.count; i++)
            if (runs.items[i].high / runs.items[i].count > most->high / most->count)
                most = &runs.items[i];
        high = most->high / most->count;
        most->count++;
    }
    if (*count < (int)runs.count) {
        for (size_t i = 0; i < runs.count; i++)
            high = max2(high, runs.items[i].high);
        *count = runs.count;
    }
    return ceilf(max2(high, tallest) * 64 - 0.01f) / 64;
}

static int known;                          // how many of the columns count. A float stays above what goes across
static int column_of(float y) {
    int column = known - 1;
    while (column > 0 && (columns.items[column].from > y + 0.02f || columns.items[column].is_across))
        column--;
    return column;
}

static void move_one(struct box *c, float at, float dx, float dy);

static void move_floats_in(struct box *b, float y, float dx, float dy) {
    for (struct box *c = b->first; c; c = c->next)
        if (c->kind == INLINE_BOX)
            move_floats_in(c, y, dx, dy);
        else if (c->style->floats != W_none)
            move_one(c, y + c->y, dx, dy);
}

// The box was at `y`, and it's already in its column, which moved it by dx and dy.
static void move_parts(struct box *b, float y, float dx, float dy) {
    if (is_whole(b))
        return;
    if (b->has_lines)
        move_floats_in(b, y, dx, dy);
    for (size_t i = 0; b->has_lines && b->lines && i < b->lines->count; i++) {
        struct line *l = &b->lines->items[i];
        l->column = column_of(y + l->y);
        const struct strip *to = &columns.items[l->column];
        const float x_by = to->x - dx, y_by = to->y - to->from - dy;
        l->y += y_by;
        for (uint32_t k = l->first; k < l->first + l->count; k++) {
            struct piece *p = &b->lines->pieces[k];
            p->x += x_by, p->y += y_by;
            if (p->box->kind != INLINE_BOX && p->box->kind != TEXT_BOX)
                p->box->x += x_by, p->box->y += y_by;
        }
    }
    for (struct box *c = b->has_lines ? NULL : b->first; c; c = c->next)
        move_one(c, y + c->y, dx, dy);
}

static void move_one(struct box *c, float at, float dx, float dy) {  // it was at `at`, and what it's in is already in its column
    const int before = known;
    int first = column_of(at);
    for (size_t k = 0; c->goes_across && k < columns.count; k++)
        if (columns.items[k].is_across && fabsf(columns.items[k].from - at) < 0.02f)
            first = k;
    while (!c->goes_across && columns.items[first].is_across && first + 1 < (int)columns.count)
        first++;
    const struct strip *to = &columns.items[first];
    const float x_by = to->x, y_by = to->y - to->from;
    c->x += x_by - dx, c->y += y_by - dy;
    if (is_out(c) || c->goes_across)
        return;
    if (c->style->floats != W_none)
        for (known = first + 1; known < before && !columns.items[known].is_across; known++)
            ;
    move_parts(c, at, x_by, y_by);
    const int last = column_of(at + c->h - 0.05f);
    known = before;
    if (c->style->floats == W_none && last <= first && !is_whole(c) && first + 1 < (int)columns.count && columns.items[first + 1].is_across)
        c->h = max2(min2(c->h, columns.items[first + 1].from - at), 0);  // without what goes across
    if (last <= first || is_whole(c))
        return;
    c->part_count = 0;
    c->parts = pool_take(&layout_pool, (last - first + 1) * sizeof *c->parts);
    for (int k = first; k <= last; k++) {
        const struct strip *n = &columns.items[k];
        if (n->is_across)
            continue;
        const float from = max2(at, n->from), end = k == last ? at + c->h : min2(n->from + n->high, columns.items[k + 1].is_across ? columns.items[k + 1].from : INFINITY);
        c->parts[c->part_count++] = (struct stretch){ n->x - to->x, n->y - n->from + from - (to->y - to->from + at), max2(end - from, 0) };
    }
    c->h = c->parts[0].h;
}

// What's in the box was already laid out as one column, and it's `inside` high without its floats. Returns how high it is in the end.
float cut_into_columns(struct box *b, float inside, int count, float wide, float gap, float most_h) {
    const float start = b->border[TOP] + b->padding[TOP], left = b->border[LEFT] + b->padding[LEFT];
    const int is_back = b->style->direction == W_rtl, fills = b->style->column_fill == W_auto;
    const float first_x = is_back ? (wide + gap) * (count - 1) : 0, step = is_back ? -(wide + gap) : wide + gap;
    const struct box *last = NULL;         // what went across, if nothing came after it
    float at = 0, from = start, margin = 0;  // where the next row goes, where it begins in the long column, and the last margin of what goes across
    all = b;
    slices.count = columns.count = rules.count = 0;
    add_slices(b, 0, start, start, 0, 0);
    for (size_t i = 0; i < slices.count;) {
        const struct slice *s = &slices.items[i];
        if (s->box && s->box->goes_across) {
            const float next = s->box->margin[TOP];
            at += last && last->parent == s->box->parent ? max2(max2(margin, next), 0) + min2(min2(margin, next), 0) : margin + next;
            last = s->box;
            ADD(&columns) = (struct strip){ s->from, 0, 0, start + at, 1 };
            at += s->bottom - s->from;
            margin = s->box->margin[BOTTOM];
            from = s->bottom;
            i++;
            continue;
        }
        size_t end = i;
        float bottom = from;
        while (end < slices.count && !(slices.items[end].box && slices.items[end].box->goes_across))
            bottom = max2(bottom, slices.items[end++].bottom);
        bottom = max2(bottom, end < slices.count ? slices.items[end].from : start + inside);
        if (bottom - from > 0.02f)
            at += margin, margin = 0, last = NULL;
        const float room = max2(most_h - at, 1);
        int most = count;
        float high = room, more;
        if (fills && end == slices.count) {
            most = 1;
            if (room > 1e8f)
                high = least_height(i, end, from, bottom, &most);
            find_tops(i, end, from, bottom, high, count, &more);
            high = tops.count == 1 ? min2(high, bottom - from) : high;
        } else {
            high = least_height(i, end, from, bottom, &most);
            for (int tries = 0; tries < 1000 && !find_tops(i, end, from, bottom, high, most, &more) && most == count; tries++)
                high += max2(more, 1 / 64.0f);  // the lowest height that's enough for everything
            high = min2(high, room);
            find_tops(i, end, from, bottom, high, most, &more);
        }
        for (size_t k = 0; k < tops.count; k++) {
            ADD(&columns) = (struct strip){ tops.items[k], high, first_x + k * step, start + at, 0 };
            if (k)
                ADD(&rules) = (struct stretch){ left + first_x + k * step + (is_back ? wide + gap / 2 : -gap / 2), start + at, end < slices.count ? high : -1 };
        }
        at += high;
        i = end;
    }
    known = columns.count;
    if (columns.count) {
        const struct strip *to = &columns.items[column_of(b->base)], *last = &columns.items[column_of(b->last_base)];
        b->base = b->base == NOTHING ? NOTHING : b->base + to->y - to->from;
        b->last_base = b->last_base == NOTHING ? NOTHING : b->last_base + last->y - last->from;
        move_parts(b, 0, 0, 0);
    }
    if (b->style->column_rule_width > 0 && rules.count) {
        b->rule_count = rules.count;
        b->rules = pool_take(&layout_pool, rules.count * sizeof *b->rules);
        memcpy(b->rules, rules.items, rules.count * sizeof *b->rules);
    }
    return at + margin;
}
