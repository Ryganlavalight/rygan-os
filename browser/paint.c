// Paints the page in the right order: what's above what, what's cut off, and how far everything was scrolled.
// What a single box looks like is in decor.c, and text is in text.c.
#include "paint.h"

struct dots paint_view;
typeof(page_texts) page_texts;
static struct move page_move;    // from a place on the page to one in the window
static struct move moved;        // the same for what's painted now. Boxes that scroll or stick have their own

// Finding out what's under the mouse works like painting a single dot. What would be painted there last is on top.
static struct node *found;
typeof(paint_all_there) paint_all_there;
static int FLEETING finding;
static const struct box *canvas;  // the box that gives the whole window its background

// What "transform" does with a box. The matrix is for places on the page.
static struct matrix turned(struct matrix m, const struct turn *t, float w, float h) {
    struct matrix step = same_place;
    switch (t->kind) {
    case W_translate:
        step.e = length_of(t->x, w), step.f = length_of(t->y, h);
        break;
    case W_scale:
        step.a = t->a, step.d = t->b;
        break;
    case W_rotate:
        step = (struct matrix){ cosf(t->a), sinf(t->a), -sinf(t->a), cosf(t->a), 0, 0 };
        break;
    case W_skew:
        step.c = tanf(t->a), step.b = tanf(t->b);
        break;
    case W_matrix:
        step = (struct matrix){ t->a, t->b, t->c, t->d, length_of(t->x, w), length_of(t->y, h) };
        break;
    }
    return matrix_then(step, m);
}

int turns(const struct style *s) {
    return s->turn_count || s->own_translate || s->own_rotate || s->own_scale;
}

struct matrix turns_of(const struct style *s, struct area area) {
    if (!turns(s))
        return same_place;
    const float w = area.wide, h = area.high, x = area.x + length_of(s->turn_origin.x, w), y = area.y + length_of(s->turn_origin.y, h);
    struct matrix m = { 1, 0, 0, 1, x, y };
    const struct turn *first[] = { s->own_translate, s->own_rotate, s->own_scale };
    for (int i = 0; i < 3; i++)
        if (first[i])
            m = turned(m, first[i], w, h);
    for (int i = 0; i < s->turn_count; i++)
        m = turned(m, &s->turns[i], w, h);
    return matrix_then((struct matrix){ 1, 0, 0, 1, -x, -y }, m);
}

int box_turns(const struct box *b, struct matrix *matrix) {
    if (!turns(b->style) || b->kind == INLINE_BOX || b->kind == TEXT_BOX)
        return 0;
    const word by = b->style->turn_box;
    *matrix = turns_of(b->style, by == W_content_box || by == W_fill_box ? inside_page(b) : (struct area){ b->page_x, b->page_y, b->w, b->h });
    return 1;
}

static int only_moves(struct matrix m) {
    return fabsf(m.a - 1) < 1e-4f && fabsf(m.d - 1) < 1e-4f && fabsf(m.b) < 1e-4f && fabsf(m.c) < 1e-4f;
}

// What the matrix makes of a rectangle: the one around it.
struct edges turned_edges(struct edges i, struct matrix m) {
    struct edges all = { INFINITY, INFINITY, -INFINITY, -INFINITY };
    for (int corner = 0; corner < 4; corner++) {
        const float x = corner & 1 ? i.right : i.left, y = corner & 2 ? i.bottom : i.top;
        const float px = x * m.a + y * m.c + m.e, py = x * m.b + y * m.d + m.f;
        all = (struct edges){ min2(all.left, px), min2(all.top, py), max2(all.right, px), max2(all.bottom, py) };
    }
    return all;
}

static struct edges moved_ink(struct edges i, float x, float y) {
    return (struct edges){ i.left + x, i.top + y, i.right + x, i.bottom + y };
}

int box_clips(const struct box *b) {
    return b->kind != INLINE_BOX && (cuts_off(b, 0) || cuts_off(b, 1));
}

static int can_scroll(const struct box *b) {
    return b->node && !b->part && is_scroller(b);
}

static int is_clipped(const struct style *s) { return s->has_clip && (s->position == W_absolute || s->position == W_fixed); }

// Parts with a look that's for all of them together, like being see-through, are painted as a whole.
static int is_root(const struct box *b) { return b->node && b->node == now.page.html && !b->part; }

static int is_whole(const struct box *b) {
    const struct style *s = b->style;
    return is_root(b) || s->position == W_fixed || s->position == W_sticky || (s->has_z && (s->position != W_static || s->is_flex_item)) || s->opacity < 1
           || turns(s) || s->filter_count || s->mask || s->clip_path.at != s->clip_path.end || s->isolation == W_isolate || s->mix_blend_mode != W_normal || s->apart & IS_WHOLE
           || is_clipped(s);  // that's not in the rules, but it also cuts off what lies above it
}

static int z_of(const struct box *b) {
    return b->style->has_z && (b->style->position != W_static || b->style->is_flex_item) ? b->style->z : 0;
}

static void add_over(struct box *all, struct box *b) {  // sorted by z. With the same one, the later one is above
    struct box **place = &all->over;
    b->next_over = NULL;
    if (all->last_over && z_of(all->last_over) <= z_of(b)) {
        all->last_over = all->last_over->next_over = b;
        return;
    }
    while (*place && z_of(*place) <= z_of(b)) {
        place = &(*place)->next_over;
        page_steps(1);
    }
    b->next_over = *place;
    *place = b;
    if (!b->next_over)
        all->last_over = b;
}

static void add_ink(struct edges *all, struct edges more) {
    if (more.right > more.left && more.bottom > more.top)
        *all = (struct edges){ min2(all->left, more.left), min2(all->top, more.top), max2(all->right, more.right), max2(all->bottom, more.bottom) };
}

// What effects need to know about a box: where it is in the window, and how big. Everything in it goes by its corner.
static struct matrix corner_of(const struct box *b, struct move m) { return (struct matrix){ 1, 0, 0, 1, b->page_x + m.x, b->page_y + m.y }; }

static struct edges ink_of(const struct style *s, float x, float y, float w, float h) {
    float left = 0, top = 0, right = 0, bottom = 0;
    for (const struct shadow *i = s->shadow; i; i = i->next) {
        const float reach = i->inside ? 0 : i->blur * 1.5f + i->spread + 1;
        left = max2(left, reach - i->x), right = max2(right, reach + i->x), top = max2(top, reach - i->y), bottom = max2(bottom, reach + i->y);
    }
    const float line = outline_width_of(s) ? max2(s->outline_width + s->outline_offset, 0) : 0;
    return (struct edges){ x - max2(left, line), y - max2(top, line), x + w + max2(right, line), y + h + max2(bottom, line) };
}

struct around { struct box *flow, *away, *fixed, *all; int is_held; };  // the frames for what's in a box, by its position

#define NO_INK { INFINITY, INFINITY, -INFINITY, -INFINITY }
struct inks { struct edges held, away, fixed; };  // what a box cuts off if it does that, and what goes by another one further out
static struct inks prepare(struct box *b, struct around in);

static void prepare_inside(struct box *b, struct around in, struct inks *all) {
    struct matrix matrix;
    struct inks own = prepare(b, in);
    if (box_is_above(b))
        return;
    // A box that's only moved doesn't have that in its own ink, because painting it moves it anyway.
    if (box_turns(b, &matrix) && only_moves(matrix))
        own.held = moved_ink(own.held, matrix.e, matrix.f);
    add_ink(b->style->position == W_absolute ? &all->away : b->style->position == W_fixed ? &all->fixed : &all->held, own.held);
    add_ink(&all->away, own.away);
    add_ink(&all->fixed, own.fixed);
}

static struct inks prepare(struct box *b, struct around in) {
    const struct style *s = b->style;
    struct inks inks = { NO_INK, NO_INK, NO_INK };
    struct matrix matrix;
    static int FLEETING depth;
    if (b->kind == TEXT_BOX || b->kind == BREAK_BOX || b->kind == CHANCE_BOX || depth > 900)
        return inks;
    depth++;
    for (const struct box *i = b->within; b->kind != INLINE_BOX && i && i->kind == INLINE_BOX; i = i->parent)
        if (i->style->position != W_static || holds_away(i->style))
            in.away = in.flow;
    b->over = b->last_over = NULL;
    b->has_blends = b->has_glass = 0;
    if (box_is_above(b))         // what's around it has nothing to do with it
        in = (struct around){ 0 };
    const int is_inline = b->kind == INLINE_BOX, is_turned = box_turns(b, &matrix), holds = !is_inline && (is_turned || holds_away(s));
    b->frame = s->position == W_fixed ? in.fixed : s->position == W_absolute ? in.away : in.flow;
    b->is_pinned = s->position == W_fixed && !in.is_held;
    b->is_over = !is_inline && (s->position != W_static || is_whole(b));
    if (b->is_over && in.all) {
        add_over(in.all, b);
        in.all->has_blends |= s->mix_blend_mode != W_normal && in.all != page_box && !is_root(in.all);
    }
    for (struct box *i = b->parent; s->backdrop_count && i; i = i->parent)
        i->has_glass |= i->style->backdrop_count > 0;
    struct box *inner = !is_inline && (box_clips(b) || b->is_pinned || s->position == W_sticky || (is_turned && only_moves(matrix))) ? b : b->frame;
    in.flow = inner;
    if (s->position != W_static || holds)
        in.away = inner;
    if (holds)
        in.fixed = inner, in.is_held = 1;
    if (!is_inline && (is_whole(b) || !in.all))
        in.all = b;

    for (struct box *c = b->first; c; c = c->next)
        prepare_inside(c, in, &inks);
    if (b->legend)
        prepare_inside(b->legend, in, &inks);
    if (s->position != W_static || holds)
        add_ink(&inks.held, inks.away), inks.away = (struct edges)NO_INK;
    if (holds)
        add_ink(&inks.held, inks.fixed), inks.fixed = (struct edges)NO_INK;
    struct edges all = inks.held;
    const struct lines *l = b->has_lines ? b->lines : NULL;
    if (l) {
        b->number = page_texts.count;
        ADD(&page_texts) = b;
    }
    for (size_t i = 0; l && i < l->piece_count; i++) {
        const struct piece *p = &l->pieces[i];
        const struct style *look = p->box->style;
        const float more = p->box->kind == TEXT_BOX ? look->font_size * 0.4f : 0;  // letters can be bigger than their place
        if (p->box->kind == TEXT_BOX || p->box->kind == INLINE_BOX)
            add_ink(&all, ink_of(look, b->page_x + p->x - more, b->page_y + p->y - more, p->w + 2 * more, p->h + 2 * more));
    }
    if (b->image)
        b->image->y = b->page_y;
    if (!is_inline && cuts_off(b, 0))
        all.left = max2(all.left, b->page_x), all.right = min2(all.right, b->page_x + b->w);
    if (!is_inline && cuts_off(b, 1))
        all.top = max2(all.top, b->page_y), all.bottom = min2(all.bottom, b->page_y + b->h);
    if (b->marker)
        add_ink(&all, (struct edges){ b->page_x - b->marker->w - 4 * s->font_size, b->page_y - s->font_size, b->page_x, b->page_y + 3 * s->font_size });
    if (!is_inline)
        add_ink(&all, ink_of(s, b->page_x, b->page_y, b->w, max2(b->h, 0.01f)));
    if (b->node && b->node->space == SVG && s->overflow_x == W_visible)  // nobody knows how far it goes
        add_ink(&all, (struct edges){ b->page_x - b->w, b->page_y - b->h, b->page_x + 2 * b->w, b->page_y + 2 * b->h });
    for (int i = 1; i < b->part_count; i++)
        add_ink(&all, (struct edges){ b->page_x + b->parts[i].x, b->page_y + b->parts[i].y, b->page_x + b->parts[i].x + b->w,
                                    b->page_y + b->parts[i].y + b->parts[i].h });
    if (b->is_pinned || s->position == W_sticky)  // it could be anywhere
        all = (struct edges){ -1e9f, -1e9f, 1e9f, 1e9f };
    if (s->filter_count)
        all = filters_reach(s, b->node, (struct area){ 0, 0, b->w, b->h }, (struct sight){ b->w, b->h }, corner_of(b, (struct move){ 0, 0 }), all);
    inks.held = b->ink = is_turned && !only_moves(matrix) ? turned_edges(all, matrix) : all;
    add_ink(&b->ink, inks.away);
    add_ink(&b->ink, inks.fixed);
    depth--;
    return inks;
}

void paint_prepare(void) {
    page_texts.count = 0;
    if (page_box)
        prepare(page_box, (struct around){ 0 });
}

// Boxes with `position: sticky` stay in the window as long as the box around them does.
static float stick(float first, float last, float near, float far, float start, float end, float low, float high) {
    float by = 0;
    if (far != NOTHING && last > end - far)
        by = max2(end - far - last, min2(low - first, 0));
    if (near != NOTHING && first + by < start + near)
        by = min2(start + near - first, max2(high - last, 0));
    return by;
}

static struct move sticks(const struct box *b, struct move m) {
    const struct style *s = b->style;
    const struct box *around = b->parent, *f = b->frame;
    const int is_in_table = b->kind == CELL_BOX || b->kind == ROW_BOX || b->kind == ROWS_BOX;
    while (around && (around->kind == INLINE_BOX || around->is_anonymous || (is_in_table && around->kind != TABLE_BOX)) && around->parent)
        around = around->parent;
    while (f && !(box_clips(f) && is_scroller(f)))
        f = f->frame;
    struct area room = { paint_view.x, paint_view.y, paint_view.wide, paint_view.high };
    if (f) {
        struct move out = move_inside(f);
        out.x += can_scroll(f) ? f->node->scroll_x : 0, out.y += can_scroll(f) ? f->node->scroll_y : 0;
        room = (struct area){ f->page_x + out.x + f->border[LEFT], f->page_y + out.y + f->border[TOP], f->w - f->border[LEFT] - f->border[RIGHT],
                              f->h - f->border[TOP] - f->border[BOTTOM] };
    }
    float inset[4], x = b->page_x + m.x, y = b->page_y + m.y;
    for (int i = 0; i < 4; i++)
        inset[i] = s->inset[i].kind == AUTO ? NOTHING : length_of(s->inset[i], i == TOP || i == BOTTOM ? room.high : room.wide);
    if (!around)
        return m;
    const float left = around->page_x + m.x + around->border[LEFT] + around->padding[LEFT] + b->margin[LEFT];
    const float top = around->page_y + m.y + around->border[TOP] + around->padding[TOP] + b->margin[TOP];
    // In the box that scrolls itself, it can go to the end of everything in there.
    const float wide = around == f ? around->reach_right : around->w - around->border[RIGHT], high = around == f ? around->reach_bottom : around->h - around->border[BOTTOM];
    const float right = around->page_x + m.x + wide - around->padding[RIGHT] - b->margin[RIGHT], bottom = around->page_y + m.y + high - around->padding[BOTTOM] - b->margin[BOTTOM];
    m.x += stick(x, x + b->w, inset[LEFT], inset[RIGHT], room.x, room.x + room.wide, left, right);
    m.y += stick(y, y + b->h, inset[TOP], inset[BOTTOM], room.y, room.y + room.high, top, bottom);
    return m;
}

struct move paint_stuck(const struct box *b) {
    const struct move m = b->frame ? move_inside(b->frame) : page_move, stuck = sticks(b, m);
    return (struct move){ stuck.x - m.x, stuck.y - m.y };
}

// How far the box is moved from its place on the page to the window, and what's in it.
static struct move move_of(const struct box *b) {
    struct move m = b->is_pinned ? (struct move){ paint_view.x, paint_view.y } : b->frame ? move_inside(b->frame) : page_move;
    struct matrix matrix;
    if (b->style->position == W_sticky)
        m = sticks(b, m);
    if (box_turns(b, &matrix) && only_moves(matrix))
        m.x += matrix.e, m.y += matrix.f;
    return m;
}

struct move move_inside(const struct box *b) {
    struct move m = move_of(b);
    if (box_clips(b) && can_scroll(b))
        m.x -= b->node->scroll_x, m.y -= b->node->scroll_y;
    return m;
}

static int is_seen(const struct box *b) {
    const struct dots c = layer->clip;
    const struct edges i = b->ink;
    return c.wide && c.high && i.left + moved.x < c.x + c.wide && i.right + moved.x > c.x && i.top + moved.y < c.y + c.high && i.bottom + moved.y > c.y;
}

static struct look look_at(const struct box *b, struct move m) {
    return look_of(b->style, (struct area){ b->page_x + m.x, b->page_y + m.y, b->w, b->h }, b->border, b->padding);
}

struct area inside_window(const struct box *b) { return look_at(b, move_of(b)).content; }
struct area inside_page(const struct box *b) { return look_at(b, (struct move){ 0, 0 }).content; }
struct area outside_window(const struct box *b) { return look_at(b, move_of(b)).outer; }
struct area look_inside(const struct box *b) { return look_at(b, move_of(b)).inner; }

struct area turned_window(const struct box *b, struct area a) {
    struct edges e = { a.x, a.y, a.x + a.wide, a.y + a.high };
    for (const struct box *f = b;; f = f->frame) {
        struct matrix matrix;
        if (f != b && box_clips(f) && can_scroll(f))
            e = moved_ink(e, -f->node->scroll_x, -f->node->scroll_y);
        if (box_turns(f, &matrix))
            e = turned_edges(e, matrix);
        const struct move m = f->is_pinned ? (struct move){ paint_view.x, paint_view.y } : f->frame ? (struct move){ 0, 0 } : page_move;
        if (f->style->position == W_sticky) {
            const struct move around = f->is_pinned ? m : f->frame ? move_inside(f->frame) : page_move, stuck = sticks(f, around);
            e = moved_ink(e, stuck.x - around.x, stuck.y - around.y);
        }
        e = moved_ink(e, m.x, m.y);
        if (f->is_pinned || !f->frame)
            return (struct area){ e.left, e.top, e.right - e.left, e.bottom - e.top };
    }
}

static struct clip clip_inside(const struct box *b, struct move m) {
    struct look look = look_at(b, m);
    const int is_open = !(b->style->apart & APART_PAINT);
    if (is_open && b->style->overflow_y == W_visible)
        look.inner.y = -1e6f, look.inner.high = 2e6f;
    if (is_open && b->style->overflow_x == W_visible)
        look.inner.x = -1e6f, look.inner.wide = 2e6f;
    return clip_to(look.inner, look.inner_radii);
}

// Something is where the mouse is.
static void find(const struct box *b, struct area area) {
    const struct dots here = dots_both(dots_of(area), layer->clip);
    if (!here.wide || !here.high || !b->node || b->style->pointer_events == W_none || b->style->visibility != W_visible)
        return;
    if (layer->mask && layer->mask->cover[(size_t)(here.y - layer->mask->at.y) * layer->mask->at.wide + here.x - layer->mask->at.x] < 128)
        return;
    found = b->node->kind == ELEMENT ? b->node : shown_parent(b->node);
    ADD(&paint_all_there) = found;
}

// What's painted into a layer first, because it changes as a whole.
struct effect { struct layer layer; struct matrix matrix; int is_turned, is_layer, is_cut; struct clip clip, before; };

static struct matrix in_window(struct matrix m) {
    return matrix_then(matrix_then((struct matrix){ 1, 0, 0, 1, -moved.x, -moved.y }, m), (struct matrix){ 1, 0, 0, 1, moved.x, moved.y });
}

static struct dots dots_around(struct edges i) {
    const float left = max2(-1e6f, floorf(i.left)), top = max2(-1e6f, floorf(i.top));
    return (struct dots){ left, top, max2(0, min2(1e6f, ceilf(i.right)) - left), max2(0, min2(1e6f, ceilf(i.bottom)) - top) };
}

// Only what "clip-path" leaves of a box. Returns 0 if that's all of it.
static int cut_by_path(const struct box *b, struct clip *before) {
    const struct tokens path = b->style->clip_path;
    const struct context c = { b->style, b->style, 0 };
    const struct token *link = cut_link(path);
    const struct look look = look_at(b, moved);
    const word box = cut_box(path);
    const float x = b->page_x + moved.x, y = b->page_y + moved.y, *m = b->margin;
    float radii[8];
    struct area area = box_by_word(&look, box, radii);
    if (box == W_border_box)
        area = (struct area){ x, y, b->w, b->h };
    if (box == W_margin_box)
        area = (struct area){ x - m[LEFT], y - m[TOP], b->w + m[LEFT] + m[RIGHT], b->h + m[TOP] + m[BOTTOM] };
    if (path.at >= path.end)
        return 0;
    if (link) {
        struct mask mask;
        return svg_cut(b->node, link->text, link->length, W_clippath, area, &mask) ? *before = clip_to_mask(mask), 1 : 0;
    }
    struct shape shape = { 0 };
    enum filling filling;
    const int is_one = cut_shape(path, &c, area, radii, &shape, &filling);
    if (is_one)
        *before = clip_to_shape(&shape, same_place, filling);
    shape_free(&shape);
    return is_one;
}

static void cut_effect(const struct box *b, struct effect *e) {
    const struct style *s = b->style;
    e->is_cut = cut_by_path(b, &e->clip);
    if (is_clipped(s)) {
        float to[4] = { [RIGHT] = b->w, [BOTTOM] = b->h };
        for (int i = 0; i < 4; i++)
            to[i] = s->clip[i].kind == AUTO ? to[i] : length_of(s->clip[i], 0);
        const struct clip before = clip_to((struct area){ b->page_x + moved.x + to[LEFT], b->page_y + moved.y + to[TOP],
                                                          max2(0, to[RIGHT] - to[LEFT]), max2(0, to[BOTTOM] - to[TOP]) }, NULL);
        e->clip = e->is_cut ? e->clip : before;
        e->is_cut = 1;
    }
}

static int start_effect(const struct box *b, struct effect *e) {
    const struct style *s = b->style;
    *e = (struct effect){ 0 };
    e->before = (struct clip){ layer->clip, layer->mask };
    e->is_turned = box_turns(b, &e->matrix) && !only_moves(e->matrix);
    if (e->is_turned)
        e->matrix = in_window(e->matrix);
    if (finding && e->is_turned) {
        const struct matrix m = matrix_back(e->matrix);
        const float x = layer->clip.x + 0.5f, y = layer->clip.y + 0.5f;
        layer->clip = (struct dots){ floorf(x * m.a + y * m.c + m.e), floorf(x * m.b + y * m.d + m.f), layer->clip.wide, layer->clip.high };
        layer->mask = NULL;
    }
    e->is_layer = !finding && (e->is_turned || s->opacity < 1 || s->filter_count || s->mask || s->mix_blend_mode != W_normal || b->has_blends);
    if (e->is_layer) {
        if (s->opacity <= 0)
            return 0;
        // Only as big as it has to be: what's in the box, and what can be seen in the end.
        const struct dots c = layer->clip;
        const struct matrix back = e->is_turned ? matrix_back(e->matrix) : same_place;
        struct edges all = turned_edges((struct edges){ c.x, c.y, c.x + c.wide, c.y + c.high }, back), own = moved_ink(b->ink, moved.x, moved.y);
        if (e->is_turned)
            own = turned_edges(own, back);
        const float edge = e->is_turned ? 2 : 0;
        const float more = edge + (s->filter_count ? filters_need(s, b->node, (struct area){ 0, 0, b->w, b->h }, (struct sight){ b->w, b->h }, corner_of(b, moved)) : 0);
        all = (struct edges){ all.left - more, all.top - more, all.right + more, all.bottom + more };
        own = (struct edges){ own.left - edge, own.top - edge, own.right + edge, own.bottom + edge };
        const struct dots at = dots_both(dots_around(all), dots_around(own));
        if (!at.wide || !at.high || (size_t)at.wide * at.high > (16u << 20))
            return 0;
        if (!e->is_turned)           // what filters do gets cut, too
            cut_effect(b, e);
        layer_start(&e->layer, at);
    }
    if (!e->is_layer || e->is_turned)
        cut_effect(b, e);
    return 1;
}

static void end_effect(const struct box *b, struct effect *e) {
    const struct style *s = b->style;
    if (e->is_cut && (!e->is_layer || e->is_turned))
        clip_back(e->clip);
    if (e->is_layer) {
        filter_layer(&e->layer, s->filters, s->filter_count, b->node, (struct area){ 0, 0, b->w, b->h }, (struct sight){ b->w, b->h }, corner_of(b, moved));
        if (s->mask) {               // a picture says how much of it can be seen
            const struct look look = look_at(b, moved);
            const struct mask mask = mask_by_pictures(b->node, &look, e->layer.at);
            layer_cut(&e->layer, &mask);
            free(mask.cover);
        }
        layer->below->blend = s->mix_blend_mode == W_normal ? 0 : s->mix_blend_mode;
        layer_end(s->opacity, e->is_turned ? &e->matrix : NULL);
        layer->blend = 0;
        if (e->is_cut && !e->is_turned)
            clip_back(e->clip);
    }
    if (finding) {
        layer->clip = e->before.clip;
        layer->mask = e->before.mask;
    }
}

// What shines through each box of glass now. As long as nothing behind it changes, only what's on top of it has to be painted again.
struct glass { const void *who; struct dots at; uint64_t what; uint32_t *dots; };
static LIST(struct glass) glasses, old_glasses;
static struct dots painted;      // the part of the window that gets painted right now

static struct glass *glass_of(const struct box *b) {
    const void *who = b->node ? (const void *)b : b->style;  // what's behind a dialog has no box of its own
    for (size_t i = 0; i < glasses.count; i++)
        if (glasses.items[i].who == who)
            return &glasses.items[i];
    if (!draw_notes)
        return NULL;
    ADD(&glasses).who = who;
    return &glasses.items[glasses.count - 1];
}

static void forget_glass(void) {
    for (size_t i = 0; i < old_glasses.count; i++)
        free(old_glasses.items[i].dots);
    old_glasses.count = 0;
}

static int holds_all(struct dots a, struct dots b) {
    const struct dots both = dots_both(a, b);
    return both.wide == b.wide && both.high == b.high;
}

void glass_forget(void) {
    for (size_t i = 0; i < glasses.count; i++) {
        free(glasses.items[i].dots);
        glasses.items[i].dots = NULL;
    }
}

// Without its old dots, glass can only be painted together with everything behind it.
void paint_glass(struct parts *parts) {
    forget_glass();
    for (size_t i = 0; i < glasses.count; i++)
        if (!glasses.items[i].dots && parts_join(parts, glasses.items[i].at))
            i = -1;                  // that part may touch other glass now
}

// It's the same as before if what's behind it didn't change.
static void note_glass(struct glass *g, const struct style *s, const struct layer *from, struct dots at) {
    g->at = at;
    g->what = WHAT(filters_what(s->backdrops, s->backdrop_count), int, at.x, at.y, at.wide, at.high);
    for (size_t i = from->first; i < draw_notes->count; i++)
        if (dots_both(draw_notes->items[i].at, at).wide && dots_both(draw_notes->items[i].at, at).high)
            g->what = hash_more(g->what, &draw_notes->items[i], sizeof (struct note));
    for (size_t i = 0; i < old_glasses.count && !g->dots; i++)
        if (old_glasses.items[i].what == g->what) {
            g->dots = old_glasses.items[i].dots;
            old_glasses.items[i].dots = NULL;
        }
}

static int glass_fits(struct dots at) {  // into the 16 MB for all of them
    size_t all = (size_t)at.wide * at.high;
    for (size_t i = 0; i < glasses.count; i++)
        all += glasses.items[i].dots ? (size_t)glasses.items[i].at.wide * glasses.items[i].at.high : 0;
    return all <= 4 << 20;
}

// What's behind a box shows through it in another way, like through milky glass. What's around the box doesn't get in there: at its edge, it's like in a mirror.
static void paint_backdrop(const struct box *b, const struct layer *from) {
    const struct style *s = b->style;
    const struct look look = look_at(b, moved);
    const struct dots all = dots_both(dots_both(dots_of(look.outer), paint_view), from->at);
    struct layer behind = { .at = all, .is_mirrored = 1 };
    if (!all.wide || !all.high)
        return;
    struct glass *const g = glass_of(b);
    if (draw_notes)
        note_glass(g, s, from, all);
    const int is_known = draw_notes || (g && g->dots);
    if (is_known)
        behind.at = g->at, behind.dots = g->dots;
    else if (!(behind.dots = malloc((size_t)all.wide * all.high * sizeof *behind.dots)))
        page_failed("There isn't enough memory for that.");
    for (int y = 0; !is_known && y < all.high; y++)
        memcpy(behind.dots + (size_t)y * all.wide, from->dots + (size_t)(all.y + y - from->at.y) * from->at.wide + all.x - from->at.x, all.wide * sizeof *behind.dots);
    if (!is_known)
        filter_layer(&behind, s->backdrops, s->backdrop_count, NULL, (struct area){ 0 }, (struct sight){ 0 }, same_place);
    const struct paint paint = { .kind = PICTURE, .alpha = 1, .dots = behind.dots, .what = g ? g->what : 0, .wide = behind.at.wide, .high = behind.at.high,
                                 .from_window = { 1, 0, 0, 1, -behind.at.x, -behind.at.y } };
    const struct clip before = clip_to(look.outer, look.radii);
    draw_area(all, NULL, &paint);
    clip_back(before);
    if (is_known)
        return;
    if (g && holds_all(all, g->at) && (from->below || holds_all(painted, all)) && glass_fits(all))
        g->dots = behind.dots;
    else
        free(behind.dots);
}

static int shows_back(const struct box *b) {  // it was turned in space, maybe together with what's around it
    int is_back = 0;
    for (;; b = b->parent) {
        is_back ^= b->style->own_rotate && b->style->own_rotate->is_back;
        for (int i = 0; i < b->style->turn_count; i++)
            is_back ^= b->style->turns[i].is_back;
        if (!b->parent || b->parent->style->transform_style != W_preserve_3d)
            return is_back;
    }
}

static void paint_box(struct box *b);
static void paint_inside(struct box *b, int phase);
enum { BLOCKS, FLOATS, LINES };  // first the boxes, then what's at the sides, and then what's in lines

// The border of a <fieldset> has a gap for its title.
static void paint_around(const struct look *look, const struct box *b) {
    const struct box *l = b->legend;
    const struct dots gap = dots_of((struct area){ l->page_x + moved.x, l->page_y + moved.y, l->w, l->h });
    const float far = 1e6f, left = gap.x, right = gap.x + gap.wide, bottom = gap.y + gap.high;
    const struct area parts[] = { { -far, -far, left + far, 2 * far }, { right, -far, far, 2 * far }, { left, bottom, right - left, far } };
    for (int i = 0; i < 3; i++) {
        const struct clip before = clip_to(parts[i], NULL);
        paint_look(look, b);
        clip_back(before);
    }
    if (look->style->background_color >> 24 || look->style->back.image_count)
        paint_background(look, dots_both(gap, dots_of(look->outer)));
}

// What's behind a row or a column only shows in its cells, not in the gaps between them.
static void paint_in_cells(const struct look *look, const struct box *b) {
    const struct box *in = b->parent;
    while (in->kind != TABLE_BOX && in->parent)
        in = in->parent;
    const struct table *t = in->table;
    for (int i = 0; t && i < t->cell_count; i++) {
        const struct cell *c = &t->cells[i];
        if (t->rows[c->row].box != b && t->rows[c->row].group != b && t->columns[c->column].box != b && t->columns[c->column].group != b)
            continue;
        const struct clip before = clip_to((struct area){ c->box->page_x + moved.x, c->box->page_y + moved.y, c->box->w, c->box->h }, NULL);
        if (layer->clip.wide && layer->clip.high)
            paint_background(look, dots_of(look->outer));
        clip_back(before);
    }
}

static void paint_rules(const struct box *b) {  // the lines between its columns
    const struct style *s = b->style;
    const word style = s->column_rule_style == W_inset ? W_ridge : s->column_rule_style == W_outset ? W_groove : s->column_rule_style;
    const struct move before = moved;
    const int clips = box_clips(b);
    const float bottom = b->h - b->border[BOTTOM] - b->padding[BOTTOM];
    struct clip clip;
    if (clips)
        clip = clip_inside(b, moved);
    if (can_scroll(b))
        moved.x -= b->node->scroll_x, moved.y -= b->node->scroll_y;
    for (int i = 0; i < b->rule_count; i++) {
        const struct stretch *r = &b->rules[i];
        paint_edge((struct area){ b->page_x + moved.x + r->x - s->column_rule_width / 2, b->page_y + moved.y + r->y, s->column_rule_width, r->h < 0 ? bottom - r->y : r->h }, LEFT, style, s->column_rule_color);
    }
    moved = before;
    if (clips)
        clip_back(clip);
}

static void paint_back(const struct box *b) {
    const int count = b->part_count > 1 ? b->part_count : 1;
    if (b->style->visibility != W_visible || (b->kind == FLOW_BOX && b->is_anonymous && !b->part) || b->is_missing || paint_text_as)
        return;
    for (int i = 0; i < count; i++) {  // a box in columns can have several parts
        struct area area = { b->page_x + moved.x, b->page_y + moved.y, b->w, b->h };
        float border[4];
        memcpy(border, b->border, sizeof border);
        if (count > 1) {
            area.x += b->parts[i].x, area.y += b->parts[i].y, area.high = b->parts[i].h;
            border[TOP] = i ? 0 : border[TOP], border[BOTTOM] = i < count - 1 ? 0 : border[BOTTOM];
        }
        if (finding) {
            find(b, area);
            continue;
        }
        if (paint_frame(b, area))
            continue;
        if (b->legend)               // the border starts in the middle of the title
            area.y += b->down, area.high -= b->down;
        if (b->style->border_collapse == W_collapse && (b->kind == TABLE_BOX || b->kind == CELL_BOX)) {
            if (b->kind == CELL_BOX && (b->is_over || b->parent->is_over || b->parent->parent->is_over)) {  // it comes later than the table's lines, but they stay visible
                area.x += border[LEFT], area.wide -= border[LEFT] + border[RIGHT];
                area.y += border[TOP], area.high -= border[TOP] + border[BOTTOM];
            }
            memset(border, 0, sizeof border);  // the table paints these
        }
        if (b->kind == TABLE_BOX && b->table) {  // without what's written above or below it
            area.y += b->table->top;
            area.high = b->table->h;
        }
        struct look look = look_of(b->style, area, border, b->padding);
        look.has_no_background = b == canvas;
        if (b->style->back.attachment_count && can_scroll(b)) {
            float right, down;
            scroll_room(b, &right, &down);
            look.reach = (struct area){ look.inner.x - b->node->scroll_x, look.inner.y - b->node->scroll_y, look.inner.wide + max2(0, right), look.inner.high + max2(0, down) };
        }
        const int is_behind = b->kind == ROW_BOX || b->kind == ROWS_BOX || b->kind == COLUMN_BOX || b->kind == COLUMNS_BOX;
        if (is_behind && (b->style->background_color >> 24 || b->style->back.image_count))
            paint_in_cells(&look, b);
        look.has_no_background |= is_behind;
        if (b->legend)
            paint_around(&look, b);
        else
            paint_look(&look, b);
    }
    if (b->kind == FLOW_BOX && b->rule_count && !finding)
        paint_rules(b);
}

static word shared_style(word style) { return style == W_outset ? W_groove : style == W_inset ? W_ridge : style; }  // a line between two cells has no inside

// The borders that the cells of a table share.
static void paint_edges(const struct box *b) {
    const struct table *t = b->table;
    if (!t || !t->beside || finding || b->style->visibility != W_visible)
        return;
    const float top = b->page_y + moved.y, left = b->page_x + moved.x;
    for (int row = 0; row <= t->row_count; row++) {
        const float y = top + (row < t->row_count ? t->rows[row].y : row ? t->rows[row - 1].y + t->rows[row - 1].h : 0);
        for (int column = 0; column <= t->column_count; column++) {
            const float x = left + (column < t->column_count ? t->columns[column].x : column ? t->columns[column - 1].x + t->columns[column - 1].w : 0);
            const struct edge *up = row < t->row_count ? &t->beside[row * (t->column_count + 1) + column] : NULL;
            const struct edge *across = column < t->column_count ? &t->above[row * t->column_count + column] : NULL;
            if (up && up->w > 0) {
                const float more = table_corner(t, row, column, up);
                paint_edge((struct area){ x - up->w / 2, y - more, up->w, t->rows[row].h + more + table_corner(t, row + 1, column, up) },
                           LEFT, shared_style(up->style), up->color);
            }
            if (across && across->w > 0) {
                const float more = table_corner(t, row, column, across);
                paint_edge((struct area){ x - more, y - across->w / 2, t->columns[column].w + more + table_corner(t, row, column + 1, across), across->w },
                           TOP, shared_style(across->style), across->color);
            }
        }
    }
}

static float shift(float room, float size, struct length at) {
    return length_of(at, room - size);
}

// A drawing starts on a whole dot, and its box gets as big as a whole number of them.
static struct area on_dots(const struct box *b, struct area area) {
    const struct area from = { b->page_x + moved.x, b->page_y + moved.y, b->w, b->h };
    const struct dots to = dots_of(from);
    const float by_x = from.wide > 0 ? to.wide / from.wide : 1, by_y = from.high > 0 ? to.high / from.high : 1;
    return (struct area){ to.x + (area.x - from.x) * by_x, to.y + (area.y - from.y) * by_y, area.wide * by_x, area.high * by_y };
}

// A picture, a drawing or a field.
static void paint_content(const struct box *b) {
    const struct style *s = b->style;
    if (s->visibility != W_visible)
        return;
    const struct look look = look_at(b, moved);
    struct area area = look.content;
    if (b->marker) {
        if (!finding)
            paint_mark(b->marker, b->parent->style, area.x, area.y, area.wide);
        return;
    }
    if (finding) {
        struct node *in = b->node && !b->part && b->node->space == SVG ? svg_find(b->node, on_dots(b, area), area.wide, area.high) : NULL;
        if (in)
            ADD(&paint_all_there) = found = in;
        return;
    }
    if (b->is_missing) {             // a sheet of paper with a corner missing
        const uint32_t grey = 0xffa3a3a3;
        const float x = roundf(area.x), y = roundf(area.y);
        draw_box((struct area){ x + 2, y + 1, 12, 14 }, grey);
        draw_box((struct area){ x + 3, y + 2, 10, 12 }, 0xffffffff);
        draw_box((struct area){ x + 5, y + 8, 6, 4 }, 0xff8fb35a);
        draw_box((struct area){ x + 5, y + 4, 3, 3 }, 0xff7aa7d9);
        return;
    }
    if (b->node && !b->part && field_kind(b->node) != NO_FIELD && field_kind(b->node) != IMAGE_FIELD) {
        paint_field(b, area);
        field_measure(b->node);
        if (field_kind(b->node) == AREA_FIELD || field_kind(b->node) == LIST_FIELD)
            paint_bars(b);
        return;
    }
    float w = 0, h = 0, ratio = 0;
    struct file *file = b->image;
    const int is_svg = b->node && !b->part && b->node->space == SVG;
    if (!is_svg && (!file || !picture_size(file, &w, &h, &ratio)))
        return;
    if (is_svg && s->overflow_x == W_visible) {
        paint_svg(b->node, on_dots(b, area), area.wide, area.high);
        return;
    }
    const struct clip before = clip_to(look.content, look.inner_radii);
    if (is_svg) {
        paint_svg(b->node, on_dots(b, area), area.wide, area.high);
    } else {
        const float room = area.high > 0 ? area.wide / area.high : 1;
        float new_w = area.wide, new_h = area.high;
        picture_fill_in(&w, &h, ratio, area.wide, area.high);
        const word fit = s->object_fit != W_scale_down ? s->object_fit : w > area.wide || h > area.high ? W_contain : W_none;
        if (ratio && (fit == W_contain || fit == W_cover)) {
            if ((ratio > room) == (fit == W_cover))
                new_w = area.high * ratio;
            else
                new_h = area.wide / ratio;
        } else if (fit == W_none) {
            new_w = w, new_h = h;
        }
        const struct dots at = dots_of((struct area){ area.x + shift(area.wide, new_w, s->object_position.x),
                                                      area.y + shift(area.high, new_h, s->object_position.y), new_w, new_h });
        struct paint paint = picture_paint(file, at.wide, at.high);
        paint.from_window = (struct matrix){ 1, 0, 0, 1, -at.x, -at.y };
        if (paint.dots)
            draw_area(at, NULL, &paint);
    }
    clip_back(before);
}

// An inline box can go over several lines. Only its first piece has a left side, and only the last one a right side.
static void paint_piece(const struct box *b, const struct piece *p) {
    const struct box *in = p->box;
    struct area area = { b->page_x + moved.x + p->x, b->page_y + moved.y + p->y, p->w, p->h };
    if (finding) {
        find(in, area);
        return;
    }
    if (in->style->visibility != W_visible || paint_text_as)
        return;
    float border[4], padding[4];
    memcpy(border, in->border, sizeof border);
    memcpy(padding, in->padding, sizeof padding);
    if (!p->starts)
        border[LEFT] = padding[LEFT] = 0;
    if (!p->ends)
        border[RIGHT] = padding[RIGHT] = 0;
    struct look look = look_of(in->style, area, border, padding), whole;
    for (int i = 0; i < 8; i++)                               // the first and the last two numbers are for the corners at the left
        if (i < 2 || i > 5 ? !p->starts : !p->ends)
            look.radii[i] = look.inner_radii[i] = 0;
    if (in->style->back.image_count && !(p->starts && p->ends)) {  // an icon at the end is only in the last piece
        float before = 0, wide = 0;
        for (const struct piece *i = b->lines->pieces; i < b->lines->pieces + b->lines->piece_count; i++) {
            before += i->box == in && i < p ? i->w : 0;
            wide += i->box == in ? i->w : 0;
        }
        whole = look_of(in->style, (struct area){ area.x - before, area.y, wide, area.high }, in->border, in->padding);
        look.whole = &whole;
    }
    paint_look(&look, in);
    paint_outline(&look);
}

static float fade_of(const struct box *in, const struct box *block) {  // inline boxes can be see-through, too
    float fade = 1;
    for (; in && in != block; in = in->parent)
        if (in->kind == INLINE_BOX)
            fade *= in->style->opacity;
    return fade;
}

static int is_visible_inline(const struct style *s) {  // or it has at least some room of its own
    int sees = s->background_color >> 24 || s->back.image_count || s->shadow || outline_width_of(s) || s->position != W_static || holds_away(s);
    for (int side = 0; side < 4; side++)
        sees |= s->border[side] > 0 || s->padding[side].kind != FIXED || s->padding[side].px || s->padding[side].part
                || s->margin[side].kind != FIXED || s->margin[side].px || s->margin[side].part;
    return sees;
}

// Letters stand on a whole dot, but it's not simply the closest one: first, the top of the inline box or the line around them goes to one.
static float whole_line(const struct box *b, const struct line *line, uint32_t piece) {
    const struct piece *all = b->lines->pieces;
    const struct box *around = all[piece].box->parent;
    uint32_t k = piece;
    while (around != b && !is_visible_inline(around->style))
        around = around->parent;
    while (around != b && k > line->first && all[k].box != around)
        k--;
    const float top = b->page_y + moved.y + (all[k].box == around ? all[k].y : line->y);
    return floorf(top + 0.5f) - top;
}

static void paint_lines(struct box *b) {
    const struct lines *l = b->lines;
    const struct dots c = layer->clip;
    const float top = b->page_y + moved.y, right = b->w - b->border[RIGHT] - b->padding[RIGHT];
    const struct box *own = b->is_anonymous && b->parent ? b->parent : b;  // texts beside blocks are in a box of their own
    const int cuts = own->style->text_overflow == W_ellipsis && scrolls(own);
    for (size_t i = 0; l && i < l->count; i++) {
        const struct line *line = &l->items[i];
        const float more = b->style->font_size;
        if (b->clamped && (int)i >= b->clamped)
            break;
        if (top + line->y - more > c.y + c.high || top + line->y + line->h + more < c.y)
            continue;
        const int is_last = b->clamped && (int)i == b->clamped - 1 && i + 1 < l->count;
        const float limit = (cuts && line->right > right + 0.5f) || is_last ? right - ellipsis_width(b) : INFINITY;
        for (uint32_t k = line->first; k < line->first + line->count; k++) {
            const struct piece *p = &l->pieces[k];
            struct box *in = p->box;
            const float before = layer->fade;
            layer->fade *= fade_of(in, b);
            if (in->kind == INLINE_BOX) {
                paint_piece(b, p);
            } else if (in->kind == TEXT_BOX) {
                if (finding)
                    find(in, (struct area){ b->page_x + moved.x + p->x, top + p->y, p->w, p->h });
                else if (in->style->visibility == W_visible)
                    paint_text(b, p, moved, whole_line(b, line, k), limit);
            } else if (in->kind != BREAK_BOX && !in->is_over && piece_fits(b, line, k, limit)) {
                paint_box(in);
            }
            layer->fade = before;
        }
        if (limit != INFINITY && !finding)
            paint_ellipsis(b, line, (struct move){ moved.x, moved.y + whole_line(b, line, line->first) }, limit);
    }
}

static void paint_floats_in(struct box *b) {  // they can be anywhere between the text
    for (struct box *c = b->first; c; c = c->next) {
        if (c->kind == INLINE_BOX)
            paint_floats_in(c);
        else if (c->kind != TEXT_BOX && c->style->floats != W_none && !c->is_over)
            paint_box(c);
    }
}

static void paint_part(const struct box *b, struct box *c, int phase) {
    if (c->is_over || !is_seen(c))
        return;
    if (c->style->floats != W_none || b->kind == FLEX_BOX || b->kind == GRID_BOX) {  // these are painted as one
        if (phase == (c->style->floats != W_none ? FLOATS : LINES))
            paint_box(c);
        return;
    }
    if (phase == BLOCKS)
        paint_back(c);
    paint_inside(c, phase);
    if (phase == LINES && !finding && outline_width_of(c->style) && c->kind != COLUMN_BOX && c->kind != COLUMNS_BOX) {
        const struct look look = look_at(c, moved);
        paint_outline(&look);
    }
}

// Thin bars above what's in a box that can be scrolled.
void paint_bars(const struct box *b) {
    const struct look look = look_at(b, moved);
    const float w = look.inner.wide, h = look.inner.high;
    const uint32_t color = 0x80808080;
    float right, down;
    scroll_room(b, &right, &down);
    if (b->style->overflow_y != W_hidden && !b->style->no_bar[1] && down > 1 && h > 20) {
        const float size = max2(16, h * h / (h + down)), at = b->node->scroll_y / down * (h - size - 4);
        draw_round((struct area){ look.inner.x + w - 7, look.inner.y + 2 + at, 5, size }, (float[8]){ 2, 2, 2, 2, 2, 2, 2, 2 }, &(struct paint){ .color = color, .alpha = 1 });
    }
    if (b->style->overflow_x != W_hidden && !b->style->no_bar[0] && right > 1 && w > 20) {
        const float size = max2(16, w * w / (w + right)), at = b->node->scroll_x / right * (w - size - 4);
        draw_round((struct area){ look.inner.x + 2 + at, look.inner.y + h - 7, size, 5 }, (float[8]){ 2, 2, 2, 2, 2, 2, 2, 2 }, &(struct paint){ .color = color, .alpha = 1 });
    }
}

static void paint_inside(struct box *b, int phase) {
    static int FLEETING depth;
    if (depth > 600)
        return;
    depth++;
    const struct move before = moved;
    const int clips = box_clips(b);
    struct clip clip;
    if (phase == LINES && b->node && !b->part && b->kind != REPLACED_BOX && is_check(b->node))
        paint_content(b);        // its own parts come on top
    if (phase == LINES && b->kind == REPLACED_BOX) {
        paint_content(b);
        depth--;
        return;
    }
    if (clips) {
        clip = clip_inside(b, moved);
        if (can_scroll(b))
            moved.x -= b->node->scroll_x, moved.y -= b->node->scroll_y;
    }
    if (!clips || (layer->clip.wide && layer->clip.high)) {
        if (phase == LINES && b->marker && !finding && b->style->visibility == W_visible)
            paint_marker(b, moved);
        if (b->legend)
            paint_part(b, b->legend, phase);
        if (!b->has_lines)
            for (struct box *c = b->first; c; c = c->next)
                paint_part(b, c, phase);
        else if (phase == FLOATS)
            paint_floats_in(b);
        else if (phase == LINES)
            paint_lines(b);
        if (phase == BLOCKS && b->kind == TABLE_BOX)
            paint_edges(b);
    }
    moved = before;
    if (clips) {
        clip_back(clip);
        if (phase == LINES && !finding && can_scroll(b) && b->style->visibility == W_visible)
            paint_bars(b);
    }
    depth--;
}

// What's above the rest, or below it. It's only cut off by the boxes that it really belongs to.
static void paint_over(const struct box *all, int below) {
    for (struct box *i = all->over; i; i = i->next_over) {
        if ((z_of(i) < 0) != below)
            continue;
        const struct move before = moved;
        const struct box *frames[16];
        struct clip clips[16];
        int count = 0;
        moved = move_of(i);
        if (!is_seen(i)) {
            moved = before;
            continue;
        }
        for (const struct box *f = i->frame; f && f != all->frame && count < 16; f = f->frame)
            if (box_clips(f))
                frames[count++] = f;
        const struct clip whole = { layer->clip, layer->mask };
        if (count) {                 // round corners only have to be cut off where it is
            const struct edges ink = moved_ink(i->ink, moved.x, moved.y);
            const float more = i->style->font_size;
            clip_to((struct area){ ink.left - more, ink.top - more, ink.right - ink.left + 2 * more, ink.bottom - ink.top + 2 * more }, NULL);
        }
        for (int k = count - 1; k >= 0; k--)
            clips[k] = clip_inside(frames[k], move_of(frames[k]));
        paint_box(i);
        moved = before;
        for (int k = 0; k < count; k++)
            clip_back(clips[k]);
        clip_back(whole);
    }
}

// A box with all that's in it.
static void paint_box(struct box *b) {
    static int FLEETING depth;
    struct effect e;
    if (depth > 200 || !is_seen(b) || (b->style->backface_visibility == W_hidden && shows_back(b)))
        return;
    depth++;
    if (start_effect(b, &e)) {
        struct layer inside;
        if (!finding && !e.is_turned && b->style->backdrop_count && b->style->background_color >> 24 < 255 && b->style->visibility == W_visible)
            paint_backdrop(b, e.is_layer ? layer->below : layer);
        if (!finding && b->has_glass)
            layer_start(&inside, dots_both(layer->clip, dots_around(moved_ink(b->ink, moved.x, moved.y))));
        paint_back(b);
        paint_over(b, 1);
        for (int phase = BLOCKS; phase <= LINES; phase++)
            paint_inside(b, phase);
        paint_over(b, 0);
        if (outline_width_of(b->style) && !finding) {
            const struct look look = look_at(b, moved);
            paint_outline(&look);
        }
        if (!finding && b->has_glass)
            layer_end(1, NULL);
        end_effect(b, &e);
    } else if (finding) {
        layer->clip = e.before.clip, layer->mask = e.before.mask;
    }
    depth--;
}

// The background of the page is as big as the window. It comes from <html>, or from <body> if that doesn't have one.
static const struct box *box_of(const struct box *b, const struct node *n) {
    for (; b; b = b->next) {
        if (b->node == n && !b->part)
            return b;
        const struct box *in = b->is_anonymous ? box_of(b->first, n) : NULL;
        if (in)
            return in;
    }
    return NULL;
}

static int has_background(const struct style *s) {
    int has_image = 0;
    for (int i = 0; i < s->back.image_count; i++)
        has_image |= s->back.images[i].kind != NO_IMAGE;
    return s->background_color >> 24 || has_image;
}

static void paint_canvas(void) {
    canvas = NULL;
    const struct box *html = box_of(page_box, now.page.html), *body = html ? box_of(html->first, now.page.body) : NULL;
    draw_area(paint_view, NULL, &(struct paint){ .color = 0xffffffff, .alpha = 1 });
    const struct box *from = html && (has_background(html->style) || (body && (html->style->contain || body->style->contain))) ? html : body;
    if (!from || !has_background(from->style) || !html)
        return;
    struct look look = look_at(html, moved);
    look.style = from->style;
    paint_background(&look, paint_view);
    canvas = from;
}

// Dialogs and the like, from this one on. What's behind them covers the whole window.
static void paint_above(size_t first) {
    const struct move before = moved;
    for (size_t i = first; i < page_above.count; i++) {
        struct box *b = page_above.items[i]->box;
        const struct style *behind = page_above.items[i]->placeholder_style;
        if (!b || !box_is_above(b))
            continue;
        if (behind && behind->display != W_none && !finding) {
            struct box all = { .kind = FLOW_BOX, .style = behind, .w = paint_view.wide, .h = paint_view.high, .is_pinned = 1, .ink = { -1e9f, -1e9f, 1e9f, 1e9f } };
            moved = move_of(&all);
            paint_box(&all);
        }
        moved = move_of(b);
        paint_box(b);
    }
    moved = before;
}

void paint_text_of(const struct box *b) {
    if (b->kind == INLINE_BOX)       // its text is in the lines of the block around it
        while (b->kind == INLINE_BOX)
            b = b->parent;
    paint_inside((struct box *)b, LINES);
}

void paint_scrolled(struct dots view, float x, float y) {
    paint_view = view;
    page_move = moved = (struct move){ view.x - x, view.y - y };
}

void paint_page(struct dots view, float x, float y) {
    paint_scrolled(view, x, y);
    painted = layer->clip;
    if (draw_notes) {
        const typeof(glasses) others = old_glasses;
        forget_glass();
        old_glasses = glasses;
        glasses = others;
        glasses.count = 0;
    }
    if (!page_box)
        return;
    paint_canvas();
    paint_box(page_box);
    paint_above(0);
}

struct node *paint_find(struct dots view, float x, float y, int at_x, int at_y) {
    struct layer one = { .at = { at_x, at_y, 1, 1 }, .clip = { at_x, at_y, 1, 1 }, .fade = 1 }, *before = layer;
    paint_scrolled(view, x, y);
    found = NULL;
    paint_all_there.count = 0;
    if (!page_box || !dots_both(view, one.clip).wide || !dots_both(view, one.clip).high)
        return NULL;
    layer = &one;
    finding = 1;
    size_t first = page_above.count;  // nothing behind an open dialog can be reached
    while (first && !(node_is(page_above.items[first - 1], W_dialog) && page_above.items[first - 1]->box))
        first--;
    if (first)
        found = page_above.items[first - 1];
    else
        paint_box(page_box);
    paint_above(first ? first - 1 : 0);
    finding = 0;
    layer = before;
    return found ? found : now.page.html;
}
