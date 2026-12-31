// Grids: columns and rows with sizes of their own, and items that can go over several of them.
#include "picture.h"

#define MOST_TRACKS 2000
#define MOST_FIELDS 4000000      // of one grid

struct grid_item {
    struct box *box;
    int start[2], span[2];       // for columns and rows. A start of -1 isn't known yet
    int is_late;
    struct box *home;            // the grid that it's in, and its place there. That's another one if a grid shares its tracks with this one
    const struct grid_item *own;
    float more;                  // how much the sides of that grid add to it
    float shift;                 // how much lower it is, so that its letters stand on the same line as those beside it
};
struct track_size {
    struct length least, most;
    float share;                 // like 1fr
    float size, limit, at;
    float line;                  // where the letters of a row stand
    int is_empty;                // it was made by auto-fit, and disappears
};
struct grid {
    struct grid_item *items, *sized[2];  // and those that decide how big the tracks are, with the ones in subgrids
    int count, sized_count[2], repeats[2], chosen[2], before[2], tracks[2];  // tracks that the style asks for, those in front of them, and all together
    struct track_size *sizes[2];
    float gap[2];
    const struct grid *around;   // of a subgrid: the one that has its tracks,
    int from[2], span[2];        // and which ones. The span is 0 if it has its own ones
};
enum { COLUMNS, ROWS };
enum { AS_SMALL, AS_BIG, IN_ROOM };  // how much space there is: as little as possible, as much as needed, or a certain size

static const struct tracks *tracks_of(const struct box *b, int side) {
    const struct tracks *t = side ? b->style->grid_rows : b->style->grid_columns;
    return t && !t->subgrid && t->count ? t : NULL;
}

// How often "repeat(auto-fill, ...)" fits.
static int repeats_of(const struct tracks *t, float room, float gap) {
    float again = 0, others = 0;
    if (!t || !t->again_count || room == NOTHING)
        return 1;
    for (int i = 0; i < t->count; i++) {
        const float most = length_of(t->items[i].most, room), least = length_of(t->items[i].least, room);
        const float size = t->items[i].most.kind == FIXED || t->items[i].most.kind == SUM ? max2(most, least == NOTHING ? 0 : least) : max2(least, 0);
        *(i >= t->again_from && i < t->again_from + t->again_count ? &again : &others) += size + gap;
    }
    const int count = again > 0 ? floorf((room + gap - others + 0.01f) / again) : 1;
    return count < 1 ? 1 : count > MOST_TRACKS / t->again_count ? MOST_TRACKS / t->again_count : count;
}

static int count_tracks(const struct box *b, int side, int repeats) {
    if (b->grid->span[side])
        return b->grid->span[side];
    const struct tracks *t = tracks_of(b, side);
    const struct areas *a = b->style->areas;
    const int count = t ? t->count + (repeats - 1) * t->again_count : 0, others = a ? side ? a->rows : a->columns : 0;
    return count > others ? count : others;
}

static struct track track_at(const struct box *b, int side, int i, int repeats) {  // counted from the first one that the style asks for
    static const struct track automatic = { { .kind = AUTO }, { .kind = AUTO }, 0 };
    const struct tracks *t = tracks_of(b, side), *more = side ? b->style->auto_rows : b->style->auto_columns;
    const int again = t ? t->again_count : 0, all = t ? t->count + (repeats - 1) * again : 0;
    if (i >= 0 && i < all) {
        if (i >= t->again_from + repeats * again)
            i -= (repeats - 1) * again;
        else if (i >= t->again_from && again)
            i = t->again_from + (i - t->again_from) % again;
        return t->items[i];
    }
    if (!more || !more->count)
        return automatic;
    i = i < 0 ? i : i - all;
    return more->items[(i % more->count + more->count) % more->count];
}

// Lines can have names, and so do the areas. An area "menu" also names the lines around it.
static int line_named(const struct box *b, int side, word name, int nth, int at_end, int chosen, int repeats) {
    const struct tracks *t = side ? b->style->grid_rows : b->style->grid_columns;
    const struct areas *a = b->style->areas;
    char text[80];
    if (!nth && a) {
        int first = -1, last = -1;
        for (int i = 0; i < a->columns * a->rows; i++)
            if (a->names[i] == name) {
                const int at = side ? i / a->columns : i % a->columns;
                first = first < 0 || at < first ? at : first;
                last = at > last ? at : last;
            }
        if (first >= 0)
            return at_end ? last + 1 : first;
    }
    const size_t length = word_length(name) < 70 ? word_length(name) : 70;
    memcpy(text, word_text(name), length);
    memcpy(text + length, at_end ? "-end" : "-start", 7 - 2 * at_end);
    const word longer = word_of(text, strlen(text));
    for (int pass = nth != 0; t && pass < 2; pass++) {
        const word wanted = pass ? name : longer;
        const int again = t->again_count, all = t->count + (repeats - 1) * again;
        int found = 0;
        for (int k = 0; k <= all; k++) {
            const int line = nth < 0 ? all - k : k;
            for (int i = 0; i < t->name_count; i++) {
                const int at = t->names[i].line;
                const int is_here = t->names[i].name == wanted && (at < t->again_from || !again ? at == line : at <= t->again_from + again
                                    ? line >= at && line <= at + (repeats - 1) * again && (line - at) % again == 0 : at + (repeats - 1) * again == line);
                if (is_here && ++found >= (nth < 0 ? -nth : nth))
                    return line;
                if (is_here)
                    break;
            }
        }
    }
    return chosen + (nth < 0 ? 0 : 1);
}

static void find_place(const struct box *b, struct grid_item *item, int side, int chosen, int repeats) {
    const struct grid_line *lines = side ? item->box->style->row : item->box->style->column;
    int at[2], known[2];
    for (int i = 0; i < 2; i++) {
        const struct grid_line *l = &lines[i];
        known[i] = !l->span && (l->number || l->name);
        at[i] = l->name ? line_named(b, side, l->name, l->number, i, chosen, repeats) : l->number > 0 ? l->number - 1 : chosen + 1 + l->number;
        at[i] = at[i] > MOST_TRACKS ? MOST_TRACKS : at[i] < -MOST_TRACKS ? -MOST_TRACKS : at[i];
    }
    int span = lines[0].span ? lines[0].span : lines[1].span ? lines[1].span : 1;
    span = span > MOST_TRACKS ? MOST_TRACKS : span;
    if (known[0] && known[1]) {
        span = at[1] > at[0] ? at[1] - at[0] : at[0] > at[1] ? at[0] - at[1] : 1;
        at[0] = at[0] < at[1] ? at[0] : at[1] < at[0] ? at[1] : at[0];
    } else if (known[1]) {
        at[0] = at[1] - span;
    }
    item->span[side] = span;
    item->start[side] = known[0] || known[1] ? at[0] : INT32_MIN;
}

// The fields that are taken. The rows are those of the direction that the items flow in, and there can always be more of them.
struct fields { uint8_t *taken; int columns, rows; };

static int is_free(struct fields *f, int row, int column, int rows, int columns) {
    page_steps(rows * columns);
    if (column + columns > f->columns)
        return 0;
    for (int r = row; r < row + rows && r < f->rows; r++)
        if (memchr(f->taken + (size_t)r * f->columns + column, 1, columns))
            return 0;
    return 1;
}

static void take(struct fields *f, int row, int column, int rows, int columns) {
    if (row + rows > f->rows) {
        const int more = (row + rows) * 2;
        if ((size_t)more * f->columns > MOST_FIELDS)
            page_failed("This page is too complicated for RYGAN.");
        uint8_t *bigger = pool_take(&layout_pool, (size_t)more * f->columns);
        if (f->rows)
            memcpy(bigger, f->taken, (size_t)f->rows * f->columns);
        f->taken = bigger;
        f->rows = more;
    }
    for (int r = row; r < row + rows; r++)
        memset(f->taken + (size_t)r * f->columns + column, 1, columns);
}

static void place_items(struct box *b, const int *repeats) {
    struct grid *g = b->grid;
    const int flows = b->style->auto_flow == W_column ? ROWS : COLUMNS, other = !flows, dense = b->style->dense;
    int end[2];
    for (int side = 0; side < 2; side++) {
        g->chosen[side] = count_tracks(b, side, repeats[side]);
        g->before[side] = 0;
        for (int i = 0; i < g->count; i++) {
            find_place(b, &g->items[i], side, g->chosen[side], repeats[side]);
            const int start = g->items[i].start[side];
            if (start != INT32_MIN && -start > g->before[side])
                g->before[side] = -start;
        }
        end[side] = g->chosen[side] + g->before[side];
    }
    int extra = 0;
    for (int i = 0; i < g->count; i++) {
        struct grid_item *t = &g->items[i];
        for (int side = 0; side < 2; side++) {
            t->start[side] = t->start[side] == INT32_MIN ? -1 : t->start[side] + g->before[side];
            const int last = (t->start[side] < 0 ? 0 : t->start[side]) + t->span[side];
            end[side] = side == flows && last > end[side] ? last : end[side];
        }
        extra += t->start[flows] < 0 && t->start[other] >= 0 ? t->span[flows] : 0;
    }
    int across_ = end[flows] ? end[flows] : 1;
    struct fields f = { .columns = across_ + (extra < MOST_TRACKS ? extra : MOST_TRACKS) };
    for (int i = 0; i < g->count; i++) {
        const struct grid_item *t = &g->items[i];
        if (t->start[0] >= 0 && t->start[1] >= 0)
            take(&f, t->start[other], t->start[flows], t->span[other], t->span[flows]);
    }
    for (int i = 0; i < g->count; i++) {  // those that know their row, but not their column
        struct grid_item *t = &g->items[i];
        if (t->start[other] < 0 || t->start[flows] >= 0)
            continue;
        int at = 0;
        for (int k = 0; k < i && !dense; k++)
            if (g->items[k].start[other] == t->start[other] && g->items[k].start[flows] >= 0 && g->items[k].is_late)
                at = g->items[k].start[flows] + g->items[k].span[flows];
        while (at + t->span[flows] < f.columns && !is_free(&f, t->start[other], at, t->span[other], t->span[flows]))
            at++;
        t->start[flows] = at;
        t->is_late = 1;
        take(&f, t->start[other], at, t->span[other], at + t->span[flows] > f.columns ? f.columns - at : t->span[flows]);
        across_ = at + t->span[flows] > across_ ? at + t->span[flows] : across_;
    }
    int row = 0, column = 0;
    for (int i = 0; i < g->count; i++) {
        struct grid_item *t = &g->items[i];
        if (t->start[other] >= 0)
            continue;
        if (dense)
            row = column = 0;
        if (t->start[flows] >= 0) {
            row += t->start[flows] < column;
            column = t->start[flows];
            while (!is_free(&f, row, column, t->span[other], t->span[flows]))
                row++;
        } else {
            while (column + t->span[flows] > across_ || !is_free(&f, row, column, t->span[other], t->span[flows])) {
                column++;
                if (column + t->span[flows] > across_)
                    column = 0, row++;
            }
            t->start[flows] = column;
        }
        t->start[other] = row;
        take(&f, row, column, t->span[other], t->span[flows]);
        if (row > MOST_TRACKS * 10)
            page_failed("This page is too complicated for RYGAN.");
    }
    for (int side = 0; side < 2; side++) {
        g->tracks[side] = side == flows ? across_ : g->chosen[side] + g->before[side];
        for (int i = 0; i < g->count; i++) {
            const int last = g->items[i].start[side] + g->items[i].span[side];
            g->tracks[side] = last > g->tracks[side] ? last : g->tracks[side];
        }
        if (side == flows && !g->count)
            g->tracks[side] = g->chosen[side];
        g->sizes[side] = pool_take(&layout_pool, (g->tracks[side] + 1) * sizeof *g->sizes[side]);
        for (int i = 0; i < g->tracks[side]; i++) {
            const struct track t = track_at(b, side, i - g->before[side], repeats[side]);
            g->sizes[side][i] = (struct track_size){ .least = t.least, .most = t.most, .share = t.share };
        }
        const struct tracks *t = tracks_of(b, side);
        for (int i = 0; t && t->again_fit && i < repeats[side] * t->again_count; i++) {
            const int at = g->before[side] + t->again_from + i;
            int is_used = 0;
            for (int k = 0; k < g->count; k++)
                is_used |= g->items[k].start[side] <= at && at < g->items[k].start[side] + g->items[k].span[side];
            g->sizes[side][at].is_empty = !is_used;
            g->sizes[side][at].share *= is_used;
        }
    }
    g->repeats[0] = repeats[0], g->repeats[1] = repeats[1];
}

static void find_items(struct box *b) {
    struct grid *g = b->grid = pool_take(&layout_pool, sizeof *g);
    int count = 0;
    for (struct box *c = b->first; c; c = c->next)
        count += !is_out(c);
    g->items = pool_take(&layout_pool, (count + 1) * sizeof *g->items);
    for (struct box *c = b->first; c; c = c->next)
        if (!is_out(c))
            g->items[g->count++] = (struct grid_item){ .box = c, .home = b };
}

static int is_subgrid(const struct box *c, int side) {
    const struct tracks *t = side ? c->style->grid_rows : c->style->grid_columns;
    return c->kind == GRID_BOX && t && t->subgrid;
}

static struct grid *grid_of(struct box *b, float w, float h);

// What's in a subgrid counts for the tracks of the grid around it.
static void find_sized(struct box *b, int side) {
    struct grid *g = b->grid;
    int count = 0;
    for (int i = 0; i < g->count; i++) {
        struct grid_item *t = &g->items[i];
        t->own = t;
        count++;
        if (!is_subgrid(t->box, side))
            continue;
        if (!t->box->grid)
            find_items(t->box);
        struct grid *sub = t->box->grid;
        sub->around = g;
        sub->from[side] = t->start[side];
        sub->span[side] = t->span[side];
        sub->repeats[0] = 0;     // so that its items get their places again
        t->box->known.is_set = t->box->natural.is_set = 0;
        count += grid_of(t->box, NOTHING, NOTHING)->sized_count[side];
    }
    g->sized[side] = pool_take(&layout_pool, (count + 1) * sizeof *g->sized[side]);
    g->sized_count[side] = 0;
    for (int i = 0; i < g->count; i++) {
        const struct grid_item *t = &g->items[i];
        const struct grid *sub = t->box->grid;
        if (!is_subgrid(t->box, side)) {
            g->sized[side][g->sized_count[side]++] = *t;
            continue;
        }
        const int start = side ? TOP : LEFT, end = side ? BOTTOM : RIGHT;
        const struct box *c = t->box;
        const float gap = (sub->gap[side] - g->gap[side]) / 2;
        set_sides(t->box, NOTHING);
        for (int k = 0; k < sub->sized_count[side]; k++) {
            struct grid_item in = sub->sized[side][k];
            if (in.start[side] + in.span[side] > t->span[side])
                continue;
            in.more += in.start[side] ? gap : c->margin[start] + c->border[start] + c->padding[start];
            in.more += in.start[side] + in.span[side] < t->span[side] ? gap : c->margin[end] + c->border[end] + c->padding[end];
            in.start[side] += t->start[side];
            g->sized[side][g->sized_count[side]++] = in;
        }
    }
}

static struct grid *grid_of(struct box *b, float w, float h) {
    const struct length gaps[2] = { b->style->column_gap, b->style->row_gap };
    if (!b->grid)
        find_items(b);
    for (int side = 0; side < 2; side++)
        b->grid->gap[side] = b->grid->span[side] && gaps[side].kind == AUTO ? b->grid->around->gap[side] : gap_of(gaps[side], side ? h : w);
    const int repeats[2] = { repeats_of(tracks_of(b, 0), w, gap_of(b->style->column_gap, w)), repeats_of(tracks_of(b, 1), h, gap_of(b->style->row_gap, h)) };
    if (b->grid->repeats[0] != repeats[0] || b->grid->repeats[1] != repeats[1]) {
        for (int i = 0; i < b->grid->count; i++)
            b->grid->items[i].is_late = 0;
        place_items(b, repeats);
        find_sized(b, COLUMNS);
        find_sized(b, ROWS);
    }
    return b->grid;
}

// How big an item is in its field.
word align_in(const struct box *b, const struct box *c, int side) {
    const word own = side ? c->style->align_self : c->style->justify_self;
    return own == W_auto ? side ? b->style->align_items : b->style->justify_items : own;
}

static int fills(const struct box *b, const struct box *c, int side) {
    const struct length *m = c->style->margin;
    const word way = align_in(b, c, side);
    if (side ? m[TOP].kind == AUTO || m[BOTTOM].kind == AUTO || is_by_content(c->style->height) : m[LEFT].kind == AUTO || m[RIGHT].kind == AUTO)
        return 0;
    if (way != W_normal || !c->style->ratio)
        return way == W_stretch || (way == W_normal && (c->kind != REPLACED_BOX || is_field_box(c)));
    return !side && c->kind != REPLACED_BOX && align_in(b, c, ROWS) != W_stretch;  // one that keeps a shape is only as wide as its field
}

static float item_width(const struct box *b, struct box *c, float field, float field_h) {
    float w = chosen_width(c, c->style->width, field), h;
    c->given = c->style->height.kind == AUTO && field_h != NOTHING && fills(b, c, ROWS) ? limited_height(c, max2(field_h - c->margin[TOP] - c->margin[BOTTOM], upright(c)), field_h) : 0;
    if (w == NOTHING && fills(b, c, COLUMNS) && !(ratio_of(c) && own_height(c, field_h) != NOTHING && align_in(b, c, COLUMNS) != W_stretch))
        w = max2(field - c->margin[LEFT] - c->margin[RIGHT], across(c));
    if (w == NOTHING && c->given && c->kind == REPLACED_BOX && ratio_of(c))
        w = width_by_ratio(c, c->given);
    if (w != NOTHING)
        return limited_width(c, w, field);
    if (c->kind != REPLACED_BOX)
        return loose_width(c, field, field_h);
    replaced_size(c, field, field_h, &w, &h);
    return w;
}

static float gaps_in(const struct grid *g, int side, int from, int span) {
    int count = 0;
    for (int i = from; i < from + span; i++)
        count += !g->sizes[side][i].is_empty;
    return g->gap[side] * max2(count - 1, 0);
}

static float field_size(const struct grid *g, int side, const struct grid_item *t) {
    float size = gaps_in(g, side, t->start[side], t->span[side]);
    for (int i = 0; i < t->span[side]; i++)
        size += g->sizes[side][t->start[side] + i].size;
    return size;
}

static float known_height(const struct grid_item *t) {  // of its field, before anything is in it
    const struct grid *g = t->home->grid;
    float high = gaps_in(g, ROWS, t->own->start[ROWS], t->own->span[ROWS]);
    for (int i = 0; i < t->own->span[ROWS]; i++) {
        const struct track_size *s = &g->sizes[ROWS][t->own->start[ROWS] + i];
        if (s->least.kind != FIXED || s->most.kind != FIXED || length_has_part(s->least) || length_has_part(s->most))
            return NOTHING;
        high += max2(s->least.px, s->most.px);
    }
    return high;
}

enum { LEAST, MINIMUM, MOST, ONLY_SIDES };  // the last one: the minimum over several tracks if some share the rest, so wide content can't push them
static float contribution(const struct grid_item *t, int side, int which) {
    struct box *c = t->box;
    const struct style *s = c->style;
    const int clips = is_scroller(c) || which == ONLY_SIDES;
    which = which == ONLY_SIDES ? MINIMUM : which;
    if (side == COLUMNS) {
        set_high_around(known_height(t));
        set_sides(c, NOTHING);
        const float margins = c->margin[LEFT] + c->margin[RIGHT] + t->more;
        if (which == MINIMUM && (s->width.kind == AUTO || length_has_part(s->width))) {
            const float least = chosen_width(c, s->min_width, NOTHING);
            if (least != NOTHING)
                return least + margins;
            return margins + (clips ? across(c) : limited_width(c, inside_width(c, 0), NOTHING));
        }
        return content_width(c, which == MOST) + margins;
    }
    const float field = field_size(t->home->grid, COLUMNS, t->own);
    set_sides(c, field);
    const float margins = c->margin[TOP] + c->margin[BOTTOM] + t->more + t->shift;
    if (which == MINIMUM && clips && s->height.kind == AUTO)
        return max2(chosen_height(c, s->min_height, NOTHING), upright(c)) + margins;
    return natural_height(c, item_width(t->home, c, field, NOTHING), field, NOTHING) + margins;
}

static int is_open(struct length length, float room) {  // it goes by what's in it
    return length.kind != FIXED && length.kind != SUM ? 1 : length_has_part(length) && room == NOTHING;
}

// Shares space between some tracks: first until they reach their limits, and then beyond those.
static void grow(struct track_size **list, int count, float space, int is_limit) {
    for (int round = 0; round <= count && space > 0.005f && !is_limit; round++) {
        int open = 0;
        for (int i = 0; i < count; i++)
            open += list[i]->limit > list[i]->size + 0.005f;
        if (!open)
            break;
        const float each = space / open;
        for (int i = 0; i < count; i++) {
            const float more = min2(each, list[i]->limit - list[i]->size);
            if (more > 0.005f)
                list[i]->size += more, space -= more;
        }
    }
    int unlimited = 0;
    for (int i = 0; i < count; i++)
        unlimited += list[i]->most.kind != FIXED;
    for (int i = 0; i < count && space > 0.005f; i++) {
        if (unlimited && list[i]->most.kind == FIXED)
            continue;
        const float more = space / (unlimited ? unlimited : count);
        if (is_limit)
            list[i]->limit += more;
        else
            list[i]->size += more;
    }
}

// Items with "baseline" stand on the lowest line in their row.
static void find_lines(struct grid *g) {
    struct track_size *rows = g->sizes[ROWS];
    for (int i = 0; i < g->tracks[ROWS]; i++)
        rows[i].line = 0;
    for (int again = 0; again < 2; again++)
        for (int i = 0; i < g->sized_count[ROWS]; i++) {
            struct grid_item *t = &g->sized[ROWS][i];
            struct box *c = t->box;
            float *line = &rows[t->start[ROWS]].line;
            if (align_in(t->home, c, ROWS) != W_baseline)
                continue;
            const float field = field_size(t->home->grid, COLUMNS, t->own);
            set_sides(c, field);
            natural_height(c, item_width(t->home, c, field, NOTHING), field, NOTHING);
            const float own = c->margin[TOP] + (c->base == NOTHING ? 0 : c->base);
            t->shift = again && c->base != NOTHING ? *line - own : 0;
            *line = max2(*line, own);
        }
}

static void fit_items(struct grid *g, int side, int way, float room) {
    struct track_size *sizes = g->sizes[side], *list[MOST_TRACKS];
    int widest = 1;
    for (int i = 0; i < g->sized_count[side]; i++)
        widest = widest > g->sized[side][i].span[side] ? widest : g->sized[side][i].span[side];
    for (int span = 1; span <= widest; span++) {
        for (int i = 0; i < g->sized_count[side]; i++) {
            const struct grid_item *t = &g->sized[side][i];
            struct track_size *s = &sizes[t->start[side]];
            if (t->span[side] != span || span > MOST_TRACKS)
                continue;
            page_steps(span);
            int open_least = 0, open_most = 0, shares = 0, wants_most = 0;
            float all = gaps_in(g, side, t->start[side], span), limits = all;
            for (int k = 0; k < span; k++) {
                open_least += is_open(s[k].least, room);
                open_most += is_open(s[k].most, room) && !s[k].share;
                wants_most += s[k].least.kind == MAX_CONTENT;
                shares += s[k].share > 0;
                all += s[k].size;
            }
            if (open_least) {
                const int which = wants_most ? MOST : s[0].least.kind == MIN_CONTENT || way == AS_SMALL ? LEAST : shares && span > 1 ? ONLY_SIDES : MINIMUM;
                float needs = contribution(t, side, which);
                if (which == MINIMUM && !shares) {  // not more than what the tracks can have
                    float most = 0;
                    for (int k = 0; k < span; k++)
                        most += is_open(s[k].most, room) ? INFINITY : length_of(s[k].most, room == NOTHING ? 0 : room);
                    needs = min2(needs, max2(most, 0));
                }
                int count = 0;
                float weight = 0;
                for (int k = 0; k < span; k++)
                    if (is_open(s[k].least, room) && (!shares || s[k].share))
                        list[count++] = &s[k], weight += s[k].share;
                if (shares && count) {
                    for (int k = 0; k < count && needs > all; k++)
                        list[k]->size += (needs - all) * (weight > 0 ? list[k]->share / weight : 1.0f / count);
                } else if (count) {
                    grow(list, count, needs - all, 0);
                }
            }
            for (int k = 0; k < span; k++) {
                s[k].limit = max2(s[k].limit, s[k].size);
                limits += s[k].limit == INFINITY ? s[k].size : s[k].limit;
            }
            if (open_most && !shares) {
                const int which = s[0].most.kind == MIN_CONTENT ? LEAST : MOST;
                int count = 0;
                for (int k = 0; k < span; k++)
                    if (is_open(s[k].most, room))
                        list[count++] = &s[k];
                float needs = contribution(t, side, which);
                for (int k = 0; k < count; k++) {
                    const struct length most = list[k]->most;
                    if (span == 1 && most.kind == FIT_CONTENT && (most.px || most.part))
                        needs = min2(needs, max2(most.px + most.part * (room == NOTHING ? 0 : room), list[k]->size));
                    if (list[k]->limit == INFINITY)
                        list[k]->limit = list[k]->size;
                }
                grow(list, count, needs - limits, 1);
            }
        }
    }
}

static float share_size(const struct grid *g, int side, float room) {  // how big 1fr is
    const struct track_size *s = g->sizes[side];
    const int count = g->tracks[side];
    float fr = 0;
    if (room == NOTHING) {
        for (int i = 0; i < count; i++)
            if (s[i].share)
                fr = max2(fr, s[i].size / max2(s[i].share, 1));
        for (int i = 0; i < g->sized_count[side]; i++) {
            const struct grid_item *t = &g->sized[side][i];
            float shares = 0, others = gaps_in(g, side, t->start[side], t->span[side]);
            for (int k = t->start[side]; k < t->start[side] + t->span[side]; k++)
                shares += s[k].share, others += s[k].share ? 0 : s[k].size;
            if (shares)
                fr = max2(fr, (contribution(t, side, MOST) - others) / max2(shares, 1));
        }
        return fr;
    }
    for (int round = 0; round <= count; round++) {  // tracks that need more than their share don't count
        float shares = 0, left = room - gaps_in(g, side, 0, count);
        const float before = fr;
        for (int i = 0; i < count; i++) {
            const int counts = s[i].share && (!round || s[i].size <= before * s[i].share + 0.005f);
            shares += counts ? s[i].share : 0;
            left -= counts ? 0 : s[i].size;
        }
        fr = shares ? max2(left, 0) / max2(shares, 1) : 0;
        if (round && fabsf(fr - before) < 0.005f)
            break;
    }
    return fr;
}

// A subgrid has the tracks of the grid around it. Its sides take some of the first and the last one.
static float shared_tracks(struct box *b, struct grid *g, int side) {
    const struct grid *a = g->around;
    const float gap = g->gap[side] - a->gap[side];
    float all = gaps_in(g, side, 0, g->tracks[side]);
    for (int i = 0; i < g->tracks[side]; i++) {
        struct track_size *s = &g->sizes[side][i];
        const int is_first = !i, is_last = i == g->span[side] - 1, start = side ? TOP : LEFT, end = side ? BOTTOM : RIGHT;
        s->size = i < g->span[side] ? a->sizes[side][g->from[side] + i].size - (is_first ? 0 : gap / 2) - (is_last ? 0 : gap / 2) : 0;
        s->size -= is_first ? b->margin[start] + b->border[start] + b->padding[start] : 0;
        s->size = max2(s->size - (is_last ? b->margin[end] + b->border[end] + b->padding[end] : 0), 0);
        s->line = i < g->span[side] ? a->sizes[side][g->from[side] + i].line : 0;
        all += s->size;
    }
    return all;
}

static float size_tracks(struct box *b, struct grid *g, int side, int way, float room, float least_room);

// The rows can only be known when those that share them know how wide their columns are.
static void size_columns(const struct box *b, const struct grid *g, const struct grid_item *t) {
    struct box *c = t->box;
    if (!is_subgrid(c, ROWS))
        return;
    const float field = field_size(g, COLUMNS, t);
    set_sides(c, field);
    const float room = max2(item_width(b, c, field, NOTHING) - across(c), 0);
    struct grid *sub = grid_of(c, room, NOTHING);
    size_tracks(c, sub, COLUMNS, IN_ROOM, room, 0);
    for (int i = 0; i < sub->count; i++)
        size_columns(c, sub, &sub->items[i]);
}

// Works out how big the columns or the rows are. Returns the size of all together, with the gaps.
static float size_tracks(struct box *b, struct grid *g, int side, int way, float room, float least_room) {
    struct track_size *s = g->sizes[side];
    const int count = g->tracks[side];
    if (g->span[side])
        return shared_tracks(b, g, side);
    for (int i = 0; i < g->count && side == ROWS; i++)
        size_columns(b, g, &g->items[i]);
    if (side == ROWS)
        find_lines(g);
    float all = gaps_in(g, side, 0, count);
    for (int i = 0; i < count; i++) {
        s[i].size = is_open(s[i].least, room) ? 0 : max2(length_of(s[i].least, room), 0);
        s[i].limit = is_open(s[i].most, room) || s[i].share ? INFINITY : max2(length_of(s[i].most, room), s[i].size);
        if (s[i].is_empty)
            s[i].size = s[i].limit = 0;
    }
    fit_items(g, side, way, room);
    int has_shares = 0;
    for (int i = 0; i < count; i++) {
        if (s[i].limit == INFINITY && !s[i].share)
            s[i].limit = s[i].size;
        has_shares |= s[i].share > 0;
        all += s[i].size;
    }
    // They grow until their limits, if there's enough space.
    float free = way == AS_SMALL ? 0 : way == AS_BIG ? INFINITY : room - all;
    for (int round = 0; round <= count && free > 0.005f; round++) {
        int open = 0;
        for (int i = 0; i < count; i++)
            open += !s[i].share && s[i].limit > s[i].size + 0.005f;
        if (!open)
            break;
        const float each = free / open;
        for (int i = 0; i < count; i++)
            if (!s[i].share && s[i].limit > s[i].size + 0.005f) {
                const float more = min2(each, s[i].limit - s[i].size);
                s[i].size += more;
                free -= more;
            }
    }
    for (int pass = 0; pass < 2 && has_shares && way != AS_SMALL; pass++) {
        const float fr = share_size(g, side, pass ? least_room : way == AS_BIG ? NOTHING : room);
        all = gaps_in(g, side, 0, count);
        for (int i = 0; i < count; i++) {
            if (s[i].share)
                s[i].size = max2(s[i].size, fr * s[i].share);
            all += s[i].size;
        }
        if (way != AS_BIG || all >= least_room)
            break;
    }
    all = gaps_in(g, side, 0, count);
    int open = 0;
    for (int i = 0; i < count; i++) {
        all += s[i].size;
        open += s[i].most.kind == AUTO && !s[i].share && !s[i].is_empty;
    }
    const word align = side ? b->style->align_content : b->style->justify_content;
    const float goal = way == IN_ROOM ? room : least_room;
    if (open && goal > all && way != AS_SMALL && (align == W_normal || align == W_stretch)) {
        for (int i = 0; i < count; i++)
            if (s[i].most.kind == AUTO && !s[i].share && !s[i].is_empty)
                s[i].size += (goal - all) / open;
        all = goal;
    }
    return all;
}

float grid_width(struct box *b, int most) {
    struct grid *g = grid_of(b, NOTHING, NOTHING);
    const float before = set_high_around(NOTHING), w = size_tracks(b, g, COLUMNS, most ? AS_BIG : AS_SMALL, NOTHING, 0);
    set_high_around(before);
    return w;
}

static void place_tracks(const struct box *b, struct grid *g, int side, float room, float all) {
    int count = 0;
    for (int i = 0; i < g->tracks[side]; i++)
        count += !g->sizes[side][i].is_empty;
    const word way = side ? b->style->align_content : b->style->justify_content;
    float between, at = share(all > room && b->style->safe & SAFE_CONTENT << side ? W_start : way, room - all, count, &between);
    for (int i = 0; i < g->tracks[side]; i++) {
        struct track_size *s = &g->sizes[side][i];
        s->at = at;
        at += s->size + (s->is_empty ? 0 : g->gap[side] + between);
    }
}

static float place_in(const struct box *b, const struct box *c, int side, float field, float size) {  // where an item is in its field
    const int start = side ? TOP : LEFT, end = side ? BOTTOM : RIGHT;
    const int auto_start = c->style->margin[start].kind == AUTO, auto_end = c->style->margin[end].kind == AUTO;
    const float free = field - size - c->margin[start] - c->margin[end];
    const word way = free < 0 && is_safe(b, c, side) ? W_start : align_in(b, c, side);
    if (auto_start || auto_end)
        return c->margin[start] + (free > 0 && auto_start ? auto_end ? free / 2 : free : 0);
    return c->margin[start] + (way == W_center ? free / 2 : way == W_end || way == W_flex_end || way == W_self_end || (way == W_right && !side) ? free : 0);
}

// The part of a grid that a box with its own place goes by, from its border. Where it doesn't name a line, that's the edge of the grid.
struct area grid_field(const struct box *b, const struct box *c) {
    const struct grid *g = b->grid;
    float from[2] = { 0, 0 }, to[2] = { b->w - b->border[LEFT] - b->border[RIGHT], b->h - b->border[TOP] - b->border[BOTTOM] };
    for (int side = 0; side < 2; side++) {
        const struct grid_line *lines = side ? c->style->row : c->style->column;
        const struct track_size *t = g->sizes[side];
        int at[2];
        for (int i = 0; i < 2; i++) {
            const struct grid_line *l = &lines[i];
            at[i] = l->span || (!l->number && !l->name) ? INT32_MIN : g->before[side] + (l->name ? line_named(b, side, l->name, l->number, i, g->chosen[side], g->repeats[side])
                                                                                                 : l->number > 0 ? l->number - 1 : g->chosen[side] + 1 + l->number);
        }
        for (int i = 0; i < 2; i++) {
            const int line = lines[i].span && at[!i] != INT32_MIN ? at[!i] + (i ? lines[i].span : -lines[i].span) : at[i];
            if (line < 0 || line > g->tracks[side] || !g->tracks[side])
                continue;
            const float place = b->padding[side ? TOP : LEFT] + (line && (i || line == g->tracks[side]) ? t[line - 1].at + t[line - 1].size : t[line].at);
            *(i ? &to[side] : &from[side]) = place;
        }
    }
    return (struct area){ from[0], from[1], max2(to[0] - from[0], 0), max2(to[1] - from[1], 0) };
}

float layout_grid(struct box *b, float w, float h, float least_h) {
    struct grid *g = grid_of(b, w, h);
    const float left = b->border[LEFT] + b->padding[LEFT], top = b->border[TOP] + b->padding[TOP];
    const float before = set_high_around(NOTHING), all_w = size_tracks(b, g, COLUMNS, IN_ROOM, w, 0);
    set_high_around(before);
    const float all_h = size_tracks(b, g, ROWS, h == NOTHING ? AS_BIG : IN_ROOM, h, h == NOTHING ? least_h : 0);
    const struct grid_item *first = NULL;
    for (int i = 0; i < g->count; i++) {  // the one in the corner gives the grid its line
        const struct grid_item *t = &g->items[i];
        if (!first || t->start[ROWS] < first->start[ROWS] || (t->start[ROWS] == first->start[ROWS] && t->start[COLUMNS] < first->start[COLUMNS]))
            first = t;
    }
    const float room_h = max2(h == NOTHING ? all_h : h, least_h), gap = g->gap[ROWS];
    if (h == NOTHING && length_has_part(b->style->row_gap))  // it's a part of the height, but doesn't change that any more
        g->gap[ROWS] = gap_of(b->style->row_gap, room_h);
    place_tracks(b, g, ROWS, room_h, all_h + (g->gap[ROWS] > gap ? gaps_in(g, ROWS, 0, g->tracks[ROWS]) : 0));
    if (only_sizes()) {
        if (first) {
            struct box *c = first->box;
            const float field_w = field_size(g, COLUMNS, first), field_h = field_size(g, ROWS, first);
            set_sides(c, field_w);
            const float natural = natural_height(c, item_width(b, c, field_w, NOTHING), field_w, NOTHING), chosen = chosen_height(c, c->style->height, field_h);
            const float high = chosen != NOTHING ? chosen : fills(b, c, ROWS) ? field_h - c->margin[TOP] - c->margin[BOTTOM] : natural;
            const struct track_size *row = &g->sizes[ROWS][first->start[ROWS]];
            const int is_lined = align_in(b, c, ROWS) == W_baseline && c->base != NOTHING;
            b->last_base = b->base = top + row->at + (is_lined ? row->line : place_in(b, c, ROWS, field_h, high) + (c->base == NOTHING ? high : c->base));
        }
        return all_h;
    }
    place_tracks(b, g, COLUMNS, w, all_w);
    for (int i = 0; i < g->count; i++) {
        const struct grid_item *t = &g->items[i];
        struct box *c = t->box;
        const float field_w = field_size(g, COLUMNS, t), field_h = field_size(g, ROWS, t);
        page_steps(10);
        set_sides(c, field_w);
        const float wide = item_width(b, c, field_w, field_h);
        float high = chosen_height(c, c->style->height, field_h);
        if (high == NOTHING && fills(b, c, ROWS))
            high = max2(field_h - c->margin[TOP] - c->margin[BOTTOM], upright(c));
        layout(c, snap(wide), high == NOTHING ? NOTHING : snap(limited_height(c, high, field_h)), 1, field_w, field_h);
        c->x = left + g->sizes[COLUMNS][t->start[COLUMNS]].at + place_in(b, c, COLUMNS, field_w, c->w);
        if (b->style->direction == W_rtl)
            c->x = b->w - c->x - c->w;
        c->x = snap(c->x);
        c->y = snap(top + g->sizes[ROWS][t->start[ROWS]].at + place_in(b, c, ROWS, field_h, c->h));
    }
    for (int i = 0; i < g->count; i++) {
        const struct track_size *row = &g->sizes[ROWS][g->items[i].start[ROWS]];
        struct box *c = g->items[i].box;
        if (align_in(b, c, ROWS) == W_baseline && c->base != NOTHING)
            c->y = snap(top + row->at + row->line - c->base);
    }
    b->base = b->last_base = !first ? NOTHING : first->box->y + (first->box->base == NOTHING ? first->box->h : first->box->base);
    for (struct box *c = b->first; c; c = c->next)
        if (is_out(c))
            c->x = left, c->y = top;
    return all_h;
}
