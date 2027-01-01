// Gives everything on the page its place: blocks below each other, floats at the sides, and boxes that have a place of their own.
#include "paint.h"

struct box *page_box;
static int FLEETING measuring;            // places don't matter now, only sizes do
static size_t left_out;          // how often something was left out because of that

float snap(float size) {
    return truncf(size * 64 + (size < 0 ? -0.01f : 0.01f)) / 64;
}

static float snap_up(float size) {  // for texts: they always have enough room for themselves
    return ceilf(size * 64 - 0.01f) / 64;
}

int only_sizes(void) {
    left_out += measuring > 0;
    return measuring > 0;
}

// What the outermost part of a page says about scrolling is meant for the window. If it says nothing, it's what the <body> says.
static int is_for_window(const struct node *n) {
    const struct node *html = now.page.html;
    return n && (n == html || (n == now.page.body && html->style->overflow_x == W_visible && !html->style->contain && !n->style->contain));
}

static int is_table_part(const struct box *b) {
    return b->kind == ROWS_BOX || b->kind == ROW_BOX || b->kind == COLUMNS_BOX || b->kind == COLUMN_BOX;
}

int cuts_off(const struct box *b, int is_down) {  // what's outside on that side
    return !is_table_part(b) && ((is_down ? b->style->overflow_y : b->style->overflow_x) != W_visible || b->style->apart & APART_PAINT) && (b->part || !is_for_window(b->node));
}

int scrolls(const struct box *b) { return cuts_off(b, 0); }

int is_scroller(const struct box *b) {
    return b->style->overflow_x != W_clip && b->style->overflow_x != W_visible && scrolls(b);
}

// Sizes.

void set_sides(struct box *b, float around) {
    const struct style *s = b->style;
    if (is_table_part(b))
        return;
    if (b->kind == TABLE_BOX && !b->table)
        table_start(b);
    const int shares = s->border_collapse == W_collapse && (b->kind == TABLE_BOX || b->kind == CELL_BOX);  // the table knows its borders
    around = around == NOTHING ? 0 : around;
    for (int i = 0; i < 4; i++) {
        const float margin = length_of(s->margin[i], around), padding = length_of(s->padding[i], around);
        b->margin[i] = margin == NOTHING || b->kind == CELL_BOX ? 0 : snap(margin);
        b->padding[i] = padding == NOTHING || (shares && b->kind == TABLE_BOX) ? 0 : snap(max2(padding, 0));
        if (!shares)
            b->border[i] = s->border[i];
    }
}

float across(const struct box *b) {
    return b->border[LEFT] + b->border[RIGHT] + b->padding[LEFT] + b->padding[RIGHT];
}

float upright(const struct box *b) {
    return b->border[TOP] + b->border[BOTTOM] + b->padding[TOP] + b->padding[BOTTOM];
}

static float side_margins(const struct box *b) {
    return b->margin[LEFT] + b->margin[RIGHT];
}

float ratio_of(const struct box *b) {
    return b->style->ratio && !(b->style->ratio_auto && b->ratio) ? b->style->ratio : b->ratio;
}

int is_by_content(struct length l) { return l.kind == MIN_CONTENT || l.kind == MAX_CONTENT || l.kind == FIT_CONTENT; }

float chosen_width(struct box *b, struct length length, float around) {
    switch (length.kind) {
    case AUTO: case NONE:
        return NOTHING;
    case MIN_CONTENT:
        return inside_width(b, 0);
    case MAX_CONTENT:
        return inside_width(b, 1);
    case FIT_CONTENT:
        return around == NOTHING ? NOTHING : fitting_width(b, around - side_margins(b));
    case STRETCH:
        return around == NOTHING ? NOTHING : around - side_margins(b);
    default: {
        const float w = length_of(length, around);
        if (w == NOTHING)
            return NOTHING;
        return b->style->box_sizing == W_border_box ? max2(snap(w), across(b)) : snap(max2(w, 0)) + across(b);
    }
    }
}

float chosen_height(struct box *b, struct length length, float around) {
    if (length.kind == STRETCH)
        return around == NOTHING ? NOTHING : around - b->margin[TOP] - b->margin[BOTTOM];
    const float h = length.kind == FIXED || length.kind == SUM ? length_of(length, around) : NOTHING;
    if (h == NOTHING)
        return NOTHING;
    return b->style->box_sizing == W_border_box ? max2(snap(h), upright(b)) : snap(max2(h, 0)) + upright(b);
}

float limited_width(struct box *b, float w, float around) {
    const float most = chosen_width(b, b->style->max_width, around), least = chosen_width(b, b->style->min_width, around);
    w = most == NOTHING ? w : min2(w, most);
    w = least == NOTHING ? w : max2(w, least);
    return b->kind == TABLE_BOX ? max2(w, inside_width(b, 0)) : w;
}

float limited_height(struct box *b, float h, float around) {
    const float most = chosen_height(b, b->style->max_height, around), least = chosen_height(b, b->style->min_height, around);
    h = most == NOTHING ? h : min2(h, most);
    return least == NOTHING ? h : max2(h, least);
}

static int counts_borders(const struct style *s) {  // for a ratio. That of a picture is only about the picture
    return s->box_sizing == W_border_box && s->ratio && !s->ratio_auto;
}

float width_by_ratio(const struct box *b, float h) {
    const float ratio = ratio_of(b);
    return counts_borders(b->style) ? h * ratio : max2(h - upright(b), 0) * ratio + across(b);
}

float height_by_ratio(const struct box *b, float w) {
    const float ratio = ratio_of(b);
    return counts_borders(b->style) ? w / ratio : max2(w - across(b), 0) / ratio + upright(b);
}

static float high_around = NOTHING;

float set_high_around(float h) {
    const float before = high_around;
    high_around = h;
    return before;
}

float own_height(struct box *b, float around_h) {
    const float h = b->given ? b->given : chosen_height(b, b->style->height, around_h);
    return h == NOTHING ? NOTHING : limited_height(b, h, around_h);
}

float keep_shape(struct box *b, int is_height, float size, float around_w, float around_h) {
    const struct style *s = b->style;
    if (!ratio_of(b) || (!is_height && own_height(b, around_h) != NOTHING))
        return size;
    const float most = is_height ? chosen_width(b, s->max_width, around_w) : chosen_height(b, s->max_height, around_h);
    const float least = is_height ? chosen_width(b, s->min_width, around_w) : chosen_height(b, s->min_height, around_h);
    size = most == NOTHING ? size : min2(size, is_height ? height_by_ratio(b, most) : width_by_ratio(b, most));
    return least == NOTHING ? size : max2(size, is_height ? height_by_ratio(b, least) : width_by_ratio(b, least));
}

// How wide it is because of its height. It isn't narrower than what's in it, if that can't be scrolled and the page doesn't want that.
static float shaped_width(struct box *b, float h) {
    const float w = width_by_ratio(b, h);
    return b->kind == REPLACED_BOX || b->style->min_width.kind != AUTO || is_scroller(b) ? w : max2(w, b->least);
}

// Limits like "max-height: fit-content".
static float limit_by_content(struct box *b, float h, float w, float around_w, float around_h) {
    const struct style *s = b->style;
    if (h == NOTHING || !(is_by_content(s->max_height) || is_by_content(s->min_height)))
        return h;
    const float inside = content_height(b, w, around_w, around_h);
    h = is_by_content(s->max_height) ? min2(h, inside) : h;
    return is_by_content(s->min_height) ? max2(h, inside) : h;
}

// Pictures, and what else has a size of its own. When only one side is known, the other one goes by its shape.
void replaced_size(struct box *b, float around_w, float around_h, float *width, float *height) {
    const struct style *s = b->style;
    const float before = set_high_around(around_h);
    const float ratio = ratio_of(b), least_h = chosen_height(b, s->min_height, around_h), most_h = chosen_height(b, s->max_height, around_h);
    float w = chosen_width(b, s->width, around_w), h = chosen_height(b, s->height, around_h);
    const int no_w = w == NOTHING, no_h = h == NOTHING;
    if (no_w && no_h) {
        if (b->natural_w != NOTHING)
            w = b->natural_w + across(b);
        if (b->natural_h != NOTHING)
            h = b->natural_h + upright(b);
        if (s->ratio && !s->ratio_auto && ratio && w != NOTHING)
            h = NOTHING;
        if (w == NOTHING)
            w = h != NOTHING && ratio ? width_by_ratio(b, h) : ratio && around_w != NOTHING ? around_w - side_margins(b) : 300 + across(b);
        if (h == NOTHING)
            h = ratio ? height_by_ratio(b, w) : 150 + upright(b);
        const float new_w = limited_width(b, w, around_w), new_h = limited_height(b, h, around_h);
        if (ratio && (new_w != w || new_h != h)) {
            // It keeps its shape, if the limits allow that. The one that's further over its limit decides.
            const float by_w = max2(w - across(b), 0.01f), by_h = max2(h - upright(b), 0.01f);
            const float scale_w = max2(new_w - across(b), 0) / by_w, scale_h = max2(new_h - upright(b), 0) / by_h;
            const int w_decides = new_h == h || (new_w != w && (scale_w < 1 || scale_h < 1 ? scale_w <= scale_h : scale_w >= scale_h));
            if (w_decides) {
                w = new_w;
                h = limited_height(b, height_by_ratio(b, w), around_h);
            } else {
                h = new_h;
                w = limited_width(b, width_by_ratio(b, h), around_w);
            }
        } else {
            w = new_w, h = new_h;
        }
    } else if (no_h) {
        w = limited_width(b, w, around_w);
        h = limited_height(b, ratio ? height_by_ratio(b, w) : (b->natural_h == NOTHING ? 150 : b->natural_h) + upright(b), around_h);
    } else if (no_w) {
        h = limited_height(b, h, around_h);
        w = limited_width(b, ratio ? width_by_ratio(b, h) : (b->natural_w == NOTHING ? 300 : b->natural_w) + across(b), around_w);
    } else {
        w = limited_width(b, w, around_w);
        h = most_h != NOTHING ? min2(h, most_h) : h;
        h = least_h != NOTHING ? max2(h, least_h) : h;
    }
    *width = snap(max2(w, across(b)));
    *height = snap(max2(h, upright(b)));
    set_high_around(before);
}

static float unknown_height(const struct box *b, float around_h);

static int goes_by_around(const struct box *b) {  // if its height is a part of the one around it
    const struct style *s = b->style;
    return page_age == OLD || b->is_anonymous || s->height.kind == STRETCH || length_has_part(s->height) || length_has_part(s->min_height) || length_has_part(s->max_height);
}

// How wide a box has to be, and how wide it would like to be. Both come from what's in it.
static void measure(struct box *b) {
    float least = 0, most = 0, w, h, sides = 0, least_across = 0, most_across = 0;  // the last two are for what goes across all columns
    const int has_columns = b->kind == FLOW_BOX && (b->style->columns || b->style->column_width.kind == FIXED);
    if (b->least != NOTHING && b->measured_given == b->given && (b->measured_high == high_around || !goes_by_around(b)))
        return;
    page_steps(1);
    b->measured_given = b->given, b->measured_high = high_around;
    if (b->kind == REPLACED_BOX) {
        const struct style *s = b->style;
        set_sides(b, NOTHING);
        w = b->natural_w != NOTHING ? b->natural_w : ratio_of(b) && b->natural_h != NOTHING ? b->natural_h * ratio_of(b) : 300;
        b->most = w + across(b);
        b->least = length_has_part(s->width) || length_has_part(s->max_width) ? across(b) : b->most;
        return;
    }
    struct box *const first = b->first;
    struct grid *const grid = b->grid;
    const int is_empty = b->style->apart & APART_WIDTH;
    float before[12];            // someone may be in the middle of using them
    memcpy(before, b->margin, sizeof before);
    set_sides(b, NOTHING);
    const float own_h = own_height(b, high_around), outer_h = high_around;
    set_high_around(own_h == NOTHING ? unknown_height(b, high_around) : max2(own_h - upright(b), 0));
    if (is_empty)
        b->first = NULL, b->grid = NULL;
    switch (is_empty && b->kind != GRID_BOX ? -1 : (int)b->kind) {
    case -1:
        break;
    case FLEX_BOX:
        least = flex_width(b, 0), most = flex_width(b, 1);
        break;
    case GRID_BOX:
        least = grid_width(b, 0), most = grid_width(b, 1);
        break;
    case TABLE_BOX:
        set_sides(b, NOTHING);
        least = table_width(b, 0), most = table_width(b, 1);
        break;
    default:
        if (b->has_lines) {
            measure_lines(b);
            least = b->lines->least, most = b->lines->most;
            break;
        }
        for (struct box *c = b->first; c; c = c->next) {
            if (is_out(c))
                continue;
            set_sides(c, NOTHING);
            w = content_width(c, 0) + side_margins(c), h = content_width(c, 1) + side_margins(c);
            if (has_columns && c->style->column_span == W_all && !is_loose(c)) {
                least_across = max2(least_across, w), most_across = max2(most_across, h);
                continue;
            }
            least = max2(least, w);
            if (c->style->clear != W_none)
                sides = 0;
            if (c->style->floats != W_none) {  // the next ones can stand next to it
                sides += h;
                most = max2(most, sides);
                continue;
            }
            most = max2(most, sides + h);
        }
    }
    b->first = first;
    b->grid = grid;
    if (is_empty && b->style->empty_width.kind != NONE)
        least = most = length_of(b->style->empty_width, 0);
    if (!is_empty && has_columns) {
        const float gap = b->style->column_gap.kind == AUTO ? b->style->font_size : length_of(b->style->column_gap, 0);
        const float wide = b->style->column_width.kind == FIXED ? b->style->column_width.px : 0;
        const int count = max2(b->style->columns, 1);
        least = max2(wide ? min2(least, wide) : least * count + gap * (count - 1), least_across);
        most = max2(max2(most, wide) * count + gap * (count - 1), most_across);
    }
    if (b->legend) {
        set_sides(b->legend, NOTHING);
        w = content_width(b->legend, 0) + side_margins(b->legend), h = content_width(b->legend, 1) + side_margins(b->legend);
        least = max2(least, w), most = max2(most, h);
    }
    set_sides(b, NOTHING);
    b->least = snap_up(least) + across(b);
    b->most = snap_up(max2(least, most)) + across(b);
    set_high_around(outer_h);
    for (int i = 0; i < 12; i++)
        if (before[i]) {
            memcpy(b->margin, before, sizeof before);
            break;
        }
}

float inside_width(struct box *b, int most) {
    const float h = ratio_of(b) ? own_height(b, high_around) : NOTHING;
    measure(b);
    return h != NOTHING ? shaped_width(b, h) : most ? b->most : b->least;
}

float fitting_width(struct box *b, float room) {
    const float least = inside_width(b, 0), most = b->kind == TABLE_BOX ? table_width(b, 2) + across(b) : inside_width(b, 1);
    return max2(least, min2(most, room));
}

float content_width(struct box *b, int most) {
    const struct style *s = b->style;
    float w, h;
    if (b->kind == REPLACED_BOX) {
        measure(b);
        set_sides(b, NOTHING);
        if (!most && (length_has_part(s->width) || length_has_part(s->max_width)))
            return b->least;
        replaced_size(b, NOTHING, high_around, &w, &h);
        return b->given && s->width.kind == AUTO && ratio_of(b) ? limited_width(b, width_by_ratio(b, own_height(b, high_around)), NOTHING) : w;
    }
    w = chosen_width(b, s->width, NOTHING);
    w = w == NOTHING ? inside_width(b, most) : w;
    return limited_width(b, s->width.kind == AUTO || is_by_content(s->width) ? keep_shape(b, 0, w, NOTHING, high_around) : w, NOTHING);
}

static float by_side(word way, float free) {  // how much of the free space comes first
    return way == W_center || way == W_space_around || way == W_space_evenly ? free / 2 : way == W_end || way == W_flex_end || way == W_right || way == W_self_end ? free : 0;
}

// How a block stands in the one around it, if it doesn't go from one side to the other.
static word block_way(const struct box *b) {
    const struct box *around = b->parent;
    const word own = b->style->justify_self;
    if (b->is_anonymous || !around || around->legend == b)
        return W_normal;
    return own != W_auto ? own : b->within ? W_normal : around->style->justify_items;
}

static int is_like_picture(const struct box *b) { return b->kind == REPLACED_BOX || b->kind == TABLE_BOX || b->centers; }

static int takes_all(const struct box *b) {  // it's as wide as there's room
    const word way = block_way(b);
    return b->style->width.kind == AUTO && (way == W_stretch || (way == W_normal && !is_like_picture(b)));
}

// Floats, boxes in lines and so on. They are as wide as what's in them, if they don't say something else.
float loose_width(struct box *b, float around_w, float around_h) {
    float w, h;
    if (b->kind == REPLACED_BOX) {
        replaced_size(b, around_w, around_h, &w, &h);
        return w;
    }
    const float before = set_high_around(around_h);
    w = chosen_width(b, b->style->width, around_w);
    w = w == NOTHING ? fitting_width(b, around_w - side_margins(b)) : w;
    w = b->style->width.kind == AUTO || is_by_content(b->style->width) ? keep_shape(b, 0, w, around_w, around_h) : w;
    w = limited_width(b, w, around_w);
    set_high_around(before);
    return w;
}

void lay_loose(struct box *b, float around_w, float around_h) {
    set_sides(b, around_w);
    layout(b, loose_width(b, around_w, around_h), NOTHING, 0, around_w, around_h);
}

static float block_width(struct box *b, float around_w, float around_h) {
    float w, h;
    if (!takes_all(b) && (is_like_picture(b) || b->style->width.kind == AUTO))
        return loose_width(b, around_w, around_h);
    const float before = set_high_around(around_h);
    w = chosen_width(b, b->style->width, around_w);
    if (w == NOTHING && ratio_of(b) && (h = own_height(b, around_h)) != NOTHING)
        w = inside_width(b, 0);
    w = max2(w == NOTHING ? around_w - side_margins(b) : w, across(b));
    w = b->style->width.kind == AUTO || is_by_content(b->style->width) ? keep_shape(b, 0, w, around_w, around_h) : w;
    w = limited_width(b, w, around_w);
    set_high_around(before);
    return w;
}

// Floats.
struct floating { float left, top, right, bottom; word side; };
static LIST(struct floating) floats;  // of all boxes that are being filled

static struct flow new_flow(void) {
    return (struct flow){ .first = floats.count, .last_top = NOTHING };
}

void flow_room(const struct flow *f, float y, float high, float *left, float *right) {
    for (size_t i = f->first; i < f->first + f->count; i++) {
        const struct floating *o = &floats.items[i];
        if (o->top >= y + high || o->bottom <= y || o->left >= o->right)
            continue;
        if (o->side == W_left)
            *left = max2(*left, o->right);
        else
            *right = min2(*right, o->left);
    }
}

float flow_next(const struct flow *f, float y) {
    float next = NOTHING;
    for (size_t i = f->first; i < f->first + f->count; i++) {
        const float bottom = floats.items[i].bottom;
        if (bottom > y && floats.items[i].top <= y && (next == NOTHING || bottom < next))
            next = bottom;
    }
    return next;
}

float flow_bottom(const struct flow *f, word sides) {
    float bottom = NOTHING;
    for (size_t i = f->first; i < f->first + f->count; i++)
        if (sides != (floats.items[i].side == W_left ? W_right : W_left))
            bottom = max2(bottom, floats.items[i].bottom);
    return bottom;
}

void place_float(struct box *b, struct flow *f, float x, float y, float w, float around_h, float least_y) {
    lay_loose(b, w, around_h);
    const float wide = b->w + side_margins(b), high = b->h + b->margin[TOP] + b->margin[BOTTOM];
    float top = max2(least_y, f->last_top), left, right;
    if (b->style->clear != W_none)
        top = max2(top, flow_bottom(f, b->style->clear));
    for (;;) {
        left = x, right = x + w;
        flow_room(f, top, 1 / 64.0f, &left, &right);
        const float next = wide > right - left + 0.02f && (left > x || right < x + w) ? flow_next(f, top) : NOTHING;
        if (next == NOTHING)
            break;
        top = next;
    }
    left = b->style->floats == W_left ? left : right - wide;
    b->x = left + b->margin[LEFT] - x;
    b->y = top + b->margin[TOP] - y;
    floats.count = f->first + f->count;
    ADD(&floats) = (struct floating){ left, top, left + wide, top + high, b->style->floats };
    f->count++;
    f->last_top = top;
}

// Blocks. Margins that touch each other become one, even those of a block and the first one in it.
static void add_margin(struct strut *s, float margin) {
    s->most = max2(s->most, margin);
    s->least = min2(s->least, margin);
}

static float sum(struct strut s) {
    return s.most + s.least;
}

static float unknown_height(const struct box *b, float around_h);

// Adds all margins that touch the one at the top of a block. Returns 1 if the one at its bottom touches them, too, because it's empty,
// and 2 if it only has floats. Without the margins, it would begin at y in the flow.
static const struct box FLEETING *in_columns;  // the box with columns whose inside is laid out now
static float columns_w;          // and how wide it is, without its border
static int has_across;           // something in it goes across all columns
static float across_h;           // how high all of that is

static int goes_across(const struct box *b) { return in_columns && b && b->style->column_span == W_all && b->own_flow && !is_loose(b) && b->kind != INLINE_BOX; }

static const struct box *in_flow_of(const struct box *b) {  // the first box in it that stands between the others
    const struct box *c = b->has_lines ? NULL : b->first;
    while (c && is_loose(c))
        c = c->next;
    return c;
}

static int margins_at_top(struct box *b, const struct flow *f, float around, float around_h, float y, struct strut *s) {
    const struct style *style = b->style;
    const float h = chosen_height(b, style->height, around_h), least = chosen_height(b, style->min_height, around_h);
    page_steps(1);
    set_sides(b, around);
    add_margin(s, b->margin[TOP]);
    if (b->own_flow || b->border[TOP] || b->padding[TOP] || (b->has_lines && !has_no_lines(b)))
        return 0;
    int seen_float = 0, is_empty;
    if (in_columns && !holds_away(style) && goes_across(in_flow_of(b)))
        return 0;
    for (struct box *c = b->has_lines ? NULL : b->first; c; c = c->next) {
        seen_float |= !is_out(c) && c->style->floats != W_none;
        if (is_out(c) || c->style->floats != W_none)
            continue;
        if ((c->style->clear != W_none && (seen_float || flow_bottom(f, c->style->clear) > y + sum(*s)))
            || !(is_empty = margins_at_top(c, f, block_width(b, around, NOTHING) - across(b), h == NOTHING ? unknown_height(b, around_h) : max2(h - upright(b), 0), y, s)))
            return 0;
        seen_float |= is_empty == 2;
        add_margin(s, c->margin[BOTTOM]);
    }
    return b->border[BOTTOM] || b->padding[BOTTOM] || (h != NOTHING && h > 0) || (least != NOTHING && least > 0) || b->marker || style->ratio ? 0 : 1 + seen_float;
}

// Where it goes from left to right in the room that it has. Margins that are "auto" take what's free.
static float block_x(const struct box *b, const struct style *around, float room) {
    const int auto_left = b->style->margin[LEFT].kind == AUTO, auto_right = b->style->margin[RIGHT].kind == AUTO;
    const float free = room - b->w - side_margins(b), left = max2(free, 0);
    const float start = b->margin[LEFT] + (around->direction == W_rtl ? min2(free, 0) : 0);  // what's too wide sticks out on the left there
    const word way = block_way(b);
    if (auto_left)
        return start + (auto_right ? left / 2 : left);
    if (auto_right)
        return start;
    if (way != W_normal) {
        const word by = way == W_self_start || way == W_self_end ? b->style->direction : around->direction;
        const int turns = by == W_rtl && way != W_left && way != W_right;
        const float part = by_side(way, 1);
        return b->margin[LEFT] + (is_safe(b->parent, b, 0) ? left : free) * (turns ? 1 - part : part);
    }
    if (around->text_align == W__webkit_center)
        return start + left / 2;
    return start + (around->text_align == W__webkit_right || around->direction == W_rtl ? left : 0);
}

static float lay_inside(struct box *b, struct flow *f, float x, float y, float h, int is_open, struct strut *under);

// What the heights of the parts in a box go by if they're in percent, and nobody chose a height for the box.
static float unknown_height(const struct box *b, float around_h) {
    if (b->is_anonymous && b->kind == FLOW_BOX && b->parent && b->parent->kind == FLOW_BOX)
        return around_h;
    if (page_age != OLD || around_h == NOTHING)
        return NOTHING;
    return around_h - (b->node && node_is(b->node, W_body) ? upright(b) + b->margin[TOP] + b->margin[BOTTOM] : 0);
}

// How high it is if what's in it doesn't count. The rows that a grid has anyway do.
static float empty_height(struct box *b) {
    struct box empty = *b;
    float high = length_of(b->style->empty_height, 0);
    if (high == NOTHING && b->kind == GRID_BOX) {
        empty.first = NULL, empty.grid = NULL;
        high = layout_grid(&empty, max2(b->w - across(b), 0), NOTHING, 0);
    }
    return max2(high, 0);
}

// A block that shares its floats and margins with what's around it.
static void lay_block(struct box *b, struct flow *f, float x, float y, float around_h) {
    float h = chosen_height(b, b->style->height, around_h);
    struct strut under = { 0 };
    h = h == NOTHING ? NOTHING : limit_by_content(b, limited_height(b, h, around_h), b->w, b->w, around_h);
    b->base = b->last_base = NOTHING;
    const float shaped = h == NOTHING && ratio_of(b) ? height_by_ratio(b, b->w) : NOTHING;
    const float inner_h = h != NOTHING ? max2(h - upright(b), 0) : shaped != NOTHING ? shaped - upright(b) : unknown_height(b, around_h);
    const float before = across_h, inside = lay_inside(b, f, x, y, inner_h, !b->border[TOP] && !b->padding[TOP], &under);
    const int is_empty = b->style->apart & APART_HEIGHT;
    h = h == NOTHING ? NOTHING : h + across_h - before;  // that doesn't take any of its height
    const int is_closed = h != NOTHING || b->border[BOTTOM] || b->padding[BOTTOM] || is_empty || shaped != NOTHING;
    float natural = (is_empty ? empty_height(b) : max2(inside + (is_closed && shaped == NOTHING ? sum(under) : 0), 0)) + upright(b);
    if (shaped != NOTHING)
        natural = b->style->min_height.kind == AUTO ? max2(shaped, natural) : shaped;
    b->h = snap(h != NOTHING ? h : limited_height(b, natural, around_h));
    b->under = is_closed || fabsf(b->h - natural) > 0.02f ? (struct strut){ 0 } : under;
    add_margin(&b->under, b->margin[BOTTOM]);
}

// A block that floats can't reach into. If there are some, it goes next to them, or below if there's not enough room.
static float lay_beside(struct box *b, const struct style *around, struct flow *f, float x, float y, float w, float around_h) {
    for (;;) {
        float left = x, right = x + w, high = 1 / 64.0f;
        flow_room(f, y, high, &left, &right);
        for (int again = 0;; again++) {
            const int is_free = left <= x && right >= x + w;
            const float from = max2(left, x + max2(b->margin[LEFT], 0)), to = min2(right, x + w - max2(b->margin[RIGHT], 0));
            const int fits = !takes_all(b) && b->style->width.kind == AUTO && (b->kind == TABLE_BOX || !is_like_picture(b));
            const float wide = is_free ? block_width(b, w, around_h) : takes_all(b) ? limited_width(b, max2(to - from, across(b)), w)
                               : fits ? limited_width(b, fitting_width(b, to - from), w) : block_width(b, w, around_h);
            // Its margin at the end doesn't count then, and the one at the start only if there's a float at its end.
            const float room = around->direction == W_rtl ? (left > x ? to : right) - left : right - (right < x + w ? from : left);
            const float next = is_free || (wide <= room + 0.02f && room >= 0) ? NOTHING : flow_next(f, y);
            if (next != NOTHING) {
                y = next;
                break;
            }
            layout(b, wide, NOTHING, 0, w, around_h);
            const float old_left = left, old_right = right;
            flow_room(f, y, max2(b->h, high), &left, &right);  // maybe there are more further down
            if ((left == old_left && right == old_right) || again > 4) {
                b->x = is_free ? block_x(b, around, w) : block_way(b) != W_normal ? left - x + block_x(b, around, right - left)
                       : around->direction == W_rtl ? to - x - b->w : max2(left - x, block_x(b, around, right - x));
                if (!is_free && b->style->margin[LEFT].kind == AUTO)
                    b->x = from - x + max2(to - from - b->w, 0) / (b->style->margin[RIGHT].kind == AUTO ? 2 : 1);
                return y;
            }
        }
    }
}

// A block that goes across all columns stands there for itself: its margins touch no others. Returns where it ends.
static float lay_across(struct box *b, float x, float y, float around_h) {
    set_sides(b, columns_w);
    b->w = block_width(b, columns_w, around_h);
    layout(b, b->w, NOTHING, 0, columns_w, around_h);
    b->x = block_x(b, in_columns->style, columns_w) + x;
    b->y = y;
    b->goes_across = 1;
    has_across = 1;
    across_h += b->h;
    return y + b->h;
}

static float lay_blocks(struct box *b, struct flow *f, float x, float y, float w, float h, int is_open, struct strut *under) {
    float pos = 0;               // where the last block ends
    struct strut margins = { 0 };  // since then
    int stays_in = 0;            // 1 if they can't reach out of this box at its end
    const float left = b->border[LEFT] + b->padding[LEFT], top = b->border[TOP] + b->padding[TOP];
    for (struct box *c = b->first; c; c = c->next) {
        page_steps(1);
        const float here = is_open ? 0 : pos + sum(margins);
        if (is_out(c)) {         // this is where it would be if it didn't have a place of its own
            float from = x, to = x + w;
            if (c->style->was_inline)
                flow_room(f, y + here, 1 / 64.0f, &from, &to);
            c->x = left + (b->style->direction == W_rtl && c->style->was_inline ? to : from) - x;
            c->y = top + here;
            continue;
        }
        if (c->style->floats != W_none) {
            place_float(c, f, x, y, w, h, y + here);
            c->x += left;
            c->y += top;
            continue;
        }
        if (goes_across(c)) {
            pos = lay_across(c, left - x + in_columns->border[LEFT] + in_columns->padding[LEFT], top + here, h) - top;
            b->base = b->base == NOTHING && c->base != NOTHING ? c->y + c->base : b->base;
            margins = (struct strut){ 0 };
            is_open = stays_in = 0;
            continue;
        }
        struct strut all = margins;
        const int is_empty = margins_at_top(c, f, w, h, y + pos, &all);
        const float bottom = c->style->clear == W_none ? NOTHING : flow_bottom(f, c->style->clear);
        float at = is_open ? 0 : pos + sum(all);
        const int is_cleared = bottom != NOTHING && bottom - y > at;
        if (is_cleared)
            at = bottom - y;
        if (c->own_flow) {
            at = lay_beside(c, b->style, f, x, y + at, w, h) - y;
            c->under = (struct strut){ 0 };
            add_margin(&c->under, c->margin[BOTTOM]);
        } else {
            c->w = block_width(c, w, h);
            c->x = block_x(c, b->style, w);
            lay_block(c, f, x + c->x, y + at, h);
        }
        c->x += left;
        c->y = top + at;
        if (c->base != NOTHING && b->base == NOTHING)
            b->base = c->y + c->base;
        if (c->last_base != NOTHING && c->kind != TABLE_BOX)  // only the line around it asks for that one, and tables don't count there
            b->last_base = c->y + c->last_base;
        if (is_empty) {
            add_margin(&all, c->margin[BOTTOM]);
            margins = all;
            // Floats part it from the margins before it, which then stay in this box. In other browsers, they do that even if they
            // end long before, as long as that's not above this box.
            if (is_cleared || (bottom != NOTHING && y - top + sum(all) < bottom)) {
                margins = (struct strut){ 0 };
                margins_at_top(c, f, w, h, y + pos, &margins);
                add_margin(&margins, c->margin[BOTTOM]);
                pos = at - sum(margins);
                is_open = 0;
                stays_in = 1;
            }
            continue;
        }
        pos = at + c->h;
        margins = c->under;
        is_open = stays_in = 0;
    }
    *under = is_open || stays_in ? (struct strut){ 0 } : margins;
    return stays_in ? pos + sum(margins) : pos;
}

// "line-clamp: 3" only shows the first three lines, even if they are in blocks inside. Returns where the last one ends, or NOTHING.
static float clamp(struct box *b, int *lines) {
    if (b->has_lines) {
        for (size_t i = 0; b->lines && i < b->lines->count; i++)
            if (!--*lines) {
                b->clamped = i + 1;
                return b->lines->items[i].y + b->lines->items[i].h;
            }
        return NOTHING;
    }
    for (struct box *c = b->first; c; c = c->next) {
        const float end = is_out(c) || c->own_flow || c->kind != FLOW_BOX ? NOTHING : clamp(c, lines);
        if (end != NOTHING)
            return c->y + end;
    }
    return NOTHING;
}

static float lay_columns(struct box *b, float w, float most_h, float h);

static float line_up(const struct style *s) {  // from the top of an empty line to where its letters stand
    return floorf((line_height_of(s) - letters_up(s) - letters_down(s)) / 2) + letters_up(s);
}

// What's in a box. Its border begins at x, y in the flow, and what's in it can go by the height h. If the box is open,
// the margins at the top were already counted by the one around it. Returns how high it all is, without the last margins.
static float lay_inside(struct box *b, struct flow *f, float x, float y, float h, int is_open, struct strut *under) {
    const float w = b->w - across(b);
    x += b->border[LEFT] + b->padding[LEFT];
    y += b->border[TOP] + b->padding[TOP];
    float inside;
    const struct box *before = in_columns;
    *under = (struct strut){ 0 };
    if (b != in_columns && holds_away(b->style))
        in_columns = NULL;           // nothing in it goes across all columns
    if (b->has_lines)
        inside = layout_lines(b, f, x, y, w, h);
    else
        inside = lay_blocks(b, f, x, y, w, h, is_open, under);
    in_columns = before;
    if (b->marker && !inside && b->base == NOTHING) {  // an empty item of a list still has its mark
        const struct style *s = b->style;
        inside = line_height_of(s);
        b->base = b->border[TOP] + b->padding[TOP] + line_up(s);
    }
    if (b->marker) {
        const float up = max2(line_up(b->marker->style), b->marker->h), more = up - (b->base - b->border[TOP] - b->padding[TOP]);
        if (b->base != NOTHING && more > 0.02f) {  // a high mark needs its room, too
            push_down(b, more);
            b->down -= more;         // this isn't about where it stands in its box
            inside += more;
        }
        float from = x, to = x + w;
        flow_room(f, y - b->border[TOP] - b->padding[TOP] + (b->base == NOTHING ? 0 : b->base - letters_up(b->marker->style)), 1 / 64.0f, &from, &to);
        b->marker->side = b->style->direction == W_rtl ? to - x - w : from - x;
    }
    if (b->style->line_clamp && b->style->display == W__webkit_box) {
        int lines = b->style->line_clamp;
        const float end = clamp(b, &lines);
        inside = end == NOTHING ? inside : end - b->border[TOP] - b->padding[TOP];
    }
    return inside;
}

static float title_room(const struct box *b) {  // how much a title takes from what's inside
    const struct box *l = b->legend;
    return l ? max2(l->y + l->h + l->margin[BOTTOM] - b->border[TOP], 0) : 0;
}

// The title of a fieldset sits on its border.
static void lay_legend(struct box *b, float w) {
    struct box *legend = b->legend;
    if (!legend)
        return;
    lay_loose(legend, w, NOTHING);
    const struct style *s = legend->style;
    const float border = b->border[TOP], x = block_x(legend, b->style, w), left = max2(w - x - legend->w - legend->margin[RIGHT], 0);
    const word align = s->text_align;  // it also stands where its text does
    const int has_place = s->margin[LEFT].kind == AUTO || s->margin[RIGHT].kind == AUTO || left <= 0;
    legend->x = b->border[LEFT] + b->padding[LEFT] + x + (has_place ? 0 : align == W_center || align == W__webkit_center ? left / 2
                                                          : align == W_right || align == W_end || align == W__webkit_right ? left : 0);
    legend->y = max2(border - legend->h, 0) / 2;
    b->down = max2(legend->h - border, 0) / 2;     // the border begins here
}

static void move_down(struct box *b, float by) {
    if (b->kind == INLINE_BOX) {
        for (struct box *c = b->first; c; c = c->next)
            move_down(c, by);
    } else {
        b->y += by;
    }
}

void push_down(struct box *b, float by) {
    if (!by)
        return;
    for (struct box *c = b->first; c; c = c->next)
        move_down(c, by);
    for (size_t i = 0; b->has_lines && b->lines && i < b->lines->piece_count; i++)
        b->lines->pieces[i].y += by;
    for (size_t i = 0; b->has_lines && b->lines && i < b->lines->count; i++)
        b->lines->items[i].y += by;
    for (int i = 0; b->rules && i < b->rule_count; i++)
        b->rules[i].y += by;
    b->base = b->base == NOTHING ? NOTHING : b->base + by;
    b->last_base = b->last_base == NOTHING ? NOTHING : b->last_base + by;
    b->down += by;
}

// Whether something in it gets another size if the box gets another height.
static int goes_by_height(const struct box *b) {
    for (const struct box *c = b->first; c; c = c->next) {
        if (c->kind == TEXT_BOX || is_out(c))
            continue;
        const struct style *s = c->style;
        if (length_has_part(s->height) || length_has_part(s->min_height) || length_has_part(s->max_height) || s->height.kind == STRETCH)
            return 1;
        if ((c->kind == INLINE_BOX || (page_age == OLD && c->kind == FLOW_BOX)) && goes_by_height(c))
            return 1;
    }
    return 0;
}

static void center_inside(struct box *b) {
    const float free = b->h - b->known.inside;
    const word way = b->centers ? W_space_around : b->kind == FLOW_BOX && !b->is_anonymous ? b->style->align_content : W_normal;
    const int stays_in = b->style->safe & SAFE_CONTENT << 1 || way == W_space_around || way == W_space_evenly;
    if (!b->legend)              // with a title, `down` is where the border begins
        push_down(b, by_side(way, stays_in ? max2(free, 0) : free) - b->down);
}

static int is_known(struct box *b, float w, float h, int h_counts, float around_w, float around_h) {
    if (!b->known.is_set || b->known.w != w || b->known.around_w != around_w || b->known.around_h != around_h)
        return 0;
    if (b->known.h == h && b->known.h_counts == h_counts)
        return 1;
    if (h == NOTHING || (b->kind != FLOW_BOX && b->kind != CELL_BOX) || b->style->columns || b->style->column_width.kind == FIXED || goes_by_height(b))
        return 0;
    b->h = h;
    b->known.h = h, b->known.h_counts = h_counts;
    center_inside(b);
    return 1;
}

void layout(struct box *b, float w, float h, int h_counts, float around_w, float around_h) {
    const size_t before = left_out;
    const float asked = h;
    const int asked_counts = h_counts;
    static int FLEETING depth;
    set_sides(b, around_w);
    b->w = w;
    if (is_known(b, w, h, h_counts, around_w, around_h))
        return;
    page_steps(10);
    b->base = b->last_base = NOTHING;
    b->down = 0;
    if (b->kind == REPLACED_BOX) {
        if (h == NOTHING) {
            float own_w;
            replaced_size(b, around_w, around_h, &own_w, &h);
            if (fabsf(own_w - w) > 0.02f && ratio_of(b) && chosen_height(b, b->style->height, around_h) == NOTHING)
                h = limited_height(b, height_by_ratio(b, w), around_h);
        }
        b->h = snap(h);
        field_lines(b);
        return;
    }
    if (++depth > 400) {         // so many boxes in each other can't be shown anyway
        depth--;
        b->h = 0;
        return;
    }
    if (h == NOTHING) {
        h = chosen_height(b, b->style->height, around_h);
        h = h == NOTHING ? NOTHING : limit_by_content(b, limited_height(b, h, around_h), w, around_w, around_h);
        h_counts = 1;
    }
    const float inner_w = max2(w - across(b), 0);
    lay_legend(b, inner_w);
    const float title = title_room(b), down = b->down, sides = upright(b) + title;
    const float by_ratio = h == NOTHING && ratio_of(b) ? height_by_ratio(b, w) : NOTHING;
    float inside, inner_h = h != NOTHING ? h_counts ? max2(h - sides, 0) : NOTHING : by_ratio != NOTHING ? by_ratio - sides : NOTHING;
    if (h == NOTHING && inner_h == NOTHING && b->kind != CELL_BOX)
        inner_h = unknown_height(b, around_h);
    const float most = max2(limited_height(b, 1e9f, around_h) - sides, 0);
    const float least = min2(max2(max2(limited_height(b, 0, around_h), by_ratio) - sides, 0), most);
    switch (b->kind) {
    case FLEX_BOX:
        inside = layout_flex(b, inner_w, h == NOTHING ? NOTHING : max2(h - sides, 0), inner_h, least, most);
        break;
    case GRID_BOX:
        inside = layout_grid(b, inner_w, h == NOTHING ? NOTHING : max2(h - sides, 0), least);
        break;
    case TABLE_BOX:
        inside = layout_table(b, inner_w, h == NOTHING ? NOTHING : max2(h - sides, 0), least);
        h = max2(h == NOTHING ? 0 : h, inside + sides);
        break;
    default: {
        struct flow f = new_flow();
        struct strut under;
        if (b->style->columns || b->style->column_width.kind == FIXED) {
            inside = lay_columns(b, inner_w, h == NOTHING ? limited_height(b, 1e9f, around_h) - sides : h - sides, inner_h);
            break;
        }
        const struct box *before_columns = in_columns;
        in_columns = NULL;           // what goes across all of them has to be in the same flow
        inside = lay_inside(b, &f, 0, 0, inner_h, 0, &under);
        in_columns = before_columns;
        inside = max2(max2(inside + sum(under), 0), flow_bottom(&f, W_both) - b->border[TOP] - b->padding[TOP]);
        floats.count = f.first;
    }
    }
    push_down(b, title);
    b->down = b->legend ? down : b->down;
    const float natural = b->style->apart & APART_HEIGHT ? empty_height(b) + sides : inside + sides;
    b->h = snap(h != NOTHING ? h : limited_height(b, by_ratio == NOTHING ? natural : is_scroller(b) || b->style->min_height.kind != AUTO ? by_ratio
                              : max2(natural, by_ratio), around_h));
    b->known.inside = natural;
    b->reach_bottom = scrolls(b) ? inside + sides - b->border[BOTTOM] : inside + sides;
    if (b->style->apart & APART_PLACES)
        b->base = b->last_base = NOTHING;
    center_inside(b);
    if (b->style->appearance != W_none)
        field_lines(b);          // a box to check that has parts of its own
    b->known.w = b->w = w, b->known.h = asked, b->known.h_counts = asked_counts, b->known.around_w = around_w, b->known.around_h = around_h;
    b->known.is_set = left_out == before;
    depth--;
}

float natural_height(struct box *b, float w, float around_w, float around_h) {
    if (!b->natural.is_set || b->natural.w != w || b->natural.around_w != around_w || b->natural.around_h != around_h) {
        const size_t before = left_out;
        measuring++;
        layout(b, w, NOTHING, 0, around_w, around_h);
        measuring--;
        left_out = before;
        b->natural.w = w, b->natural.around_w = around_w, b->natural.around_h = around_h;
        b->natural.h = b->h, b->natural.inside = b->kind == REPLACED_BOX ? b->h : b->known.inside, b->natural.base = b->base, b->natural.last_base = b->last_base;
        b->natural.is_set = 1;
    }
    b->base = b->natural.base, b->last_base = b->natural.last_base;
    return b->natural.h;
}

float content_height(struct box *b, float w, float around_w, float around_h) {
    const struct style *const s = b->style;
    if (b->kind == REPLACED_BOX || chosen_height(b, s->height, around_h) == NOTHING) {
        natural_height(b, w, around_w, around_h);
        return b->natural.inside;
    }
    if (!b->content.is_set || b->content.w != w || b->content.around_w != around_w || b->content.around_h != around_h) {
        struct style silent = *s;
        silent.height = silent.min_height = (struct length){ .kind = AUTO };
        silent.max_height = (struct length){ .kind = NONE };
        b->style = &silent;
        b->natural.is_set = b->known.is_set = 0;
        natural_height(b, w, around_w, around_h);
        b->style = s;
        b->natural.is_set = b->known.is_set = 0;
        b->content.w = w, b->content.around_w = around_w, b->content.around_h = around_h, b->content.inside = b->natural.inside;
        b->content.is_set = 1;
    }
    return b->content.inside;
}

// Several columns, if there's room for them.
static float lay_columns(struct box *b, float w, float most_h, float h) {
    const struct style *s = b->style;
    const float gap = s->column_gap.kind == AUTO ? s->font_size : max2(length_of(s->column_gap, w), 0), whole = b->w;
    const float wide = s->column_width.kind == FIXED ? max2(s->column_width.px, 1) : 0;
    int count = wide ? max2(1, floorf((w + gap) / (wide + gap))) : s->columns;
    count = s->columns ? min2(count, s->columns) : count;
    const float each = max2((w - gap * (count - 1)) / count, 0), before_w = columns_w, before_h = across_h;
    const struct box *before = in_columns;
    const int had_across = has_across;
    struct flow f = new_flow();
    struct strut under;
    b->w = each + across(b);
    b->rule_count = 0;
    in_columns = b, columns_w = w, has_across = 0;
    const float in_flow = lay_inside(b, &f, 0, 0, h, 0, &under) + sum(under);
    float inside = max2(in_flow, flow_bottom(&f, W_both) - b->border[TOP] - b->padding[TOP]);
    floats.count = f.first;
    b->w = whole;
    if (inside > 0 && (count > 1 || has_across || inside > most_h))
        inside = cut_into_columns(b, in_flow, count, each, gap, max2(most_h, 0));
    in_columns = before, columns_w = before_w, has_across = had_across, across_h = before_h;
    return inside;
}

// What comes in the end: where everything is on the page, and the boxes that have a place of their own.
struct around { float x, y, w, h; };  // what "position: absolute" goes by: the inside of the borders of a box

static struct around inside_of(const struct box *b) {
    const float top = b->border[TOP] + title_room(b);
    return (struct around){ b->page_x + b->border[LEFT], b->page_y + top, b->w - b->border[LEFT] - b->border[RIGHT], b->h - top - b->border[BOTTOM] };
}

static float inset(const struct style *s, int side, float whole) {
    const float length = length_of(s->inset[side], whole);
    return length == NOTHING ? NOTHING : snap(length);
}

// Where a box is that doesn't say it: where it would be without a position, or `way` between `start` and `end`.
struct free { float start, end; word way; };

static struct free free_place(const struct box *b, const struct box *parent, float start, float end, float whole, int is_down) {
    const struct style *p = parent->style;
    if (box_is_above(b))
        return (struct free){ 0, whole, W_start };
    if (parent->kind == GRID_BOX)
        return (struct free){ start, end, align_in(parent, b, is_down) };
    const word way = is_down || b->style->was_inline ? W_normal : block_way(b);
    if (parent->kind != FLEX_BOX && way == W_normal && !is_down && p->direction == W_rtl)
        return (struct free){ 0, b->style->was_inline ? start : end, W_end };
    if (parent->kind != FLEX_BOX)
        return way == W_normal ? (struct free){ start, whole, W_start } : (struct free){ start, end, way };
    // In a flex box, it's where it would be as the only item.
    const int is_upright = p->flex_direction == W_column || p->flex_direction == W_column_reverse;
    const int is_back = p->flex_direction == W_row_reverse || p->flex_direction == W_column_reverse;
    const word main = p->justify_content, side = b->style->align_self == W_auto ? p->align_items : b->style->align_self;
    return (struct free){ start, end, is_down != is_upright ? side : !is_back || main == W_center ? main : main == W_flex_end ? W_start : W_end };
}

static float free_room(struct free f, float whole) {  // how big it can get there
    const float middle = (f.start + f.end) / 2, part = by_side(f.way, 1);
    return part == 0 ? whole - f.start : part == 1 ? f.end : 2 * min2(middle, whole - middle);
}

static void lay_away(struct box *b, const struct box *parent, struct around a) {
    const struct style *s = b->style;
    float start_x = parent->page_x + b->x + b->move_x - a.x, start_y = parent->page_y + b->y + b->move_y - a.y;
    float end_x = start_x + parent->w - across(parent), end_y = start_y + parent->h - upright(parent);
    b->move_x = b->move_y = 0;
    if (parent->kind == GRID_BOX && parent->grid && !box_is_above(b) && ((s->position == W_absolute && parent->style->position != W_static) || holds_away(parent->style))) {
        const struct area field = grid_field(parent, b);
        a = inside_of(parent);
        a = (struct around){ a.x + field.x, a.y + field.y, field.wide, field.high };
        start_x = start_y = 0, end_x = a.w, end_y = a.h;
    }
    const struct free free_w = free_place(b, parent, start_x, end_x, a.w, 0), free_h = free_place(b, parent, start_y, end_y, a.h, 1);
    set_sides(b, a.w);
    const float left = inset(s, LEFT, a.w), right = inset(s, RIGHT, a.w), top = inset(s, TOP, a.h), bottom = inset(s, BOTTOM, a.h);
    const int free_x = left == NOTHING && right == NOTHING;
    const float ends = b->margin[TOP] + b->margin[BOTTOM];
    const float room = (free_x ? free_room(free_w, a.w) : a.w - (left == NOTHING ? 0 : left) - (right == NOTHING ? 0 : right)) - side_margins(b);
    const int fills = b->kind != TABLE_BOX && (b->kind != REPLACED_BOX || is_field_box(b));
    const int fills_x = fills && left != NOTHING && right != NOTHING
                        && (s->justify_self == W_auto || s->justify_self == W_normal || s->justify_self == W_stretch);
    const int fills_y = fills && top != NOTHING && bottom != NOTHING
                        && (s->align_self == W_auto || s->align_self == W_normal || s->align_self == W_stretch) && s->height.kind == AUTO;
    float w, h = NOTHING;
    if (b->kind == REPLACED_BOX) {
        replaced_size(b, a.w, a.h, &w, &h);
        if (fills_x && s->width.kind == AUTO)
            w = limited_width(b, max2(room, across(b)), a.w);
        if (fills_y)
            h = limited_height(b, max2(a.h - top - bottom - ends, upright(b)), a.h);
    } else {
        const float before = set_high_around(a.h);
        h = chosen_height(b, s->height, a.h);
        const int says_height = h != NOTHING;
        if (h == NOTHING && fills_y && !(ratio_of(b) && (s->width.kind != AUTO || fills_x)))
            h = max2(a.h - top - bottom - ends, upright(b));
        h = h == NOTHING ? NOTHING : limited_height(b, h, a.h);
        b->given = h == NOTHING ? 0 : h;
        w = chosen_width(b, s->width, a.w);
        if (w == NOTHING && ratio_of(b) && h != NOTHING && (says_height || left == NOTHING || right == NOTHING))
            w = inside_width(b, 0);
        if (w == NOTHING)
            w = fills_x ? max2(room, across(b)) : fitting_width(b, room);
        w = s->width.kind == AUTO || is_by_content(s->width) ? keep_shape(b, 0, w, a.w, a.h) : w;
        w = limited_width(b, w, a.w);
        h = limit_by_content(b, h, w, a.w, a.h);
        set_high_around(before);
    }
    layout(b, snap(w), h, 1, a.w, a.h);

    float x = left != NOTHING ? left : free_w.start + by_side(free_w.way, free_w.end - free_w.start - b->w - side_margins(b));
    float y = top != NOTHING ? top : free_h.start + by_side(free_h.way, free_h.end - free_h.start - b->h - ends);
    if (left == NOTHING && right != NOTHING)
        x = a.w - right - b->w - side_margins(b);
    if (top == NOTHING && bottom != NOTHING)
        y = a.h - bottom - b->h - ends;
    const float rest_x = a.w - left - right - b->w - side_margins(b), rest_y = a.h - top - bottom - b->h - ends;
    if (left != NOTHING && right != NOTHING) {
        const int auto_left = s->margin[LEFT].kind == AUTO, auto_right = s->margin[RIGHT].kind == AUTO, is_rtl = parent->style->direction == W_rtl;
        const float half = rest_x > 0 ? rest_x / 2 : is_rtl ? rest_x : 0;
        b->margin[LEFT] += !auto_left ? 0 : auto_right ? half : rest_x;
        b->margin[RIGHT] += !auto_right ? 0 : auto_left ? rest_x - half : rest_x;
        const int is_back = is_rtl && (s->justify_self == W_auto || s->justify_self == W_normal || s->justify_self == W_stretch);
        x += auto_left || auto_right ? 0 : is_back ? rest_x : by_side(s->justify_self, rest_x);
    }
    if (top != NOTHING && bottom != NOTHING) {
        const int auto_top = s->margin[TOP].kind == AUTO, auto_bottom = s->margin[BOTTOM].kind == AUTO;
        b->margin[TOP] += !auto_top ? 0 : auto_bottom ? rest_y / 2 : rest_y;
        b->margin[BOTTOM] += !auto_bottom ? 0 : auto_top ? rest_y / 2 : rest_y;
        y += auto_top || auto_bottom ? 0 : by_side(s->align_self, rest_y);
    }
    b->x = snap(a.x + x + b->margin[LEFT] - parent->page_x);
    b->y = snap(a.y + y + b->margin[TOP] - parent->page_y);
}

static float inside_height(const struct box *b) {  // for percentages: only if something else than what's in it decides that
    if ((b->is_anonymous || b->stays_whole) && b->kind == FLOW_BOX && b->parent)
        return inside_height(b->parent);
    return b->style->height.kind == AUTO && !(b->known.h_counts && b->known.h != NOTHING) ? NOTHING : b->h - upright(b);
}

static void set_move(struct box *b, float w, float h) {  // position: relative
    const struct style *s = b->style;
    if (s->position != W_relative)
        return;
    const float left = inset(s, LEFT, w), right = inset(s, RIGHT, w), top = inset(s, TOP, h), bottom = inset(s, BOTTOM, h);
    b->move_x += left != NOTHING && !(right != NOTHING && b->parent && b->parent->style->direction == W_rtl) ? left : right != NOTHING ? -right : 0;
    b->move_y += top != NOTHING ? top : bottom != NOTHING ? -bottom : 0;
}

const struct box *lines_around(const struct box *b) {
    const struct box *in = b->kind == TEXT_BOX || b->kind == INLINE_BOX ? b->parent : NULL;
    while (in && !in->has_lines)
        in = in->parent;
    return in;
}

// What goes by an inline box has the room from its start on the first line to its end on the last one.
static struct around inside_inline(const struct box *b) {
    const struct box *first = b->within ? b->within : b, *last = first;
    float x[2], y[2];
    while (last->goes_on)
        last = last->goes_on;
    for (int i = 0; i < 2; i++) {
        const struct box *own = i ? last : first, *l = lines_around(own);
        const struct lines *lines = l->lines;
        const uint32_t at = i ? own->last_piece : own->first_piece;
        x[i] = l->is_anonymous && l->parent ? l->parent->page_x + l->x : l->page_x;
        y[i] = l->is_anonymous && l->parent ? l->parent->page_y + l->y : l->page_y;
        if (!lines || at >= lines->piece_count || lines->pieces[at].box != own) {
            x[i] += l->border[LEFT] + l->padding[LEFT], y[i] += l->border[TOP] + l->padding[TOP];
            continue;
        }
        const struct piece *p = &lines->pieces[at];
        x[i] += p->x + (i ? p->w - (p->ends ? own->border[RIGHT] : 0) : p->starts ? own->border[LEFT] : 0);
        y[i] += p->y + (i ? p->h - own->border[BOTTOM] : own->border[TOP]);
        for (const struct box *in = first; !lines->is_moved && in->kind == INLINE_BOX; in = in->parent)
            x[i] += in->move_x, y[i] += in->move_y;
    }
    return (struct around){ x[0], y[0], max2(x[1] - x[0], 0), max2(y[1] - y[0], 0) };
}

static struct around inside_whole(const struct box *b) {  // the same for one that wasn't cut
    struct around a = inside_of(b);
    const struct box *first = b->first, *last = b->last;
    const float x = first && first->lines && first->lines->piece_count ? b->page_x + first->x + first->lines->pieces[0].x : a.x;
    const struct piece *end = last && last->lines && last->lines->piece_count ? &last->lines->pieces[last->lines->piece_count - 1] : NULL;
    return (struct around){ x, a.y, max2((end ? b->page_x + last->x + end->x + end->w : a.x) - x, 0), a.h };
}

// What a box in inline boxes goes by, and how far they take it along if they are moved.
static void look_around(struct box *b, struct around *away, struct around *fixed) {
    int has_away = !is_out(b) && !b->has_out, has_fixed = has_away;
    for (const struct box *in = b->within ? b->within : b->parent; in && in->kind == INLINE_BOX; in = in->parent) {
        const struct box *first = in->within ? in->within : in;
        const int holds = holds_away(in->style);
        if (b->within)
            b->move_x += first->move_x, b->move_y += first->move_y;
        if ((has_away && !holds) || has_fixed || (!holds && in->style->position == W_static))
            continue;
        const struct around own = inside_inline(in);
        *away = has_away ? *away : own;
        *fixed = holds ? own : *fixed;
        has_away = 1, has_fixed = holds;
    }
}

int holds_away(const struct style *s) {  // even without a position
    return s->turn_count || s->own_translate || s->own_rotate || s->own_scale || s->filter_count || s->apart & HOLDS_AWAY;
}

static void settle(struct box *b, struct box *parent, struct around away, struct around fixed);

// What's in an inline box belongs to the lines of the block around it.
static void settle_inline(struct box *b, struct box *block, struct around away, struct around fixed) {
    for (struct box *c = b->first; c; c = c->next) {
        if (c->kind == TEXT_BOX || c->kind == CHANCE_BOX)
            continue;
        if (c->kind != INLINE_BOX && c->kind != BREAK_BOX) {
            settle(c, block, away, fixed);
            continue;
        }
        c->page_x = block->page_x + c->x;
        c->page_y = block->page_y + c->y;
        settle_inline(c, block, away, fixed);
    }
}

static void set_moves(struct box *b, float w, float h, int *found) {
    for (struct box *c = b->first; c; c = c->next)
        if (c->kind == INLINE_BOX) {
            set_move(c, w, h);
            *found |= c->move_x || c->move_y;
            set_moves(c, w, h, found);
        }
}

static void settle_lines(struct box *b, float w, float h) {
    int moves = 0;
    set_moves(b, w, h, &moves);
    struct lines *l = b->lines;
    for (size_t i = 0; l && i < l->piece_count; i++) {
        struct piece *p = &l->pieces[i];
        if (moves) {
            for (const struct box *in = p->box; in != b; in = in->parent) {
                if (in->kind != INLINE_BOX)
                    continue;
                p->x += in->move_x, p->y += in->move_y;
                if (p->box->kind != INLINE_BOX && p->box->kind != TEXT_BOX)
                    p->box->x += in->move_x, p->box->y += in->move_y;
            }
        }
        struct box *in = p->box;
        if (in->kind == INLINE_BOX) {  // its place is around all pieces of it
            if (!in->is_placed) {
                in->x = p->x, in->y = p->y, in->w = p->w, in->h = p->h;
                in->is_placed = 1;
                continue;
            }
            if (!p->w && !p->h)
                continue;
            const float right = max2(in->x + in->w, p->x + p->w), bottom = max2(in->y + in->h, p->y + p->h);
            in->x = min2(in->x, p->x), in->y = min2(in->y, p->y);
            in->w = right - in->x, in->h = bottom - in->y;
        }
        if (in->kind == INLINE_BOX || in->kind == TEXT_BOX) {
            b->reach_right = max2(b->reach_right, p->x + p->w - p->hangs + (scrolls(b) ? b->padding[RIGHT] : 0));
            b->reach_bottom = max2(b->reach_bottom, p->y + p->h);
        }
    }
    if (l)
        l->is_moved = 1;
}

int box_is_above(const struct box *b) { return b->node && !b->part && b->node->state & IS_ABOVE; }

static void settle(struct box *b, struct box *parent, struct around away, struct around fixed) {
    const struct style *s = b->style;
    static int FLEETING depth;
    if (depth > 700)
        return;
    if (box_is_above(b))
        away = fixed = (struct around){ 0, 0, screen.wide, screen.high };
    else
        look_around(b, &away, &fixed);
    if (is_out(b))
        lay_away(b, parent, s->position == W_fixed ? fixed : away);
    else
        set_move(b, parent->w - across(parent), inside_height(parent));
    depth++;
    b->page_x = parent->page_x + b->x + b->move_x;
    b->page_y = parent->page_y + b->y + b->move_y;
    if (s->position != W_static || holds_away(s))
        away = b->stays_whole ? inside_whole(b) : inside_of(b);
    if (holds_away(s))
        fixed = away;
    b->reach_right = max2(b->reach_right, scrolls(b) ? b->w - b->border[RIGHT] : b->w);
    b->reach_bottom = max2(b->reach_bottom, scrolls(b) ? b->h - b->border[BOTTOM] : b->h);
    if (b->has_lines)
        settle_lines(b, b->w - across(b), inside_height(b));
    settle_inline(b, b, away, fixed);
    if (b->legend)
        settle(b->legend, b, away, fixed);
    depth--;
    if (b->node && (b->node->scroll_x || b->node->scroll_y) && scrolls(b)) {  // there may be less in it than before
        float right, down;
        scroll_room(b, &right, &down);
        b->node->scroll_x = max2(0, min2(b->node->scroll_x, right));
        b->node->scroll_y = max2(0, min2(b->node->scroll_y, down));
    }
    // How far everything in the one around it reaches.
    if (s->position != W_fixed && !box_is_above(b)) {
        const float right = cuts_off(b, 0) ? b->w : b->reach_right, down = cuts_off(b, 1) ? b->h : b->reach_bottom;
        struct edges all = { b->page_x, b->page_y, b->page_x + right, b->page_y + down };
        struct matrix matrix;
        if (box_turns(b, &matrix))
            all = turned_edges(all, matrix);
        parent->reach_right = max2(parent->reach_right, all.right - parent->page_x);
        parent->reach_bottom = max2(parent->reach_bottom, all.bottom - parent->page_y);
        if (scrolls(parent) && s->position != W_absolute)  // the empty space at the end can be scrolled to, too
            parent->reach_right = max2(parent->reach_right, b->x + b->w + b->margin[RIGHT] + parent->padding[RIGHT]);
    }
}

void scroll_room(const struct box *b, float *right, float *down) {
    *right = b->reach_right - (b->w - b->border[RIGHT]);
    *down = b->reach_bottom - (b->h - b->border[BOTTOM]);
}

void layout_forget(void) {
    lines_forget();
    pool_empty(&layout_pool);
    pool_empty(&old_styles);
    page_box = NULL;
    page_texts.count = 0;
    floats.count = 0;
    measuring = 0;
}

void layout_page(void) {
    static struct box window;
    layout_forget();
    page_box = now.page.html ? boxes_make(now.page.html) : NULL;
    if (!page_box)
        return;
    const struct around all = { 0, 0, screen.wide, screen.high };
    window = (struct box){ .kind = FLOW_BOX, .style = page_box->style, .w = screen.wide, .h = screen.high, .is_anonymous = 1 };
    layout(page_box, screen.wide, screen.high, 1, screen.wide, screen.high);
    settle(page_box, &window, all, all);
    page_box->reach_right = window.reach_right;
    page_box->reach_bottom = window.reach_bottom;
}
