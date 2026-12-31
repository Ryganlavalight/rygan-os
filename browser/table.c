// Tables: how wide the columns and how high the rows are, and the borders that cells share.
#include <limits.h>
#include "layout.h"

#define MOST_COLUMNS 1000
#define MOST_EDGES   2000000

static int span_of(const struct box *c, word name, int most) {
    const char *value = c->node && !c->part ? node_value(c->node, name) : NULL;
    const int span = value ? atoi(value) : 1;
    return span < 0 ? 1 : span > most ? most : span;
}

static float spacing(const struct box *b, int upright_) {
    return b->style->border_collapse == W_collapse ? 0 : b->style->spacing[upright_];
}

// Which cell is where. A cell can go on for several rows or columns, and then others have to make room.
struct maker { struct table *t; int cell_room, row_room; int *busy; };  // busy: for how many more rows a column is taken

static void add_row(struct maker *m, struct box *row, struct box *group, int rows_left) {
    struct table *t = m->t;
    const int r = t->row_count++;
    int column = 0;
    t->rows[r] = (struct table_row){ .box = row, .group = group };
    for (struct box *c = row->first; c; c = c->next) {
        if (c->kind != CELL_BOX)
            continue;
        int columns = span_of(c, W_colspan, MOST_COLUMNS), rows = span_of(c, W_rowspan, 65534);
        while (column < MOST_COLUMNS && m->busy[column])
            column++;
        columns = columns ? columns : 1;
        rows = !rows || rows > rows_left ? rows_left : rows;
        if (column >= MOST_COLUMNS)
            break;
        columns = columns > MOST_COLUMNS - column ? MOST_COLUMNS - column : columns;
        t->cells[t->cell_count++] = (struct cell){ c, r, column, rows, columns };
        for (int i = 0; i < columns; i++)
            m->busy[column + i] = rows;
        column += columns;
        t->column_count = t->column_count > column ? t->column_count : column;
    }
    for (int i = 0; i < MOST_COLUMNS; i++)
        m->busy[i] -= m->busy[i] > 0;
}

static void add_group(struct maker *m, struct box *group) {
    int rows = 0;
    for (struct box *r = group->first; r; r = r->next)
        rows += r->kind == ROW_BOX;
    for (struct box *r = group->first; r; r = r->next)
        if (r->kind == ROW_BOX)
            add_row(m, r, group, rows--);
    memset(m->busy, 0, MOST_COLUMNS * sizeof *m->busy);
}

static void add_columns(struct table *t, struct box *b) {  // from <col> and <colgroup>
    int at = 0;
    for (struct box *c = b->first; c; c = c->next) {
        if (c->kind != COLUMN_BOX && c->kind != COLUMNS_BOX)
            continue;
        struct box *one = c->kind == COLUMNS_BOX && c->first ? c->first : c;
        for (; one; one = c->first ? one->next : NULL)
            for (int span = span_of(one, W_span, MOST_COLUMNS); span > 0 && at < MOST_COLUMNS; span--, at++) {
                t->columns[at].box = one;
                t->columns[at].group = c->kind == COLUMNS_BOX ? c : NULL;
            }
    }
    t->column_count = t->column_count > at ? t->column_count : at;
}

// Borders that cells share: the strongest one of all that are at an edge wins.
static int strength(word style) {
    static const word order[] = { W_inset, W_groove, W_outset, W_ridge, W_dotted, W_dashed, W_solid, W_double };
    for (int i = 0; i < 8; i++)
        if (style == order[i])
            return i + 1;
    return 0;
}

static void offer(struct edge *e, const struct box *b, int side, int order) {
    const struct style *s = b ? b->style : NULL;
    if (!s || e->style == W_hidden)
        return;
    const word style = s->border_style[side];
    if (style == W_hidden)
        *e = (struct edge){ 0, W_hidden, 0, order };
    else if (strength(style) && (s->border[side] > e->w || (s->border[side] == e->w && strength(style) > strength(e->style))))
        *e = (struct edge){ s->border[side], style, s->border_color[side], order };
}

static void find_edges(struct box *b) {
    struct table *t = b->table;
    const int rows = t->row_count, columns = t->column_count;
    if ((size_t)(rows + 1) * (columns + 1) > MOST_EDGES)
        return;
    t->beside = pool_take(&layout_pool, (size_t)(rows + 1) * (columns + 1) * sizeof *t->beside);
    t->above = pool_take(&layout_pool, (size_t)(rows + 1) * (columns + 1) * sizeof *t->above);
    #define BESIDE(r, c) (&t->beside[(r) * (columns + 1) + (c)])
    #define ABOVE(r, c)  (&t->above[(r) * columns + (c)])
    for (int i = 0; i < t->cell_count; i++) {
        const struct cell *c = &t->cells[i];
        for (int r = c->row; r < c->row + c->rows; r++) {
            offer(BESIDE(r, c->column), c->box, LEFT, i);
            offer(BESIDE(r, c->column + c->columns), c->box, RIGHT, i);
        }
        for (int k = c->column; k < c->column + c->columns; k++) {
            offer(ABOVE(c->row, k), c->box, TOP, i);
            offer(ABOVE(c->row + c->rows, k), c->box, BOTTOM, i);
        }
    }
    int order = t->cell_count, group_order = order;
    for (int r = 0; r < rows; r++) {
        const struct table_row *row = &t->rows[r];
        const int is_first = !r || row->group != row[-1].group, is_last = r == rows - 1 || row->group != row[1].group;
        group_order = is_first ? order + rows : group_order;
        offer(BESIDE(r, 0), row->box, LEFT, order), offer(BESIDE(r, columns), row->box, RIGHT, order);
        offer(BESIDE(r, 0), row->group, LEFT, group_order), offer(BESIDE(r, columns), row->group, RIGHT, group_order);
        for (int k = 0; k < columns; k++) {
            offer(ABOVE(r, k), row->box, TOP, order), offer(ABOVE(r + 1, k), row->box, BOTTOM, order);
            offer(ABOVE(r, k), is_first ? row->group : NULL, TOP, group_order);
            offer(ABOVE(r + 1, k), is_last ? row->group : NULL, BOTTOM, group_order);
        }
        order++;
    }
    order += rows;
    for (int k = 0; k < columns; k++) {
        const struct column *c = &t->columns[k];
        const struct box *own = c->box != c->group ? c->box : NULL;
        const int is_first = !k || c->group != c[-1].group, is_last = k == columns - 1 || c->group != c[1].group;
        group_order = is_first ? order + columns : group_order;
        for (int r = 0; r < rows; r++) {
            offer(BESIDE(r, k), own, LEFT, order), offer(BESIDE(r, k + 1), own, RIGHT, order);
            offer(BESIDE(r, k), is_first ? c->group : NULL, LEFT, group_order), offer(BESIDE(r, k + 1), is_last ? c->group : NULL, RIGHT, group_order);
        }
        offer(ABOVE(0, k), own, TOP, order), offer(ABOVE(rows, k), own, BOTTOM, order);
        offer(ABOVE(0, k), c->group, TOP, group_order), offer(ABOVE(rows, k), c->group, BOTTOM, group_order);
        offer(ABOVE(0, k), b, TOP, INT_MAX), offer(ABOVE(rows, k), b, BOTTOM, INT_MAX);
        order++;
    }
    for (int r = 0; r < rows; r++)
        offer(BESIDE(r, 0), b, LEFT, INT_MAX), offer(BESIDE(r, columns), b, RIGHT, INT_MAX);

    for (int i = 0; i < t->cell_count; i++) {  // the borders of rows and columns don't go through a cell
        const struct cell *c = &t->cells[i];
        for (int r = c->row; r < c->row + c->rows; r++)
            for (int k = c->column; k < c->column + c->columns; k++) {
                if (k > c->column)
                    BESIDE(r, k)->w = 0;
                if (r > c->row)
                    ABOVE(r, k)->w = 0;
            }
    }

    // Everyone gets half of it.
    for (int i = 0; i < t->cell_count; i++) {
        const struct cell *c = &t->cells[i];
        float *border = c->box->border;
        memset(border, 0, 4 * sizeof *border);
        for (int r = c->row; r < c->row + c->rows; r++) {
            border[LEFT] = max2(border[LEFT], BESIDE(r, c->column)->w / 2);
            border[RIGHT] = max2(border[RIGHT], BESIDE(r, c->column + c->columns)->w / 2);
        }
        for (int k = c->column; k < c->column + c->columns; k++) {
            border[TOP] = max2(border[TOP], ABOVE(c->row, k)->w / 2);
            border[BOTTOM] = max2(border[BOTTOM], ABOVE(c->row + c->rows, k)->w / 2);
        }
    }
    memset(b->border, 0, sizeof b->border);
    for (int r = 0; r < rows; r++) {
        b->border[LEFT] = max2(b->border[LEFT], BESIDE(r, 0)->w / 2);
        b->border[RIGHT] = max2(b->border[RIGHT], BESIDE(r, columns)->w / 2);
    }
    for (int k = 0; k < columns; k++) {
        b->border[TOP] = max2(b->border[TOP], ABOVE(0, k)->w / 2);
        b->border[BOTTOM] = max2(b->border[BOTTOM], ABOVE(rows, k)->w / 2);
    }
    #undef BESIDE
    #undef ABOVE
}

void table_start(struct box *b) {
    struct table *t = b->table = pool_take(&layout_pool, sizeof *t);
    static int busy[MOST_COLUMNS];
    static struct column columns[MOST_COLUMNS];
    memset(busy, 0, sizeof busy);
    memset(columns, 0, sizeof columns);
    struct maker m = { .t = t, .busy = busy };
    struct box *header = NULL, *footer = NULL;
    int cells = 0, rows = 0;
    for (struct box *g = b->first; g; g = g->next) {
        if (g->kind == ROWS_BOX && !header && g->style->display == W_table_header_group)
            header = g;
        if (g->kind == ROWS_BOX && !footer && g->style->display == W_table_footer_group)
            footer = g;
        for (struct box *r = g->kind == ROWS_BOX ? g->first : g; r; r = g->kind == ROWS_BOX ? r->next : NULL) {
            rows += r->kind == ROW_BOX;
            for (struct box *c = r->kind == ROW_BOX ? r->first : NULL; c; c = c->next)
                cells += c->kind == CELL_BOX;
        }
    }
    t->cells = pool_take(&layout_pool, (cells + 1) * sizeof *t->cells);
    t->rows = pool_take(&layout_pool, (rows + 1) * sizeof *t->rows);
    t->columns = columns;
    add_columns(t, b);
    if (header)
        add_group(&m, header);
    for (struct box *g = b->first; g; g = g->next) {
        if (g->kind == ROWS_BOX && g != header && g != footer) {
            add_group(&m, g);
        } else if (g->kind == ROW_BOX) {  // rows without a group are one together
            int left = 0;
            for (const struct box *r = g; r && r->kind == ROW_BOX; r = r->next)
                left++;
            add_row(&m, g, NULL, left);
            if (left == 1)
                memset(m.busy, 0, MOST_COLUMNS * sizeof *m.busy);
        }
    }
    if (footer)
        add_group(&m, footer);
    t->columns = pool_take(&layout_pool, (t->column_count + 1) * sizeof *t->columns);  // most tables only need a few
    memcpy(t->columns, columns, t->column_count * sizeof *t->columns);
    if (b->style->border_collapse == W_collapse)
        find_edges(b);
}

// How wide the columns want to be.
static void add_to_column(struct column *c, float least, float most, float part, int is_fixed) {
    c->least = max2(c->least, least);
    if (c->is_fixed == is_fixed)
        c->most = max2(c->most, most);
    else
        c->most = c->is_fixed ? max2(c->most, least) : most;
    c->is_fixed |= is_fixed;
    c->part = max2(c->part, part);
    c->most = max2(c->most, c->least);
}

// How strong an edge is where some meet: the widest one goes on through the corner.
static int is_stronger(const struct edge *a, const struct edge *b) {
    return a && (!b || a->w > b->w || (a->w == b->w && a->order <= b->order));
}

// Where the edges at the start of a row and a column meet: how far an edge goes into that corner, or how far it stays away from it.
float table_corner(const struct table *t, int row, int column, const struct edge *own) {
    const int columns = t->column_count;
    const struct edge *up = row ? &t->beside[(row - 1) * (columns + 1) + column] : NULL, *down = row < t->row_count ? &t->beside[row * (columns + 1) + column] : NULL;
    const struct edge *left = column ? &t->above[row * columns + column - 1] : NULL, *right = column < columns ? &t->above[row * columns + column] : NULL;
    const struct edge *high = is_stronger(up, down) ? up : down, *flat = is_stronger(left, right) ? left : right, *best = is_stronger(flat, high) ? flat : high;
    const struct edge *other = own == up || own == down ? flat : high;
    return other ? (own == best ? 0.5f : -0.5f) * other->w : 0;
}

static float width_part(const struct style *s) {  // like 0.2 for 20%
    return s->width.kind == FIXED && s->width.part > 0 && !s->width.px ? s->width.part : 0;
}

static void spread(struct column *c, int count, float target, float all);

// A cell in several columns: they get wider together, if they aren't wide enough.
static void add_wide_cell(struct column *c, int count, float least, float most, float part) {
    float all_least = 0, all_most = 0, parts = 0, free_most = 0;
    int free = 0;
    for (int i = 0; i < count; i++) {
        all_least += c[i].least, all_most += c[i].most, parts += c[i].part;
        free += !c[i].part, free_most += c[i].part ? 0 : c[i].most;
    }
    for (int i = 0; i < count && part > parts && free; i++)
        if (!c[i].part)
            c[i].part = -(part - parts) * (free_most > 0 ? c[i].most / free_most : 1.0f / free);
    for (int i = 0; i < count; i++)
        c[i].part = fabsf(c[i].part);
    if (least > all_least) {
        struct column *copy = pool_take(&layout_pool, count * sizeof *copy);
        memcpy(copy, c, count * sizeof *copy);
        spread(copy, count, least, least);
        for (int i = 0; i < count; i++)
            c[i].least = max2(c[i].least, copy[i].w);
    }
    if (most > all_most) {
        float all = 0;
        int open = 0;
        for (int i = 0; i < count; i++)
            if (!c[i].is_fixed)
                all += c[i].most, open++;
        for (int i = 0; i < count; i++)
            if (!open)
                c[i].most += (most - all_most) * (all_most > 0 ? c[i].most / all_most : 1.0f / count);
            else if (!c[i].is_fixed)
                c[i].most += (most - all_most) * (all > 0 ? c[i].most / all : 1.0f / open);
    }
    for (int i = 0; i < count; i++)
        c[i].most = max2(c[i].most, c[i].least);
}

static int is_fixed_table(const struct box *b) {
    return b->style->table_layout == W_fixed && b->style->width.kind != AUTO && b->style->width.kind != MAX_CONTENT;
}

static void measure_columns(struct box *b) {
    struct table *t = b->table;
    if (t->is_measured)
        return;
    t->is_measured = 1;
    const float gap = spacing(b, 0);
    const int is_fixed = is_fixed_table(b);
    int widest = 1;
    for (int i = 0; i < t->column_count; i++) {
        struct column *c = &t->columns[i];
        for (int k = 0; k < 2; k++) {
            const struct box *from = k ? c->group : c->box;
            const float w = from ? length_of(from->style->width, NOTHING) : NOTHING, part = from ? width_part(from->style) : 0;
            const float low = from ? length_of(from->style->min_width, NOTHING) : NOTHING;
            if (low != NOTHING && low > 0)
                add_to_column(c, low, low, 0, 0);
            if (w != NOTHING && !c->is_fixed && from->style->width.kind != AUTO)
                add_to_column(c, is_fixed ? w : 0, w, 0, 1);
            else if (part && !c->is_fixed)
                c->part = max2(c->part, part);
        }
        c->is_set = is_fixed && (c->is_fixed || c->part);
    }
    for (int i = 0; i < t->cell_count; i++)
        widest = widest > t->cells[i].columns ? widest : t->cells[i].columns;
    // First the cells in one column, then those in two, and so on.
    for (int span = 1, next; span <= widest; span = next) {
        next = widest + 1;
        for (int i = 0; i < t->cell_count; i++) {
            const struct cell *cell = &t->cells[i];
            struct box *c = cell->box;
            const struct style *s = c->style;
            if (cell->columns != span) {
                next = cell->columns > span && cell->columns < next ? cell->columns : next;
                continue;
            }
            struct column *column = &t->columns[cell->column];
            if (is_fixed && (cell->row > 0 || column->is_set))
                continue;
            set_sides(c, NOTHING);
            const float chosen = chosen_width(c, s->width, NOTHING), part = width_part(s);
            float least, most;
            if (is_fixed) {
                least = most = chosen == NOTHING ? 0 : chosen;
                if (chosen == NOTHING && !part)
                    continue;
                column->sides = part && s->box_sizing == W_content_box ? across(c) : 0;
            } else {
                const float limit = chosen_width(c, s->max_width, NOTHING), low = chosen_width(c, s->min_width, NOTHING);
                least = max2(inside_width(c, 0), low == NOTHING ? 0 : low);
                most = max2(chosen == NOTHING ? inside_width(c, 1) : chosen, least);
                if (limit != NOTHING)
                    least = min2(least, limit), most = min2(most, limit);
            }
            if (span == 1)
                add_to_column(column, least, most, part, chosen != NOTHING);
            else
                add_wide_cell(column, span, least - gap * (span - 1), most - gap * (span - 1), part);
        }
    }
    float parts = 0;             // more than 100% can't be
    for (int i = 0; i < t->column_count && !is_fixed; i++) {
        struct column *c = &t->columns[i];
        c->part = min2(c->part, max2(1 - parts, 0));
        parts += c->part;
    }
}

// Percentages in the cells can make a table as wide as there's room, but a flex box, a grid or another table around it doesn't get wider for that.
static int can_spread(const struct box *b) {
    while ((b = b->parent))
        if (b->kind == FLEX_BOX || b->kind == GRID_BOX || b->kind == CELL_BOX)
            return 0;
    return 1;
}

float table_width(struct box *b, int most) {
    struct table *t = b->table;
    float least = 0, all = 0, parts = 0, rest = 0, by_part = 0, captions = 0;
    const int is_fixed = is_fixed_table(b);
    measure_columns(b);
    for (int i = 0; i < t->column_count; i++) {
        const struct column *c = &t->columns[i];
        least += !is_fixed ? c->least : c->is_fixed ? c->most : 0;
        all += c->most;
        parts += c->part;
        if (c->part > NO_PART)
            by_part = max2(by_part, c->most / c->part);
        else
            rest += c->most;
    }
    if (rest && parts)
        by_part = max2(by_part, parts < 1 ? rest / (1 - parts) : 1e6f);
    by_part = most > 1 || can_spread(b) ? by_part : 0;
    for (struct box *c = b->first; c; c = c->next)
        if (c->kind == CAPTION_BOX) {
            set_sides(c, NOTHING);
            captions = max2(captions, content_width(c, 0) + c->margin[LEFT] + c->margin[RIGHT] - across(b));
        }
    const float gaps = t->column_count ? spacing(b, 0) * (t->column_count + 1) : 0;
    return max2(most ? max2(all, min2(by_part, 1e6f)) + gaps : least + gaps, captions);
}

// Gives the columns their widths, so that together they are as wide as the target. Percentages go by `all`.
static void spread(struct column *c, int count, float target, float all) {
    float guess[4] = { 0 };      // with the least width; with percentages; with fixed sizes, too; and as wide as they want to be
    float max_auto = 0, max_fixed = 0, parts = 0;
    int autos = 0, fixed = 0;
    for (int i = 0; i < count; i++) {
        const float by_part = max2(c[i].part * all, c[i].least);
        guess[0] += c[i].least;
        guess[1] += c[i].part ? by_part : c[i].least;
        guess[2] += c[i].part ? by_part : c[i].is_fixed ? c[i].most : c[i].least;
        guess[3] += c[i].part ? by_part : c[i].most;
        parts += c[i].part;
        if (!c[i].part && c[i].is_fixed)
            fixed++, max_fixed += c[i].most;
        else if (!c[i].part)
            autos++, max_auto += c[i].most;
    }
    int step = 0;
    while (step < 4 && target > guess[step] + 0.01f)
        step++;
    const float over = step == 4 ? target - guess[3] : 0, scale = step && step < 4 && guess[step] > guess[step - 1]
                                                               ? (target - guess[step - 1]) / (guess[step] - guess[step - 1]) : 1;
    for (int i = 0; i < count; i++) {
        const float by_part = max2(c[i].part * all, c[i].least), least = c[i].least;
        float w = least;
        if (c[i].part)
            w = step == 0 ? least : step == 1 ? least + (by_part - least) * scale : by_part;
        else if (c[i].is_fixed)
            w = step < 2 ? least : step == 2 ? least + (c[i].most - least) * scale : c[i].most;
        else
            w = step < 3 ? least : step == 3 ? least + (c[i].most - least) * scale : c[i].most;
        if (over > 0) {          // there's more than enough: columns without a size get it first
            if (autos)
                w += c[i].part || c[i].is_fixed ? 0 : over * (max_auto > 0 ? c[i].most / max_auto : 1.0f / autos);
            else if (fixed)
                w += c[i].part ? 0 : over * (max_fixed > 0 ? c[i].most / max_fixed : 1.0f / fixed);
            else
                w += over * (parts > 0 ? c[i].part / parts : 1.0f / count);
        }
        c[i].w = w;
    }
}

static void spread_fixed(struct table *t, float target) {
    float used = 0, sizes = 0, loose = 0, parts = 0;
    int open = 0;
    for (int i = 0; i < t->column_count; i++)
        parts += t->columns[i].part;
    for (int i = 0; i < t->column_count; i++) {
        struct column *c = &t->columns[i];
        c->w = c->part ? c->part / max2(parts, 1) * target + c->sides : c->is_fixed ? c->most : 0;
        used += c->w;
        sizes += c->part ? 0 : c->w;
        loose += c->part ? c->w : 0;
        open += !c->part && !c->is_fixed;
    }
    const float more = target - used;
    for (int i = 0; i < t->column_count; i++) {
        struct column *c = &t->columns[i];
        if (more < 0)            // only those with a percentage get smaller
            c->w *= !c->part ? 1 : max2(1 + more / loose, 0);
        else if (open)
            c->w += !c->part && !c->is_fixed ? more / open : 0;
        else if (sizes > 0)
            c->w += c->part ? 0 : more * c->w / sizes;
        else if (used > 0)
            c->w *= target / used;
    }
}

// More height for some rows, if they need it: a cell that goes over all of them, or the whole table.
static void raise_rows(struct table_row *r, int count, float more, int is_cell) {
    float all = 0, open = 0;
    if (more <= 0.01f)
        return;
    for (int i = 0; i < count; i++) {
        all += r[i].h;
        open += r[i].is_fixed ? 0 : r[i].h;
    }
    for (int i = 0; i < count; i++)
        r[i].h += open > 0 ? r[i].is_fixed ? 0 : more * r[i].h / open : all > 0 ? more * r[i].h / all : is_cell ? i == count - 1 ? more : 0 : more / count;
}

static float cell_width(const struct table *t, const struct cell *c, float gap) {
    float w = gap * (c->columns - 1);
    for (int i = 0; i < c->columns; i++)
        w += t->columns[c->column + i].w;
    return w;
}

static float lay_captions(struct box *b, float top, int at_bottom) {
    for (struct box *c = b->first; c; c = c->next)
        if (c->kind == CAPTION_BOX && (c->style->caption_side == W_bottom) == at_bottom) {
            set_sides(c, b->w);
            const float w = chosen_width(c, c->style->width, b->w), full = b->w - c->margin[LEFT] - c->margin[RIGHT];
            layout(c, limited_width(c, w == NOTHING ? full : w, b->w), NOTHING, 0, b->w, NOTHING);
            c->x = c->margin[LEFT] + (c->style->margin[LEFT].kind == AUTO ? max2(full - c->w, 0) / 2 : 0);
            c->y = top + c->margin[TOP];
            top = c->y + c->h + c->margin[BOTTOM];
        }
    return top;
}

static word cell_align(const struct box *c) {
    const word all = c->style->align_content;
    const word way = all == W_normal ? c->style->vertical_align : all == W_center ? W_middle : all == W_end || all == W_flex_end ? W_bottom : W_top;
    return way == W_top || way == W_middle || way == W_bottom ? way : W_baseline;
}

// An empty cell doesn't stand on anything.
static int has_base(const struct box *c) { return c->base != NOTHING || c->natural.inside > upright(c); }

static int is_gone(const struct table_row *r) { return r->box->style->visibility == W_collapse; }

float layout_table(struct box *b, float w, float h, float least) {
    struct table *t = b->table;
    const float gap_x = spacing(b, 0), gap_y = spacing(b, 1);
    const int columns = t->column_count, rows = t->row_count;
    const float all_wide = columns ? w - 2 * gap_x : 0;
    measure_columns(b);
    const float room = max2(w - (columns ? gap_x * (columns + 1) : 0), 0);
    if (is_fixed_table(b))
        spread_fixed(t, room);
    else
        spread(t->columns, columns, room, room);
    t->top = lay_captions(b, 0, 0);
    float x = b->border[LEFT] + b->padding[LEFT] + gap_x;
    for (int i = 0; i < columns; i++) {
        t->columns[i].w = snap(t->columns[i].w);
        t->columns[i].x = x;
        x += t->columns[i].w + gap_x;
    }
    if (b->style->direction == W_rtl)
        for (int i = 0; i < columns; i++)
            t->columns[i].x = b->w - t->columns[i].x - t->columns[i].w;

    // The heights of the rows. A cell that goes over several of them comes later.
    for (int i = 0; i < rows; i++) {
        struct table_row *r = &t->rows[i];
        const float own = length_of(r->box->style->height, h);
        r->h = own == NOTHING ? 0 : own;
        r->is_fixed = own != NOTHING && !length_has_part(r->box->style->height);
        r->base = r->down = 0;
    }
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < t->cell_count; i++) {
            const struct cell *c = &t->cells[i];
            struct table_row *r = &t->rows[c->row];
            if (pass && c->rows == 1)
                continue;
            page_steps(10);
            set_sides(c->box, all_wide);
            const float wide = cell_width(t, c, gap_x);
            float high = natural_height(c->box, wide, all_wide, NOTHING);
            high = max2(high, c->box->natural.inside);  // its height is only the least that it gets
            if (!pass && cell_align(c->box) == W_baseline && has_base(c->box)) {
                const float base = c->box->base == NOTHING ? c->box->natural.inside - c->box->border[BOTTOM] - c->box->padding[BOTTOM] : c->box->base;
                r->base = max2(r->base, base);
                r->down = max2(r->down, c->rows == 1 ? c->box->natural.inside - base : 0);
                r->h = max2(r->h, r->base + r->down);
            }
            if (!pass && c->rows > 1)
                continue;
            if (c->rows == 1) {
                r->is_fixed |= chosen_height(c->box, c->box->style->height, NOTHING) != NOTHING;
                r->h = max2(r->h, high);
                continue;
            }
            float all = gap_y * (c->rows - 1);
            for (int k = 0; k < c->rows; k++)
                all += r[k].h;
            raise_rows(r, c->rows, high - all, 1);
        }
    float all = rows && columns ? gap_y * (rows + 1) : 0;
    for (int i = 0; i < rows; i++) {
        t->rows[i].h = is_gone(&t->rows[i]) ? -gap_y : t->rows[i].h;
        all += t->rows[i].h;
    }
    if (max2(h, least) > all) {
        int first = 0, last = rows;  // the rows of the body get it, if there are some
        while (first < rows && t->rows[first].group && t->rows[first].group->style->display == W_table_header_group)
            first++;
        while (last > first && t->rows[last - 1].group && t->rows[last - 1].group->style->display == W_table_footer_group)
            last--;
        if (first == last)
            first = 0, last = rows;
        raise_rows(&t->rows[first], last - first, max2(h, least) - all, 0);
        all = max2(h, least);
    }
    t->h = all + upright(b);
    const float inside = lay_captions(b, t->top + t->h, 1) - upright(b);
    float y = t->top + b->border[TOP] + b->padding[TOP] + (columns ? gap_y : 0);
    for (int i = 0; i < rows; i++) {
        t->rows[i].h = is_gone(&t->rows[i]) ? 0 : snap(t->rows[i].h);
        t->rows[i].y = y;
        y += is_gone(&t->rows[i]) ? 0 : t->rows[i].h + gap_y;
    }
    if (rows) {
        const struct table_row *r = &t->rows[0];
        float end = r->h;        // without a cell that stands on the line of the row, that line is below what's in them
        for (int i = 0; i < t->cell_count; i++) {
            const struct box *c = t->cells[i].box;
            if (t->cells[i].row == 0 && cell_align(c) == W_baseline && has_base(c))
                b->base = r->y + r->base;
            end = t->cells[i].row == 0 ? min2(end, c->border[BOTTOM] + c->padding[BOTTOM]) : end;
        }
        b->last_base = b->base = b->base == NOTHING ? r->y + r->h - end : b->base;
    }
    if (only_sizes())
        return inside;

    // The places of everything. Rows are in their group, and cells in their row.
    const float left = columns ? t->columns[b->style->direction == W_rtl ? columns - 1 : 0].x : b->border[LEFT] + b->padding[LEFT];
    for (int i = 0; i < rows; i++) {
        struct table_row *r = &t->rows[i];
        struct box *row = r->box, *group = r->group;
        if (group && (!i || r[-1].group != group)) {
            group->x = left, group->y = r->y;
            group->w = all_wide, group->h = 0;
        }
        if (group)
            group->h = r->y + r->h - group->y;
        row->x = group ? 0 : left;
        row->y = r->y - (group ? group->y : 0);
        row->w = all_wide, row->h = r->h;
    }
    for (int i = 0; i < t->cell_count; i++) {
        const struct cell *c = &t->cells[i];
        struct box *box = c->box;
        const struct table_row *r = &t->rows[c->row], *last = r + c->rows - 1;
        const float high = last->y + last->h - r->y, wide = cell_width(t, c, gap_x);
        natural_height(box, wide, all_wide, NOTHING);
        const float base = box->base == NOTHING ? box->natural.inside - box->border[BOTTOM] - box->padding[BOTTOM] : box->base;
        const int counts = h != NOTHING || box->style->height.kind != AUTO || r->box->style->height.kind != AUTO;
        layout(box, wide, high, counts, all_wide, NOTHING);
        const float free = max2(high - box->known.inside, 0);
        const word align = cell_align(box);
        const float down = align == W_top ? 0 : align == W_middle ? free / 2 : align == W_bottom ? free : max2(r->base - base, 0);
        push_down(box, down - box->down);
        box->x = t->columns[b->style->direction == W_rtl ? c->column + c->columns - 1 : c->column].x - left;
        box->y = 0;
    }
    for (int i = 0; i < columns; i++) {
        struct column *c = &t->columns[i];
        struct box *parts[] = { c->box, c->group };
        for (int k = 1; k >= 0; k--) {
            struct box *p = parts[k];
            if (!p)
                continue;
            const float from = c->x - (k == 0 && c->group && c->group != c->box ? c->group->x : 0);
            const int is_new = !i || (k ? c[-1].group : c[-1].box) != p;
            p->x = is_new ? from : min2(p->x, from);
            p->w = is_new ? c->w : from + c->w - p->x;
            p->y = k == 0 && c->group && c->group != c->box ? 0 : t->top + b->border[TOP] + b->padding[TOP] + gap_y;
            p->h = max2(all - 2 * gap_y, 0);
        }
    }
    return inside;
}
