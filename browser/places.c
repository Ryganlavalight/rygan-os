// How big the parts of a page are and where they are, for scripts, and scrolling them.
#include "script.h"

#define THIS struct node *n = node_this(ctx, this); if (!n) return JS_EXCEPTION

// Everything in here first gives the page its new places, if scripts have changed something.
static struct box *box_of(struct node *n) {
    page_settle();
    return n && n->kind == ELEMENT && node_top(n) == now.page.root ? n->box : NULL;
}

static JSValue list_of_numbers(JSContext *ctx, const float *numbers, int count) {
    const JSValue list = JS_NewArray(ctx);
    for (int i = 0; i < count; i++)
        JS_DefinePropertyValueUint32(ctx, list, i, JS_NewFloat64(ctx, numbers[i]), JS_PROP_C_W_E);
    return list;
}

static struct area on_page(const struct box *b) {  // with the parts of it that are in other columns
    struct edges e = { b->page_x, b->page_y, b->page_x + b->w, b->page_y + b->h };
    for (int i = 1; i < b->part_count; i++) {
        const struct stretch *p = &b->parts[i];
        e = (struct edges){ min2(e.left, b->page_x + p->x), min2(e.top, b->page_y + p->y), max2(e.right, b->page_x + p->x + b->w), max2(e.bottom, b->page_y + p->y + p->h) };
    }
    return (struct area){ e.left, e.top, e.right - e.left, e.bottom - e.top };
}

static const struct box *lines_around(const struct box *b) {  // the box with the lines that it's in, if it's in some
    const struct box *in = b->kind == TEXT_BOX || b->kind == INLINE_BOX ? b->parent : NULL;
    while (in && !in->has_lines)
        in = in->parent;
    return in;
}

static struct area blocks_in(const struct box *b) {  // everything between an inline box and the one that it goes on in
    const struct box *in = lines_around(b), *end = lines_around(b->goes_on);
    struct area a = { in->page_x, in->page_y, in->w, 0 };
    int is_first = 1;
    for (const struct box *c = in->next; c && c != end; c = c->next) {
        if (is_loose(c))
            continue;
        a.y = is_first ? c->page_y : a.y;
        a.high = max2(a.high, c->page_y + c->h - a.y);
        is_first = 0;
    }
    return a;
}

static void unite(struct area *all, struct area a, int counts_lines) {  // a line is an area that has no width, or no height
    if (counts_lines ? !a.wide && !a.high : !a.wide || !a.high)
        return;
    const float right = max2(all->x + all->wide, a.x + a.wide), bottom = max2(all->y + all->high, a.y + a.high);
    if (counts_lines ? !all->wide && !all->high : !all->wide || !all->high)
        *all = a;
    else
        *all = (struct area){ min2(all->x, a.x), min2(all->y, a.y), right - min2(all->x, a.x), bottom - min2(all->y, a.y) };
}

static struct area all_of(const struct box *b, int counts_lines) {
    struct area all = on_page(b);
    for (; b->goes_on; b = b->goes_on) {
        unite(&all, blocks_in(b), counts_lines);
        unite(&all, on_page(b->goes_on), counts_lines);
    }
    return all;
}

FUNCTION(get_place) {            // [left, top, width, height] in the window, or nothing if it can't be seen
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    const struct box *b = box_of(node_of(argv[0]));
    struct area a;
    struct matrix m;
    if (!b && n && n->space == SVG && node_top(n) == now.page.root && svg_measure(n, &a, &m)) {
        const struct edges e = turned_edges((struct edges){ a.x, a.y, a.x + a.wide, a.y + a.high }, m);
        for (b = NULL; !b; n = n->parent)
            b = n->box;
        a = turned_window(b, (struct area){ e.left, e.top, e.right - e.left, e.bottom - e.top });
    } else if (b) {
        a = turned_window(b, all_of(b, 0));
    } else {
        return JS_UNDEFINED;
    }
    return list_of_numbers(ctx, (float[]){ a.x - paint_view.x, a.y - paint_view.y, a.wide, a.high }, 4);
}

FUNCTION(measure_svg) {          // [left, top, width, height] of a part of a drawing in its own numbers, and then the six numbers of the way to the window
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    struct area a;
    struct matrix m;
    page_settle();
    if (!n || n->space != SVG || node_top(n) != now.page.root || !svg_measure(n, &a, &m))
        return JS_UNDEFINED;
    while (!n->box)
        n = n->parent;
    const struct area page = inside_page(n->box), window = turned_window(n->box, page);
    const float x = page.wide ? window.wide / page.wide : 1, y = page.high ? window.high / page.high : 1;
    m = matrix_then(m, (struct matrix){ x, 0, 0, y, window.x - paint_view.x - page.x * x, window.y - paint_view.y - page.y * y });
    return list_of_numbers(ctx, (float[]){ a.x, a.y, a.wide, a.high, m.a, m.b, m.c, m.d, m.e, m.f }, 10);
}

FUNCTION(measure_line) {         // of a drawing: how long it is, or where it is after that much of it
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    struct point p;
    double at = 0;
    const int is_length = JS_IsUndefined(argv[1]);
    if (!n || n->space != SVG || (!is_length && JS_ToFloat64(ctx, &at, argv[1])))
        return JS_UNDEFINED;
    page_settle();
    const float length = svg_length(n, is_length ? NOTHING : max2(0, at), &p);
    return is_length ? JS_NewFloat64(ctx, length) : list_of_numbers(ctx, (float[]){ p.x, p.y }, 2);
}

FUNCTION(get_visible) {          // the same without what's cut off: by the parts around it, up to one of them or null, and by [left, top, right, bottom]
    (void)this, (void)argc;
    double limits[4];
    const struct node *root = node_of(argv[1]);
    const struct box *b = box_of(node_of(argv[0]));
    for (int i = 0; i < 4; i++)
        if (JS_ToFloat64(ctx, &limits[i], argv[2 + i]))
            return JS_EXCEPTION;
    if (!b)
        return JS_UNDEFINED;
    const struct area a = turned_window(b, all_of(b, 0));
    struct edges e = { a.x, a.y, a.x + a.wide, a.y + a.high };
    for (const struct box *f = b->frame; f && !(root && f->node == root); f = f->frame) {
        const struct area in = look_inside(f);
        if (box_clips(f))
            e = (struct edges){ max2(e.left, in.x), max2(e.top, in.y), min2(e.right, in.x + in.wide), min2(e.bottom, in.y + in.high) };
    }
    e = (struct edges){ max2(e.left - paint_view.x, limits[0]), max2(e.top - paint_view.y, limits[1]), min2(e.right - paint_view.x, limits[2]), min2(e.bottom - paint_view.y, limits[3]) };
    return e.left > e.right || e.top > e.bottom ? JS_UNDEFINED : list_of_numbers(ctx, (float[]){ e.left, e.top, e.right - e.left, e.bottom - e.top }, 4);
}

// Where one of the letters of a text is in its lines, where some of the blanks are missing. Scripts count them like UTF-16 does.
static uint32_t place_in_lines(const struct node *text, uint32_t units, const char *lines, uint32_t at, uint32_t end) {
    size_t from = 0;
    for (uint32_t done = 0; done < units && from < text->length; done++) {
        const int is_gap = is_blank(text->text[from]);
        done += (text->text[from] & 0xf8) == 0xf0;
        while (++from < text->length && (text->text[from] & 0xc0) == 0x80)
            ;
        while (at < end && !is_gap && is_blank(lines[at]))
            at++;
        if (at < end && is_gap == is_blank(lines[at]) && !(is_gap && from < text->length && is_blank(text->text[from]) && done + 1 < units))
            while (++at < end && (lines[at] & 0xc0) == 0x80)
                ;
    }
    return at;
}

static float width_up_to(const struct piece *p, const char *text, uint32_t place) {
    struct letters l = { .at = text + p->start, .end = text + p->start + p->length, .style = p->box->style, .stretch = p->stretch };
    while (l.at < text + place && next_letter(&l))
        ;
    return l.x + l.wide;
}

static uint32_t add_rectangle(JSContext *ctx, JSValueConst list, uint32_t count, struct area a) {
    const float numbers[] = { a.x - paint_view.x, a.y - paint_view.y, a.wide, a.high };
    for (int k = 0; k < 4; k++)
        JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewFloat64(ctx, numbers[k]), JS_PROP_C_W_E);
    return count;
}

FUNCTION(get_rectangles) {       // one for each line that a part goes over: left, top, width, height, ... For a text, also from which letter to which
    (void)this;
    struct node *n = node_of(argv[0]);
    page_settle();
    const struct box *b = n && node_top(n) == now.page.root && !node_is(n, W_wbr) ? n->box : NULL;
    const JSValue list = JS_NewArray(ctx);
    int32_t from = 0, to = INT32_MAX;
    uint32_t count = 0;
    if (argc > 2 && (JS_ToInt32(ctx, &from, argv[1]) || JS_ToInt32(ctx, &to, argv[2])))
        return JS_EXCEPTION;
another:;
    const struct box *in = b ? lines_around(b) : NULL;
    const struct lines *lines = in ? in->lines : NULL;
    uint32_t first = -1, last = 0;   // the letters of this text
    for (size_t i = 0; lines && i < lines->piece_count; i++)
        if (lines->pieces[i].box->node == n) {
            first = lines->pieces[i].start < first ? lines->pieces[i].start : first;
            last = lines->pieces[i].start + lines->pieces[i].length > last ? lines->pieces[i].start + lines->pieces[i].length : last;
        }
    const uint32_t start = from && b && n->kind == TEXT ? place_in_lines(n, from, lines->text, first, last) : first;
    const uint32_t end = b && n->kind == TEXT && lines ? place_in_lines(n, to, lines->text, first, last) : last;
    for (size_t i = 0; b && i < (lines ? lines->piece_count : 1); i++) {
        const struct piece *p = lines ? &lines->pieces[i] : NULL;
        struct area a = on_page(b);
        if (p && (p->box->node != n || p->box->part))
            continue;
        if (p)
            a = (struct area){ in->page_x + p->x, in->page_y + p->y, p->w, p->h };
        if (p && n->kind == TEXT) {
            if (p->start + p->length < start || p->start > end)
                continue;
            const float left = start > p->start ? floorf(width_up_to(p, lines->text, start) * 64) / 64 : 0;  // everything has its place in 64ths of a dot
            a.x += left;
            a.wide = ceilf(width_up_to(p, lines->text, end) * 64) / 64 - left;
        }
        count = add_rectangle(ctx, list, count, turned_window(p ? in : b, a));
    }
    if (b && b->goes_on) {
        count = add_rectangle(ctx, list, count, turned_window(in, blocks_in(b)));
        b = b->goes_on;
        goto another;
    }
    return list;
}

// The whole page scrolls instead of its <html>, and on an old page, instead of its <body>.
static int is_window(const struct node *n) {
    return n == (now.page.age == OLD ? now.page.body : now.page.html);
}

enum { OFFSET_W, OFFSET_H, OFFSET_X, OFFSET_Y, CLIENT_W, CLIENT_H, CLIENT_X, CLIENT_Y, SCROLL_W, SCROLL_H };

static struct node *around_of(const struct node *n) {  // offsetParent
    if (!n->box || n == now.page.body || n == now.page.html)
        return NULL;
    const word own = n->box->style->position;
    for (struct node *p = shown_parent(n); p; p = shown_parent(p)) {
        const struct style *s = p->style;
        const int holds = s && s->display != W_inline && holds_away(s);
        if ((holds || (own != W_fixed && (p == now.page.body || (s && s->position != W_static)))
             || (own == W_static && (node_is(p, W_td) || node_is(p, W_th) || node_is(p, W_table))))
            && node_contains(node_root(p), n))  // or it's in an inside that the part doesn't know
            return p->kind == ELEMENT ? p : NULL;
    }
    return NULL;
}

static float left_of(const struct box *b) {  // an inline part starts where its first line does, even if others start further left
    const struct box *in = b->parent;
    while (b->kind == INLINE_BOX && in && !in->has_lines)
        in = in->parent;
    for (size_t i = 0; b->kind == INLINE_BOX && in && in->lines && i < in->lines->piece_count; i++)
        if (in->lines->pieces[i].box == b)
            return in->page_x + in->lines->pieces[i].x;
    return on_page(b).x;
}

static float size_of(struct node *n, const struct box *b, int which) {
    const int is_inline = b->kind == INLINE_BOX;
    const struct node *around = which == OFFSET_X || which == OFFSET_Y ? around_of(n) : NULL;
    const struct box *a = around && !(around == now.page.body && around->style->position == W_static) ? around->box : NULL;
    const float inside_w = is_inline ? 0 : max2(0, b->w - b->border[LEFT] - b->border[RIGHT]), inside_h = is_inline ? 0 : max2(0, b->h - b->border[TOP] - b->border[BOTTOM]);
    switch (which) {
    case OFFSET_W:
        return all_of(b, 1).wide;
    case OFFSET_H:
        return all_of(b, 1).high;
    case OFFSET_X:
        return left_of(b) - (a ? a->page_x + a->border[LEFT] : 0);
    case OFFSET_Y:
        return all_of(b, 1).y - (a ? a->page_y + a->border[TOP] : 0);
    case CLIENT_W:
        return is_window(n) ? screen.wide : inside_w;
    case CLIENT_H:
        return is_window(n) ? screen.high : inside_h;
    case CLIENT_X:
        return is_inline ? 0 : b->border[LEFT];
    case CLIENT_Y:
        return is_inline ? 0 : b->border[TOP];
    case SCROLL_W:
        return is_window(n) ? max2(screen.wide, page_box->reach_right) : is_inline ? 0 : max2(inside_w, b->reach_right - b->border[LEFT]);
    default:
        if (is_window(n))
            return max2(screen.high, page_box->reach_bottom);
        field_measure(n);
        return is_inline ? 0 : max2(inside_h, b->reach_bottom - b->border[TOP]);
    }
}

static JSValue get_size(JSContext *ctx, JSValueConst this, int which) {
    THIS;
    const struct box *b = box_of(n);
    return JS_NewInt32(ctx, b && b->kind != BREAK_BOX && b->kind != CHANCE_BOX ? roundf(size_of(n, b, which)) : 0);
}

FUNCTION(get_around) {
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    return object_of(ctx, box_of(n) ? around_of(n) : NULL);
}

// Scrolling. How far something can go is only known once everything has its place.
static JSValue get_scroll(JSContext *ctx, JSValueConst this, int is_down) {
    THIS;
    if (is_window(n))
        return JS_NewFloat64(ctx, is_down ? now.scroll_y : now.scroll_x);
    return JS_NewFloat64(ctx, box_of(n) ? is_down ? n->scroll_y : n->scroll_x : 0);
}

static void scroll_page(float x, float y) {
    window_scrolled();
    page_scroll_to(x, y);
}

static void scroll_part(struct node *n, float x, float y) {
    float right, down;
    struct box *b = box_of(n);
    if (is_window(n)) {
        scroll_page(x, y);
        return;
    }
    if (!b || b->kind == INLINE_BOX || (!scrolls(b) && field_kind(n) != AREA_FIELD))
        return;
    field_measure(n);
    scroll_room(b, &right, &down);
    x = max2(0, min2(x, right)), y = max2(0, min2(y, down));
    if (x != n->scroll_x || y != n->scroll_y) {
        n->scroll_x = x, n->scroll_y = y;
        news |= PAINT;
        page_scrolled(n);
    }
}

static JSValue set_scroll(JSContext *ctx, JSValueConst this, JSValueConst value, int is_down) {
    THIS;
    double to;
    if (JS_ToFloat64(ctx, &to, value))
        return JS_EXCEPTION;
    to = isfinite(to) ? to : 0;
    page_settle();
    const float x = is_window(n) ? now.scroll_x : n->scroll_x, y = is_window(n) ? now.scroll_y : n->scroll_y;
    scroll_part(n, is_down ? x : to, is_down ? to : y);
    return JS_UNDEFINED;
}

FUNCTION(get_window) {           // [width, height, scrolled right, scrolled down]
    (void)this, (void)argc, (void)argv;
    return list_of_numbers(ctx, (float[]){ screen.wide, screen.high, now.scroll_x, now.scroll_y }, 4);
}

FUNCTION(scroll_window) {
    (void)this, (void)argc;
    double x, y;
    if (JS_ToFloat64(ctx, &x, argv[0]) || JS_ToFloat64(ctx, &y, argv[1]))
        return JS_EXCEPTION;
    page_settle();
    scroll_page(isnan(x) ? 0 : x, isnan(y) ? 0 : y);
    return JS_UNDEFINED;
}

FUNCTION(find_at) {              // the part of the page at this place in the window
    (void)this, (void)argc;
    double x, y;
    if (JS_ToFloat64(ctx, &x, argv[0]) || JS_ToFloat64(ctx, &y, argv[1]))
        return JS_EXCEPTION;
    page_settle();
    if (!page_box || !(x >= 0 && y >= 0 && x < screen.wide && y < screen.high))
        return JS_NULL;
    return object_of(ctx, paint_find(paint_view, now.scroll_x, now.scroll_y, paint_view.x + x, paint_view.y + y));
}

FUNCTION(find_all_at) {          // the same with everything that's behind it
    const JSValue list = JS_NewArray(ctx), first = find_at(ctx, this, argc, argv);
    uint32_t count = 0;
    for (size_t i = JS_IsNull(first) ? 0 : paint_all_there.count; i--;) {
        struct node *n = paint_all_there.items[i];
        size_t k = i + 1;
        while (k < paint_all_there.count && paint_all_there.items[k] != n)
            k++;
        if (k == paint_all_there.count)
            JS_DefinePropertyValueUint32(ctx, list, count++, object_of(ctx, n), JS_PROP_C_W_E);
    }
    JS_FreeValue(ctx, first);
    return list;
}

static float scroll_by(int way, float from, float to, float start, float end) {  // so that from..to gets between start and end
    const float before = from - start, behind = to - end;
    if (way == IF_NEEDED)
        way = to <= start || from >= end ? IN_MIDDLE : CLOSEST;
    if (way == CLOSEST)
        return before < 0 && behind < 0 ? max2(before, behind) : before > 0 && behind > 0 ? min2(before, behind) : 0;
    return way == AT_START ? before : way == AT_END ? behind : (before + behind) / 2;
}

static struct area without_padding(struct area a, const struct style *s) {  // where a menu that stays there would cover it
    float by[4];
    for (int i = 0; i < 4; i++)
        by[i] = s->scroll_padding[i].kind == AUTO ? 0 : length_of(s->scroll_padding[i], i % 2 ? a.wide : a.high);
    return (struct area){ a.x + by[LEFT], a.y + by[TOP], max2(0, a.wide - by[LEFT] - by[RIGHT]), max2(0, a.high - by[TOP] - by[BOTTOM]) };
}

static struct area with_margin(const struct box *b) {
    const struct area a = turned_window(b, on_page(b));
    const struct length *m = b->style->scroll_margin;
    return (struct area){ a.x - m[LEFT].px, a.y - m[TOP].px, a.wide + m[LEFT].px + m[RIGHT].px, a.high + m[TOP].px + m[BOTTOM].px };
}

void page_show(struct node *n, int down, int right) {
    const struct box *b = n->box;
    for (const struct box *f = b ? b->frame : NULL; f; f = f->frame) {
        if (!box_clips(f) || !f->node || f->part || !is_scroller(f))
            continue;
        const struct area a = with_margin(b), in = without_padding(look_inside(f), f->style);
        scroll_part(f->node, f->node->scroll_x + scroll_by(right, a.x, a.x + a.wide, in.x, in.x + in.wide),
                    f->node->scroll_y + scroll_by(down, a.y, a.y + a.high, in.y, in.y + in.high));
    }
    if (b && !b->is_pinned) {
        const struct dots v = paint_view;
        const struct area a = with_margin(b), in = without_padding((struct area){ v.x, v.y, v.wide, v.high }, now.page.html->style);
        page_scroll_to(now.scroll_x + scroll_by(right, a.x, a.x + a.wide, in.x, in.x + in.wide), now.scroll_y + scroll_by(down, a.y, a.y + a.high, in.y, in.y + in.high));
    }
}

FUNCTION(show_part) {            // scrollIntoView(): it, and how it should be from top to bottom and from left to right
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    int down, right;
    const struct box *b = box_of(n);
    if (JS_ToInt32(ctx, &down, argv[1]) || JS_ToInt32(ctx, &right, argv[2]))
        return JS_EXCEPTION;
    if (b) {
        window_scrolled();
        page_show(n, down, right);
    }
    return JS_UNDEFINED;
}

// innerText: what someone sees, with a new line wherever the page has one.
struct seen { chars text; int blank, lines, is_new; };  // what comes before the next letter

static void see(struct seen *s, const char *text, size_t length) {
    if (s->text.count)
        for (int i = 0; i < s->lines; i++)
            ADD(&s->text) = '\n';
    if (s->blank && !s->lines && s->text.count && s->text.items[s->text.count - 1] != '\n')
        ADD(&s->text) = ' ';
    s->blank = s->lines = 0;
    for (size_t i = 0; i < length; i++)
        ADD(&s->text) = text[i];
}

static void see_text(struct seen *s, const struct node *n, const struct style *style) {
    const word way = style->white_space;
    const int keeps = way == W_preserve || way == W_break_spaces, keeps_lines = keeps || way == W_preserve_breaks;
    for (size_t i = 0; i < n->length;) {
        const size_t from = i;
        const int is_break = n->text[i] == '\n' && keeps_lines;
        if (is_break || (is_blank(n->text[i]) && !keeps)) {
            i++;
            if (is_break)
                s->blank = 0, see(s, "\n", 1);
            else
                s->blank = s->lines ? 0 : 1;
            continue;
        }
        while (i < n->length && (keeps ? n->text[i] != '\n' : !is_blank(n->text[i])))
            i++;
        char copy[256];
        for (size_t at = from; at < i; at += sizeof copy) {
            const size_t count = i - at < sizeof copy ? i - at : sizeof copy;
            for (size_t c = 0; c < count; c++)
                copy[c] = style->text_transform == W_uppercase && n->text[at + c] >= 'a' && n->text[at + c] <= 'z' ? n->text[at + c] - 32
                          : style->text_transform == W_lowercase ? small(n->text[at + c]) : n->text[at + c];
            see(s, copy, count);
        }
    }
}

static int breaks_around(const struct node *n) {  // 1 for a block, and 2 for a paragraph
    const word d = n->style->display;
    if (node_is(n, W_p))
        return 2;
    return d == W_block || d == W_flex || d == W_grid || d == W_table || d == W_list_item || d == W_flow_root || d == W_table_caption || d == W_table_row;
}

static void see_part(struct seen *s, const struct node *top) {
    for (const struct node *n = top->first; n; n = n->after) {
        if (n->kind == TEXT && top->style && top->style->visibility == W_visible)
            see_text(s, n, top->style);
        if (n->kind != ELEMENT || !n->style || n->style->display == W_none)
            continue;
        if (node_is(n, W_br)) {
            s->blank = 0;
            see(s, "\n", 1);
            continue;
        }
        if (field_is(n) && !node_is(n, W_button) && !node_is(n, W_fieldset))
            continue;
        const int around = breaks_around(n), is_cell = n->style->display == W_table_cell;
        if (around)
            s->lines = s->lines > around ? s->lines : around, s->blank = 0;
        see_part(s, n);
        const struct node *next = n->after;
        while (next && next->kind != ELEMENT)
            next = next->after;
        if (is_cell && next && next->style && next->style->display == W_table_cell)
            s->blank = 0, see(s, "\t", 1);
        if (around)
            s->lines = s->lines > around ? s->lines : around, s->blank = 0;
    }
}

FUNCTION(get_seen) {
    (void)this, (void)argc;
    struct seen s = { 0 };
    struct node *n = node_of(argv[0]);
    if (box_of(n))
        see_part(&s, n);
    const JSValue text = new_text(ctx, s.text.items ? s.text.items : "", s.text.count);
    free(s.text.items);
    return text;
}

FUNCTION(is_on_line) {           // like a part of a text, so it has no size of its own
    (void)this, (void)argc;
    const struct box *b = box_of(node_of(argv[0]));
    return JS_NewBool(ctx, b && b->kind == INLINE_BOX);
}

FUNCTION(is_shown) {
    (void)this, (void)argc;
    return JS_NewBool(ctx, box_of(node_of(argv[0])) != NULL);
}

const struct functions place_functions[] = {
    FUNCTIONS("HTMLElement", JS_CGETSET_MAGIC_DEF("offsetWidth", get_size, NULL, OFFSET_W), JS_CGETSET_MAGIC_DEF("offsetHeight", get_size, NULL, OFFSET_H),
              JS_CGETSET_MAGIC_DEF("offsetLeft", get_size, NULL, OFFSET_X), JS_CGETSET_MAGIC_DEF("offsetTop", get_size, NULL, OFFSET_Y)),
    FUNCTIONS("Element", JS_CGETSET_MAGIC_DEF("clientWidth", get_size, NULL, CLIENT_W), JS_CGETSET_MAGIC_DEF("clientHeight", get_size, NULL, CLIENT_H),
              JS_CGETSET_MAGIC_DEF("clientLeft", get_size, NULL, CLIENT_X), JS_CGETSET_MAGIC_DEF("clientTop", get_size, NULL, CLIENT_Y),
              JS_CGETSET_MAGIC_DEF("scrollWidth", get_size, NULL, SCROLL_W), JS_CGETSET_MAGIC_DEF("scrollHeight", get_size, NULL, SCROLL_H),
              JS_CGETSET_MAGIC_DEF("scrollLeft", get_scroll, set_scroll, 0), JS_CGETSET_MAGIC_DEF("scrollTop", get_scroll, set_scroll, 1)),
    FUNCTIONS("native", JS_CFUNC_DEF("place", 1, get_place), JS_CFUNC_DEF("visible", 6, get_visible), JS_CFUNC_DEF("rectangles", 1, get_rectangles), JS_CFUNC_DEF("around", 1, get_around), JS_CFUNC_DEF("window", 0, get_window),
              JS_CFUNC_DEF("scroll", 2, scroll_window), JS_CFUNC_DEF("at", 2, find_at), JS_CFUNC_DEF("allAt", 2, find_all_at), JS_CFUNC_DEF("showPart", 3, show_part),
              JS_CFUNC_DEF("seen", 1, get_seen), JS_CFUNC_DEF("isShown", 1, is_shown), JS_CFUNC_DEF("isOnLine", 1, is_on_line), JS_CFUNC_DEF("svg", 1, measure_svg), JS_CFUNC_DEF("svgLine", 2, measure_line)),
    { 0 }
};
