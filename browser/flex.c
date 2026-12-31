// Flex boxes: their items stand next to each other, or above each other, and share the space that's left.
// The names go by that direction: "main" is along the items, and "cross" is the other one.
#include "layout.h"

struct item {
    struct box *box;
    float base, main, cross;     // with borders. The base is how big it would like to be
    float least, most;           // limits for the main size
    float place, cross_place;
    float up;                    // how far the letters of its first line are below its top margin
    int is_done, is_stretched;
};
struct row { int first, count; float cross, up; };  // items, if they need more than one row

static word align_of(const struct box *b, const struct box *item) {
    const word way = item->style->align_self == W_auto ? b->style->align_items : item->style->align_self;
    return way == W_normal || way == W_auto ? W_stretch : way;
}

int is_safe(const struct box *b, const struct box *c, int is_down) {
    const word own = is_down ? c->style->align_self : c->style->justify_self;
    return (own == W_auto ? b->style->safe & SAFE_ITEMS << is_down : c->style->safe & SAFE_SELF << is_down) != 0;
}

static int is_upright(const struct box *b) {
    return b->style->flex_direction == W_column || b->style->flex_direction == W_column_reverse;
}

static float main_margins(const struct box *item, int upright_) {
    return upright_ ? item->margin[TOP] + item->margin[BOTTOM] : item->margin[LEFT] + item->margin[RIGHT];
}

static float cross_margins(const struct box *item, int upright_) {
    return main_margins(item, !upright_);
}

static int has_auto_margin(const struct box *item, int upright_) {  // in this direction
    const struct length *m = item->style->margin;
    return upright_ ? m[TOP].kind == AUTO || m[BOTTOM].kind == AUTO : m[LEFT].kind == AUTO || m[RIGHT].kind == AUTO;
}

static void find_items(struct box *b) {
    int count = 0;
    if (b->items)
        return;
    for (struct box *c = b->first; c; c = c->next)
        count += !is_out(c);
    b->items = pool_take(&layout_pool, (count + 1) * sizeof *b->items);
    for (struct box *c = b->first; c; c = c->next)
        if (!is_out(c))
            b->items[b->item_count++] = (struct item){ .box = c };
}

float gap_of(struct length gap, float whole) {
    const float size = gap.kind == AUTO ? 0 : length_of(gap, whole == NOTHING ? 0 : whole);
    return max2(size, 0);
}

// An item of a row that's stretched over a height that's known has that height before anything is in it.
static void note_height(const struct box *b, struct box *c, float h) {
    const int is_stretched = !is_upright(b) && b->style->flex_wrap == W_nowrap && h != NOTHING && align_of(b, c) == W_stretch && c->style->height.kind == AUTO
                             && !has_auto_margin(c, 1);
    c->given = is_stretched ? limited_height(c, max2(h - cross_margins(c, 0), upright(c)), h) : 0;
}

// How wide an item is in a column.
static float cross_width(const struct box *b, struct box *c, float w, float h, int may_stretch) {
    const struct style *s = c->style;
    float wide = chosen_width(c, s->width, w), high;
    if (wide == NOTHING && may_stretch && align_of(b, c) == W_stretch && !has_auto_margin(c, 0))
        wide = max2(w - main_margins(c, 0), across(c));
    if (wide != NOTHING)
        return limited_width(c, wide, w);
    if (c->kind != REPLACED_BOX)
        return loose_width(c, w, h);
    replaced_size(c, w, h, &wide, &high);
    return wide;
}

// How big a picture would like to be in one direction if nobody said anything about that. It goes by its other side, if that's known.
static float picture_size(struct box *c, int column, float cross, float w, float h) {
    const struct style *const s = c->style;
    struct style silent = *s;
    float wide, high;
    *(column ? &silent.height : &silent.width) = *(column ? &silent.min_height : &silent.min_width) = (struct length){ .kind = AUTO };
    *(column ? &silent.max_height : &silent.max_width) = (struct length){ .kind = NONE };
    if (cross != NOTHING)
        *(column ? &silent.width : &silent.height) = (struct length){ .px = max2(cross - (s->box_sizing == W_border_box ? 0 : column ? across(c) : upright(c)), 0) };
    c->style = &silent;
    replaced_size(c, w, h, &wide, &high);
    c->style = s;
    return column ? high : wide;
}

// How high an item is in a column, before anything says more about that.
static float natural_size(const struct box *b, struct item *i, float w, float h, int single) {
    struct box *c = i->box;
    const int is_picture = c->kind == REPLACED_BOX;
    const int is_known = chosen_width(c, c->style->width, w) != NOTHING || (single && align_of(b, c) == W_stretch && !has_auto_margin(c, 0));
    i->cross = cross_width(b, c, w, h, single);
    return is_picture ? picture_size(c, 1, is_known ? i->cross : NOTHING, w, h) : content_height(c, i->cross, w, h);
}

static struct length basis_of(const struct box *c, int column) {
    const struct style *s = c->style;
    return s->basis.kind != AUTO ? s->basis : column ? s->height : s->width;
}

// How big an item would like to be, and how small or big it can get.
static void set_base(const struct box *b, struct item *i, float w, float h, int single) {
    struct box *c = i->box;
    const struct style *s = c->style;
    const int column = is_upright(b), clips = is_scroller(c);
    const struct length size = basis_of(c, column);
    float inside = NOTHING, chosen;
    i->is_done = 0;
    if (column) {
        i->base = chosen_height(c, size, h);
        i->least = chosen_height(c, s->min_height, h);
        i->most = chosen_height(c, s->max_height, h);
        chosen = chosen_height(c, s->height, h);
        if (i->base == NOTHING && size.kind != STRETCH) {
            i->base = inside = natural_size(b, i, w, h, single);
            if (ratio_of(c) && c->kind != REPLACED_BOX)
                i->base = height_by_ratio(c, i->cross);
        }
        if (inside == NOTHING && ((i->least == NOTHING && !clips) || is_by_content(s->min_height) || is_by_content(s->max_height)))
            inside = natural_size(b, i, w, h, single);
        if (inside != NOTHING && ratio_of(c) && c->kind != REPLACED_BOX)
            inside = keep_shape(c, 1, max2(inside, height_by_ratio(c, i->cross)), w, h);
        if (is_by_content(s->max_height))
            i->most = inside;
        if (is_by_content(s->min_height))
            i->least = inside;
        else if (i->least == NOTHING && !clips)
            i->least = min2(chosen == NOTHING ? INFINITY : chosen, inside);
    } else {
        i->base = size.kind == MAX_CONTENT ? NOTHING : chosen_width(c, size, w);
        i->least = chosen_width(c, s->min_width, w);
        i->most = chosen_width(c, s->max_width, w);
        chosen = chosen_width(c, s->width, w);
        const float high = ratio_of(c) ? own_height(c, h) : NOTHING;
        if (c->kind == REPLACED_BOX && (i->base == NOTHING || i->least == NOTHING))
            inside = picture_size(c, 0, high, w, h);
        if (i->base == NOTHING)
            i->base = inside != NOTHING ? inside : high == NOTHING ? keep_shape(c, 0, inside_width(c, 1), w, h) : width_by_ratio(c, high);
        if (i->least == NOTHING && !clips)
            i->least = min2(chosen == NOTHING ? INFINITY : chosen, inside != NOTHING ? inside : keep_shape(c, 0, inside_width(c, 0), w, h));
    }
    const float sides = column ? upright(c) : across(c);
    if (i->least != NOTHING && i->most != NOTHING && (column ? s->min_height : s->min_width).kind == AUTO)
        i->least = min2(i->least, i->most);
    if (c->kind == TABLE_BOX && !column)  // it can't be smaller than what's in it
        i->least = max2(i->least, inside_width(c, 0));
    i->least = max2(i->least, sides);
    i->most = i->most == NOTHING ? INFINITY : max2(i->most, i->least);
    i->base = max2(i->base, sides);
    i->main = min2(max2(i->base, i->least), i->most);
}

// How wide all columns are together, if the items go on in the next one when there's no more room below.
static float columns_width(struct box *b, float widest, float high, float limit) {
    const float gap = gap_of(b->style->row_gap, NOTHING);
    float used = 0, wide = 0, all = 0;
    for (int i = 0, count = 0; i < b->item_count; i++) {
        struct item *t = &b->items[i];
        set_sides(t->box, widest);
        set_base(b, t, widest, high, 0);
        const float size = t->main + main_margins(t->box, 1);
        if (count && used + gap + size > limit + 0.02f) {
            all += wide + gap_of(b->style->column_gap, NOTHING);
            used = wide = count = 0;
        }
        used += size + (count++ ? gap : 0);
        wide = max2(wide, cross_width(b, t->box, widest, high, 0) + main_margins(t->box, 0));
    }
    return all + wide;
}

float flex_width(struct box *b, int most) {
    const int column = is_upright(b), wraps = b->style->flex_wrap != W_nowrap;
    float all = 0, widest = 0;
    const float high = set_high_around(NOTHING);
    set_high_around(high);
    find_items(b);
    for (int i = 0; i < b->item_count; i++) {
        struct item *t = &b->items[i];
        const struct style *s = t->box->style;
        set_sides(t->box, NOTHING);
        note_height(b, t->box, high);
        float w = content_width(t->box, most);
        if (!column && (most || !wraps) && !(s->grow && s->shrink) && (s->basis.kind == FIXED || s->basis.kind == SUM)
            && chosen_width(t->box, s->basis, NOTHING) != NOTHING) {
            set_base(b, t, NOTHING, high, !wraps);
            w = s->grow ? w : min2(w, t->base);
            w = s->shrink ? w : max2(w, t->base);
            w = min2(max2(w, t->least), t->most);
        }
        w += main_margins(t->box, 0);
        all += w;
        widest = max2(widest, w);
    }
    const float limit = column && most && wraps ? high != NOTHING ? high : limited_height(b, 1e9f, NOTHING) - upright(b) : 1e9f;
    if (limit < 1e8f)
        return columns_width(b, widest, high, limit);
    return column || (!most && wraps) ? widest : all + gap_of(b->style->column_gap, NOTHING) * max2(b->item_count - 1, 0);
}

// Lets the items of a row grow or shrink until they fill the room.
static void flex(struct item *items, int count, float room, int column) {
    float used = 0, first_free = room;
    for (int i = 0; i < count; i++)
        used += items[i].main + main_margins(items[i].box, column);
    const int grows = used < room;
    for (int i = 0; i < count; i++) {
        struct item *t = &items[i];
        const struct style *s = t->box->style;
        t->is_done = (grows ? s->grow : s->shrink) == 0 || (grows ? t->base > t->main : t->base < t->main);
        first_free -= (t->is_done ? t->main : t->base) + main_margins(t->box, column);
    }
    for (int round = 0; round <= count; round++) {
        float left = room, factors = 0, weights = 0, over = 0;
        for (int i = 0; i < count; i++) {
            const struct item *t = &items[i];
            left -= (t->is_done ? t->main : t->base) + main_margins(t->box, column);
            if (t->is_done)
                continue;
            factors += grows ? t->box->style->grow : t->box->style->shrink;
            weights += t->box->style->shrink * (t->base - (column ? upright(t->box) : across(t->box)));
        }
        if (factors == 0)
            return;
        if (factors < 1 && fabsf(first_free * factors) < fabsf(left))
            left = first_free * factors;
        for (int i = 0; i < count; i++) {
            struct item *t = &items[i];
            if (t->is_done)
                continue;
            const float inner = t->base - (column ? upright(t->box) : across(t->box));
            const float size = t->base + (grows ? left * t->box->style->grow / factors : weights > 0 ? left * t->box->style->shrink * inner / weights : 0);
            t->main = min2(max2(size, t->least), t->most);
            over += t->main - size;
        }
        for (int i = 0; i < count; i++) {  // those that are at their limit stay there, and the others try again
            struct item *t = &items[i];
            if (!t->is_done)
                t->is_done = fabsf(over) < 0.001f || (over > 0 ? t->main == t->least : t->main == t->most);
        }
    }
}

// Shares free space between things. Returns what comes first, and how much more is between two of them.
float share(word way, float free, int count, float *between) {
    *between = 0;
    switch (way) {
    case W_center:
        return free / 2;
    case W_end: case W_flex_end: case W_right:
        return free;
    case W_space_between:
        *between = count > 1 ? max2(free, 0) / (count - 1) : 0;
        return 0;
    case W_space_around:
        *between = max2(free, 0) / max2(count, 1);
        return *between / 2;
    case W_space_evenly:
        *between = max2(free, 0) / (count + 1);
        return *between;
    default:
        return 0;
    }
}

// "Start" goes by the text, "left" by the page, and "flex-start" by the items.
static word turned(word way, int is_reverse, int is_back, int column) {
    if (way == W_left || way == W_right)
        return column ? is_reverse ? W_flex_end : W_flex_start : (way == W_left) == is_back ? W_flex_end : W_flex_start;
    return !is_reverse ? way : way == W_start ? W_flex_end : way == W_end ? W_flex_start : way;
}

static int is_reverse(const struct box *b) { return b->style->flex_direction == W_row_reverse || b->style->flex_direction == W_column_reverse; }

static int starts_right(const struct box *b) { return is_upright(b) && b->style->direction == W_rtl; }

static int is_turned(const struct box *b) { return (b->style->flex_wrap == W_wrap_reverse) != starts_right(b); }  // the rows start at the bottom or on the right

static void place_row(struct box *b, const struct row *r, float room, float gap, float top, int is_back, int column) {
    struct item *items = &b->items[r->first];
    float used = gap * (r->count - 1), between = 0, at = 0, each = 0;
    int autos = 0;
    for (int i = 0; i < r->count; i++) {
        const struct length *m = items[i].box->style->margin;
        used += items[i].main + main_margins(items[i].box, column);
        autos += (m[column ? TOP : LEFT].kind == AUTO) + (m[column ? BOTTOM : RIGHT].kind == AUTO);
    }
    if (autos)
        each = max2(room - used, 0) / autos;
    else
        at = share(turned(used > room && b->style->safe & SAFE_CONTENT ? W_start : b->style->justify_content, is_reverse(b), is_back, column), room - used, r->count, &between);
    const int first = column ? is_back ? BOTTOM : TOP : is_back ? RIGHT : LEFT, second = column ? is_back ? TOP : BOTTOM : is_back ? LEFT : RIGHT;
    for (int i = 0; i < r->count; i++) {
        struct item *t = &items[i];
        struct box *c = t->box;
        at += c->margin[first] + (c->style->margin[first].kind == AUTO ? each : 0);
        t->place = is_back ? room - at - t->main : at;
        at += t->main + c->margin[second] + (c->style->margin[second].kind == AUTO ? each : 0) + gap + between;
        // Then the other direction.
        const int start = column ? LEFT : TOP, end = column ? RIGHT : BOTTOM, turns = is_turned(b);
        const int auto_start = c->style->margin[start].kind == AUTO, auto_end = c->style->margin[end].kind == AUTO;
        const float free = r->cross - t->cross - cross_margins(c, column);
        float up = 0;
        if (auto_start || auto_end) {
            up = free > 0 && auto_start ? auto_end ? free / 2 : free : 0;
        } else {
            switch (free < 0 && is_safe(b, c, !column) ? W_start : align_of(b, c)) {
            case W_center:
                up = free / 2;
                break;
            case W_end: case W_self_end:
                up = starts_right(b) ? 0 : free;
                break;
            case W_flex_end:
                up = turns ? 0 : free;
                break;
            case W_baseline: case W_first:
                up = !column ? r->up - t->up : turns ? free : 0;
                break;
            case W_start: case W_self_start:
                up = starts_right(b) ? free : 0;
                break;
            default:
                up = turns ? free : 0;
            }
        }
        t->cross_place = top + up + c->margin[start];
    }
}

float layout_flex(struct box *b, float w, float h, float part_h, float least_h, float most_h) {
    const struct style *s = b->style;
    const int column = is_upright(b), wraps = s->flex_wrap != W_nowrap;
    const int is_back = is_reverse(b) != (s->direction == W_rtl && !column);
    const float gap = gap_of(column ? s->row_gap : s->column_gap, column ? h : w), row_gap = gap_of(column ? s->column_gap : s->row_gap, column ? w : h);
    find_items(b);
    const int count = b->item_count;
    struct item *items = b->items;
    const float before = set_high_around(part_h);
    for (int i = 0; i < count; i++) {
        page_steps(10);
        set_sides(items[i].box, w);
        note_height(b, items[i].box, part_h);
        set_base(b, &items[i], w, part_h, !wraps);
    }
    set_high_around(before);

    // Which items are in which row.
    float limit = !column ? w : h != NOTHING ? h : part_h != NOTHING ? min2(part_h, most_h) : most_h;
    struct row one = { 0 }, *rows = &one;
    int row_count = 1;
    if (wraps && count) {
        float used = 0;
        rows = pool_take(&layout_pool, count * sizeof *rows);
        for (int i = 0; i < count; i++) {
            const float size = items[i].main + main_margins(items[i].box, column);
            struct row *r = &rows[row_count - 1];
            if (r->count && used + gap + size > limit + 0.02f) {
                r = &rows[row_count++];
                r->first = i;
                used = 0;
            }
            used += size + (r->count ? gap : 0);
            r->count++;
        }
    } else {
        one.count = count;
    }
    float room = column ? h : w;
    if (column && h == NOTHING) {
        for (int i = 0; i < row_count; i++) {
            float used = gap * max2(rows[i].count - 1, 0);
            for (int j = 0; j < rows[i].count; j++)
                used += items[rows[i].first + j].main + main_margins(items[rows[i].first + j].box, 1);
            room = max2(room, used);
        }
        room = min2(max2(room, least_h), most_h);
    }

    // The sizes of all items, and of the rows.
    float all_rows = row_gap * (row_count - 1);
    const float whole = column ? w : h;  // of all rows together, if that's known
    for (int k = 0; k < row_count; k++) {
        struct row *r = &rows[k];
        float down = -INFINITY;
        flex(&items[r->first], r->count, room - gap * max2(r->count - 1, 0), column);
        for (int i = r->first; i < r->first + r->count; i++) {
            struct item *t = &items[i];
            struct box *c = t->box;
            const word align = align_of(b, c);
            t->is_stretched = align == W_stretch && !has_auto_margin(c, !column) && (column ? c->style->width : c->style->height).kind == AUTO;
            if (column) {
                const int goes_by_height = ratio_of(c) && c->style->width.kind == AUTO && !t->is_stretched;
                t->cross = goes_by_height ? limited_width(c, width_by_ratio(c, t->main), w) : cross_width(b, c, w, part_h, !wraps);
            } else {
                t->main = snap(t->main);
                const float chosen = chosen_height(c, c->style->height, part_h);
                t->cross = chosen != NOTHING ? limited_height(c, chosen, part_h) : row_count == 1 && !wraps && h != NOTHING && t->is_stretched
                           && align != W_baseline ? 0 : natural_height(c, t->main, w, part_h);
                if ((align == W_baseline || align == W_first) && !has_auto_margin(c, 1)) {
                    if (chosen != NOTHING)
                        natural_height(c, t->main, w, part_h);
                    t->up = c->margin[TOP] + (c->base == NOTHING ? t->cross : c->base);
                    r->up = max2(r->up, t->up);
                    down = max2(down, t->cross + cross_margins(c, 0) - t->up);
                    continue;
                }
            }
            r->cross = max2(r->cross, t->cross + cross_margins(c, column));
        }
        r->cross = max2(r->cross, r->up + down);
        if (!wraps && whole != NOTHING)
            r->cross = whole;
        else if (!wraps && !column)
            r->cross = min2(max2(r->cross, least_h), most_h);
        all_rows += r->cross;
    }
    const float high = column ? room : whole != NOTHING ? whole : min2(max2(all_rows, wraps ? least_h : 0), wraps ? max2(most_h, 0) : INFINITY);
    const float content = column ? room : all_rows;
    // The places of the rows, and then those of the items.
    float between = 0, top = 0, stretch = 0;
    const float free = (column ? w : high) - all_rows;
    if (wraps) {
        const word way = free < 0 && s->safe & SAFE_CONTENT << 1 ? W_start : s->align_content;
        if ((way == W_normal || way == W_stretch) && free > 0)
            stretch = free / row_count;
        else
            top = share(turned(way, s->flex_wrap == W_wrap_reverse, 0, 1), free, row_count, &between);
    }
    if (only_sizes()) {
        if (count) {             // the first item gives the box its line, unless another one is on a line itself
            struct item *t = &items[rows[0].first];
            for (int i = rows[0].first; i < rows[0].first + rows[0].count && !column; i++)
                if (align_of(b, items[i].box) == W_baseline) {
                    t = &items[i];
                    break;
                }
            rows[0].cross += stretch;
            if (t->is_stretched)
                t->cross = rows[0].cross - cross_margins(t->box, column);
            place_row(b, &rows[0], room, gap, top, is_back, column);
            natural_height(t->box, column ? snap(t->cross) : t->main, w, part_h);
            b->last_base = b->base = b->border[TOP] + b->padding[TOP] + (column ? t->place + (t->box->base == NOTHING ? t->main : t->box->base)
                                                                                : t->cross_place + (t->box->base == NOTHING ? t->cross : t->box->base));
        }
        return content;
    }
    b->base = NOTHING;
    for (int k = 0; k < row_count; k++) {
        struct row *r = &rows[k];
        r->cross += stretch;
        place_row(b, r, room, gap, top, is_back, column);
        for (int i = r->first; i < r->first + r->count; i++) {
            struct item *t = &items[i];
            struct box *c = t->box;
            const float sides = cross_margins(c, column);
            if (t->is_stretched && column)
                t->cross = limited_width(c, max2(r->cross - sides, across(c)), w);
            else if (t->is_stretched)
                t->cross = limited_height(c, max2(r->cross - sides, upright(c)), part_h);
            if (column)
                layout(c, snap(t->cross), snap(t->main), part_h != NOTHING || ratio_of(c) || chosen_height(c, basis_of(c, 1), part_h) != NOTHING, w, part_h);
            else
                layout(c, t->main, snap(t->cross), t->is_stretched || chosen_height(c, c->style->height, part_h) != NOTHING, w, part_h);
            float cross_at = t->cross_place;
            if (is_turned(b))
                cross_at = (column ? w : high) - (top + r->cross) + (cross_at - top);
            c->x = snap(b->border[LEFT] + b->padding[LEFT] + (column ? cross_at : t->place));
            c->y = snap(b->border[TOP] + b->padding[TOP] + (column ? t->place : cross_at));
            const word align = align_of(b, c);
            if (k == 0 && (b->base == NOTHING || (align == W_baseline && !column)) && (i == r->first || align == W_baseline))
                b->base = c->y + (c->base == NOTHING ? c->h : c->base);
        }
        top += r->cross + row_gap + between;
    }
    b->last_base = b->base;
    for (struct box *c = b->first; c; c = c->next)
        if (is_out(c)) {
            c->x = b->border[LEFT] + b->padding[LEFT];
            c->y = b->border[TOP] + b->padding[TOP];
        }
    return content;
}
