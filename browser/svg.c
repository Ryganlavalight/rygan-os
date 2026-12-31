// Drawings: SVG, which is what most icons and logos are made of.
// shortcut: no filters, no arrows at the ends of lines and no text along a line, until a page needs them.
#include "paint.h"

struct sight { float w, h; };    // how big the drawing is, in its own numbers. Sizes in % go by that
static int FLEETING only_covers;          // shapes only say what they cover, for cutting something else to their form
// Scripts want to know how big the parts of a drawing are, and the mouse which of them it's on. Then nothing is drawn.
static FLEETING enum { DRAWS, MEASURES, FINDS } job;
static struct edges reach;                // what was measured so far
static const struct node *found;          // the last one that covers the dot
static const struct node *only;           // measures nothing else of a text

static void draw_part(const struct node *n, struct matrix m, struct sight in);

static float scale_of(struct matrix m) {
    return max2(1e-3f, sqrtf(fabsf(m.a * m.d - m.b * m.c)));
}

// Reading numbers. In a path, they can stand right behind each other, like in "M1-.5.5".
struct numbers { const char *at, *end; };

static void skip(struct numbers *t) {
    while (t->at < t->end && (is_blank(*t->at) || *t->at == ','))
        t->at++;
}

static int next_number(struct numbers *t, float *number) {
    skip(t);
    const char *start = t->at;
    *number = read_float(&t->at, t->end);
    if (t->at == start)
        return 0;
    if (t->at < t->end && *t->at == '.' && !memchr(start, '.', t->at - start))  // "1." is a number, too
        t->at++;
    return 1;
}

static int next_flag(struct numbers *t, float *flag) {
    skip(t);
    if (t->at >= t->end || (*t->at != '0' && *t->at != '1'))
        return 0;
    *flag = *t->at++ == '1';
    return 1;
}

static float read_size(const char *text, float font_size, float whole, float usual) {
    static const struct { const char *name; float px; } units[] = { { "pt", 96 / 72.0f }, { "pc", 16 }, { "mm", 96 / 25.4f }, { "cm", 96 / 2.54f }, { "in", 96 } };
    struct numbers t = { text, text ? text + strlen(text) : text };
    float number;
    if (!text || !next_number(&t, &number))
        return usual;
    if (*t.at == '%')
        return number * whole / 100;
    if (same(t.at, 2, "em"))
        return number * font_size;
    if (same(t.at, 3, "rem"))
        return number * root_font_size;
    for (size_t i = 0; i < sizeof units / sizeof *units; i++)
        if (same(t.at, 2, units[i].name))
            return number * units[i].px;
    return number;
}

static float size_of(const struct node *n, word name, float whole, float usual) {
    return read_size(node_value(n, name), n->style ? n->style->font_size : 16, whole, usual);
}

// A width or a height can come from a style sheet, too.
static float extent_of(const struct node *n, int is_height, struct sight in, float usual) {
    const struct length *given = n->style ? is_height ? &n->style->height : &n->style->width : NULL;
    const float whole = is_height ? in.h : in.w, size = given ? length_of(*given, whole) : NOTHING;
    return size != NOTHING ? size : size_of(n, is_height ? W_height : W_width, whole, usual);
}

static struct matrix read_transform(const char *text) {
    struct numbers t = { text, text ? text + strlen(text) : text };
    struct matrix m = same_place;
    for (skip(&t); t.at < t.end; skip(&t)) {
        const char *name = t.at;
        float v[6] = { 0 };
        int count = 0;
        while (t.at < t.end && is_letter(*t.at))
            t.at++;
        const size_t length = t.at - name;
        while (t.at < t.end && *t.at != '(')
            t.at++;
        t.at += t.at < t.end;
        while (count < 6 && next_number(&t, &v[count]))
            count++;
        while (t.at < t.end && *t.at != ')')
            t.at++;
        t.at += t.at < t.end;
        const float turn = v[0] * (float)M_PI / 180;
        struct matrix step = same_place;
        if (same(name, length, "matrix"))
            step = (struct matrix){ v[0], v[1], v[2], v[3], v[4], v[5] };
        else if (same(name, length, "translate"))
            step.e = v[0], step.f = v[1];
        else if (same(name, length, "scale"))
            step.a = v[0], step.d = count > 1 ? v[1] : v[0];
        else if (same(name, length, "skewX"))
            step.c = tanf(turn);
        else if (same(name, length, "skewY"))
            step.b = tanf(turn);
        else if (same(name, length, "rotate"))
            step = matrix_then(matrix_then((struct matrix){ 1, 0, 0, 1, -v[1], -v[2] }, (struct matrix){ cosf(turn), sinf(turn), -sinf(turn), cosf(turn), 0, 0 }),
                               (struct matrix){ 1, 0, 0, 1, v[1], v[2] });
        m = matrix_then(step, m);
    }
    return m;
}

// The letters in a path say what comes next: m moves the pen, l draws a line, c a curve and so on. Small ones go by where the pen is.
static void read_path(struct shape *s, const char *text) {
    struct numbers t = { text, text + strlen(text) };
    struct point pen = { 0 }, start = { 0 }, bend = { 0 };  // the last one is where the curve before this one came from
    char now = 0, before = 0;
    for (skip(&t); t.at < t.end; skip(&t)) {
        if (is_letter(*t.at))
            now = *t.at++;
        else if (!now || small(now) == 'z')
            return;
        const char kind = small(now);
        const char *const all = "mlhvcsqtaz", *place = strchr(all, kind);
        const int counts[] = { 2, 2, 1, 1, 6, 4, 4, 2, 7, 0 }, count = place && kind ? counts[place - all] : -1;
        const struct point from = now >= 'a' ? pen : (struct point){ 0, 0 };
        float v[7];
        if (count < 0)
            return;
        for (int i = 0; i < count; i++)
            if (!(kind == 'a' && (i == 3 || i == 4) ? next_flag : next_number)(&t, &v[i]))
                return;
        if (kind == 'z') {
            shape_close(s);
            pen = start;
        } else if (kind == 'h') {
            pen.x = from.x + v[0];
        } else if (kind == 'v') {
            pen.y = from.y + v[0];
        } else {
            const struct point mirrored = { 2 * pen.x - bend.x, 2 * pen.y - bend.y };
            const struct point first = { from.x + v[0], from.y + v[1] }, to = { from.x + v[count - 2], from.y + v[count - 1] };
            if (kind == 'm') {
                shape_move(s, to.x, to.y);
                start = to;
                now = now == 'm' ? 'l' : 'L';  // more numbers after it are lines
            } else if (kind == 'c') {
                bend = (struct point){ from.x + v[2], from.y + v[3] };
                shape_cubic(s, first.x, first.y, bend.x, bend.y, to.x, to.y);
            } else if (kind == 's') {
                const struct point one = before == 'c' || before == 's' ? mirrored : pen;
                bend = first;
                shape_cubic(s, one.x, one.y, bend.x, bend.y, to.x, to.y);
            } else if (kind == 'q' || kind == 't') {
                bend = kind == 'q' ? first : before == 'q' || before == 't' ? mirrored : pen;
                shape_curve(s, bend.x, bend.y, to.x, to.y);
            } else if (kind == 'a') {
                shape_arc(s, v[0], v[1], v[2] * (float)M_PI / 180, v[3], v[4], to.x, to.y);
            }
            pen = to;
        }
        if (kind == 'l' || kind == 'h' || kind == 'v')
            shape_line(s, pen.x, pen.y);
        before = kind;
    }
}

// The lines of a shape. Returns 0 if the part is something else.
static int outline_of(const struct node *n, struct shape *s, struct sight in) {
    const float round = sqrtf((in.w * in.w + in.h * in.h) / 2);
    const char *text;
    switch (n->name) {
    case W_path:
        if ((text = node_value(n, W_d)))
            read_path(s, text);
        return 1;
    case W_rect: {
        const struct area area = { size_of(n, W_x, in.w, 0), size_of(n, W_y, in.h, 0), extent_of(n, 0, in, 0), extent_of(n, 1, in, 0) };
        float rx = size_of(n, W_rx, in.w, NOTHING), ry = size_of(n, W_ry, in.h, rx);
        rx = max2(0, min2(rx == NOTHING ? ry : rx, area.wide / 2)), ry = max2(0, min2(ry, area.high / 2));
        if (area.wide > 0 && area.high > 0)
            shape_round(s, area, rx && ry ? (float[8]){ rx, ry, rx, ry, rx, ry, rx, ry } : NULL);
        return 1;
    }
    case W_circle: case W_ellipse: {
        const float r = size_of(n, W_r, round, 0), rx = n->name == W_circle ? r : size_of(n, W_rx, in.w, 0), ry = n->name == W_circle ? r : size_of(n, W_ry, in.h, 0);
        if (rx > 0 && ry > 0)
            shape_oval(s, size_of(n, W_cx, in.w, 0), size_of(n, W_cy, in.h, 0), rx, ry);
        return 1;
    }
    case W_line:
        shape_move(s, size_of(n, W_x1, in.w, 0), size_of(n, W_y1, in.h, 0));
        shape_line(s, size_of(n, W_x2, in.w, 0), size_of(n, W_y2, in.h, 0));
        return 1;
    case W_polyline: case W_polygon:
        if ((text = node_value(n, W_points))) {
            struct numbers t = { text, text + strlen(text) };
            struct point p;
            while (next_number(&t, &p.x) && next_number(&t, &p.y))
                (s->points.count ? shape_line : shape_move)(s, p.x, p.y);
            if (n->name == W_polygon)
                shape_close(s);
        }
        return 1;
    }
    return 0;
}

static struct area box_around(const struct shape *s) {
    float left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
    for (size_t i = 0; i < s->points.count; i++) {
        const struct point p = s->points.items[i];
        left = min2(left, p.x), top = min2(top, p.y), right = max2(right, p.x), bottom = max2(bottom, p.y);
    }
    return right >= left ? (struct area){ left, top, right - left, bottom - top } : (struct area){ 0 };
}

// What "url(#name)" or "#name" stands for.
static struct node *linked(const struct node *n, const char *link, size_t length) {
    const char *name = link ? memchr(link, '#', length) : NULL;
    size_t size = 0;
    if (!name)
        return NULL;
    for (name++; name + size < link + length && !strchr("\"')", name[size]); size++)
        ;
    return node_by_id(n, name, size);
}

static const char *link_of(const struct node *n) {
    const char *link = node_value(n, W_href);
    return link ? link : node_value(n, word_of("xlink:href", 10));
}

static struct node *next_gradient(const struct node *n) {
    const char *link = link_of(n);
    return link ? linked(n, link, strlen(link)) : NULL;
}

// A gradient can take what it doesn't say from another one.
static const char *said(const struct node *g, word name) {
    const char *value = NULL;
    for (int i = 0; g && !value && i < 10; i++, g = next_gradient(g))
        value = node_value(g, name);
    return value;
}

static const struct node *with_parts(const struct node *g) {
    for (int i = 0; g && i < 10; i++, g = next_gradient(g))
        for (const struct node *c = g->first; c; c = c->after)
            if (c->kind == ELEMENT)
                return g;
    return NULL;
}

static int is_said(const struct node *g, word name, const char *value) {
    const char *is = said(g, name);
    return is && same(is, strlen(is), value);
}

static int read_shades(const struct node *g, uint32_t shades[SHADES]) {
    struct shade stops[66];
    int count = 1;
    for (const struct node *c = (g = with_parts(g)) ? g->first : NULL; c && count < 65; c = c->after) {
        if (c->kind != ELEMENT || c->name != W_stop || !c->style)
            continue;
        const float at = max2(count > 1 ? stops[count - 1].at : 0, min2(1, size_of(c, W_offset, 1, 0)));
        const uint32_t color = c->style->stop_color, alpha = (color >> 24) * max2(0, min2(1, c->style->stop_opacity)) + 0.5f;
        stops[count++] = (struct shade){ at, (color & 0xffffff) | alpha << 24 };
    }
    if (count == 1)
        return 0;
    stops[0] = (struct shade){ 0, stops[1].color };
    stops[count] = (struct shade){ 1, stops[count - 1].color };
    mix_shades(stops, count + 1, 0, shades);
    return 1;
}

// From a unit square to where the gradient is.
static struct matrix unit_of(const struct node *g, word units, word transform, struct area box, struct matrix m) {
    if (transform)
        m = matrix_then(read_transform(said(g, transform)), is_said(g, units, "userSpaceOnUse") ? m : matrix_then((struct matrix){ box.wide, 0, 0, box.high, box.x, box.y }, m));
    return m;
}

static int gradient_of(const struct node *g, struct area box, struct matrix m, struct sight in, struct paint *paint) {
    static uint32_t shades[SHADES];
    const int is_free = is_said(g, W_gradientunits, "userSpaceOnUse");
    const float w = is_free ? in.w : 1, h = is_free ? in.h : 1, size = g->style ? g->style->font_size : 16;
    if (!read_shades(g, shades) || (!is_free && (box.wide <= 0 || box.high <= 0)))
        return 0;
    struct matrix unit;
    if (g->name == W_lineargradient) {
        const float x = read_size(said(g, W_x1), size, w, 0), y = read_size(said(g, W_y1), size, h, 0);
        const float right = read_size(said(g, W_x2), size, w, w) - x, down = read_size(said(g, W_y2), size, h, 0) - y;
        unit = (struct matrix){ right, down, -down, right, x, y };
    } else {  // shortcut: the light is always in the middle, until a page has it somewhere else (fx and fy)
        const float r = read_size(said(g, W_r), size, sqrtf((w * w + h * h) / 2), sqrtf((w * w + h * h) / 2) / 2);
        unit = (struct matrix){ r, 0, 0, r, read_size(said(g, W_cx), size, w, w / 2), read_size(said(g, W_cy), size, h, h / 2) };
    }
    const struct matrix all = matrix_then(unit, unit_of(g, W_gradientunits, W_gradienttransform, box, m));
    if (fabsf(all.a * all.d - all.b * all.c) < 1e-9f) {
        *paint = (struct paint){ .kind = PLAIN, .color = 0, .alpha = 1 };
        const uint32_t last = shades[SHADES - 1], alpha = last >> 24;
        for (int part = 0; part < 24 && alpha; part += 8)
            paint->color |= (last >> part & 255) * 255 / alpha << part;
        paint->color |= alpha << 24;
        return 1;
    }
    *paint = (struct paint){ .kind = g->name == W_lineargradient ? LINEAR : RADIAL, .alpha = 1, .colors = shades, .last = 1, .from_window = matrix_back(all),
                             .repeats = is_said(g, W_spreadmethod, "repeat"), .reflects = is_said(g, W_spreadmethod, "reflect") };
    return 1;
}

static struct matrix view_of(const struct node *n, struct sight *in);

// A pattern is a small drawing that repeats. Its dots have to be freed later.
static int pattern_of(const struct node *p, struct area box, struct matrix m, struct sight in, struct paint *paint) {
    const int is_free = is_said(p, W_patternunits, "userSpaceOnUse"), is_boxed = is_said(p, W_patterncontentunits, "objectBoundingBox");
    const float w = is_free ? in.w : 1, h = is_free ? in.h : 1, by_x = is_free ? 1 : box.wide, by_y = is_free ? 1 : box.high;
    struct area area = { read_size(said(p, W_x), 16, w, 0) * by_x, read_size(said(p, W_y), 16, h, 0) * by_y, read_size(said(p, W_width), 16, w, 0) * by_x,
                         read_size(said(p, W_height), 16, h, 0) * by_y };
    static int FLEETING depth;
    const struct node *from = with_parts(p);
    if (!from || area.wide <= 0 || area.high <= 0 || depth > 3)
        return 0;
    if (!is_free)
        area.x += box.x, area.y += box.y;
    m = matrix_then(read_transform(said(p, W_patterntransform)), m);
    const float scale = scale_of(m);
    const int wide = max2(1, min2(2000, ceilf(area.wide * scale))), high = max2(1, min2(2000, ceilf(area.high * scale)));
    const struct matrix fit = { wide / area.wide, 0, 0, high / area.high, 0, 0 };
    struct sight inside = { area.wide, area.high };
    struct matrix own = node_value(from, W_viewbox) ? view_of(from, &inside) : (struct matrix){ 1, 0, 0, 1, is_free || !is_boxed ? -area.x : 0, is_free || !is_boxed ? -area.y : 0 };
    if (is_boxed && !node_value(from, W_viewbox))
        own = matrix_then((struct matrix){ box.wide, 0, 0, box.high, 0, 0 }, own);
    struct layer tile;
    depth++;
    layer_start(&tile, (struct dots){ 0, 0, wide, high });
    for (const struct node *c = from->first; c; c = c->after)
        draw_part(c, matrix_then(own, fit), inside);
    layer = tile.below;
    depth--;
    const struct matrix back = matrix_back(matrix_then((struct matrix){ area.wide / wide, 0, 0, area.high / high, area.x, area.y }, m));
    *paint = (struct paint){ .kind = PICTURE, .alpha = 1, .dots = tile.dots, .wide = wide, .high = high, .from_window = back, .repeats_x = 1, .repeats_y = 1,
                             .step_x = wide, .step_y = high };
    return 1;
}

static int paint_of(const struct node *n, const struct ink *ink, const struct shape *shape, struct matrix m, struct sight in, struct paint *paint) {
    if (ink->kind == INK || ink->kind == INK_CURRENT) {
        *paint = plain(ink->kind == INK ? ink->color : n->style->color);
        return 1;
    }
    const struct node *from = ink->kind == INK_FROM ? linked(n, ink->address, ink->length) : NULL;
    if (from && (from->name == W_lineargradient || from->name == W_radialgradient))
        return gradient_of(from, box_around(shape), m, in, paint);
    return from && from->name == W_pattern && pattern_of(from, box_around(shape), m, in, paint);
}

static void measure(const struct shape *shape, struct matrix m) {
    for (size_t i = 0; i < shape->points.count; i++) {
        const struct point p = shape->points.items[i];
        const float x = m.a * p.x + m.c * p.y + m.e, y = m.b * p.x + m.d * p.y + m.f;
        reach = (struct edges){ min2(reach.left, x), min2(reach.top, y), max2(reach.right, x), max2(reach.bottom, y) };
    }
}

static int is_hit(const struct shape *shape, struct matrix m, enum filling filling) {
    const struct mask mask = mask_of(shape, m, filling, layer->clip);
    const int is = mask.cover && mask.at.wide && mask.at.high && mask.cover[0];
    free(mask.cover);
    return is;
}

static void find_outline(const struct node *n, const struct shape *shape, struct matrix m, struct sight in) {
    const struct style *s = n->style;
    const float wide = length_of(s->stroke_width, sqrtf((in.w * in.w + in.h * in.h) / 2));
    const int by_all = s->pointer_events == W_all, takes = s->pointer_events != W_none && (by_all || s->visibility == W_visible);
    if (takes && (by_all || s->fill.kind != NO_INK) && is_hit(shape, m, s->fill_rule == W_evenodd ? EVEN_ODD : NOT_ZERO))
        found = n;
    if (!takes || !(by_all || s->stroke.kind != NO_INK) || wide <= 0)
        return;
    struct shape line = { .detail = shape->detail };
    shape_stroke(&line, shape, &(struct stroke){ wide, s->miter, s->line_cap, s->line_join, s->dashes, s->dash_count, s->dash_start });
    if (is_hit(&line, m, NOT_ZERO))
        found = n;
    shape_free(&line);
}

static void take_room(const struct node *n, struct area area, struct matrix m) {  // of a text or a picture
    struct shape shape = { 0 };
    shape_round(&shape, area, NULL);
    if (job == MEASURES)
        measure(&shape, m);
    else if (n->style->visibility == W_visible && n->style->pointer_events != W_none && is_hit(&shape, m, SIMPLE))
        found = n;
    shape_free(&shape);
}

static void draw_outline(const struct node *n, const struct shape *shape, struct matrix m, struct sight in) {
    const struct style *s = n->style;
    struct paint paint;
    if (job != DRAWS) {
        if (job == MEASURES)
            measure(shape, m);
        else
            find_outline(n, shape, m, in);
        return;
    }
    if (s->visibility != W_visible || !shape->points.count)
        return;
    if (only_covers) {
        paint = plain(0xff000000);
        draw_shape(shape, m, s->clip_rule == W_evenodd ? EVEN_ODD : NOT_ZERO, &paint);
        return;
    }
    for (int i = 0; i < 2; i++) {
        const int is_line = i != (s->stroke_first == W_stroke);
        const float wide = is_line ? length_of(s->stroke_width, sqrtf((in.w * in.w + in.h * in.h) / 2)) : 1;
        if (wide <= 0 || !paint_of(n, is_line ? &s->stroke : &s->fill, shape, m, in, &paint))
            continue;
        paint.alpha = max2(0, min2(1, is_line ? s->stroke_opacity : s->fill_opacity));
        if (is_line) {
            const struct stroke stroke = { wide, s->miter, s->line_cap, s->line_join, s->dashes, s->dash_count, s->dash_start };
            struct shape line = { .detail = shape->detail };
            shape_stroke(&line, shape, &stroke);
            draw_shape(&line, m, NOT_ZERO, &paint);
            shape_free(&line);
        } else {
            draw_shape(shape, m, s->fill_rule == W_evenodd ? EVEN_ODD : NOT_ZERO, &paint);
        }
        if (paint.kind == PICTURE)
            free((void *)paint.dots);
    }
}

// Text. Every part of it can say where it stands, and all that comes after such a place moves together, for example to be centered.
struct run { const struct node *node; size_t start, length; float x, y, wide; int starts, letters; };
struct writing { LIST(char) text; LIST(struct run) runs; float x, y; int starts; };

static void collect_text(struct writing *w, const struct node *n, struct sight in) {
    const float x = size_of(n, W_x, in.w, NOTHING), y = size_of(n, W_y, in.h, NOTHING);
    w->starts |= x != NOTHING || y != NOTHING;
    w->x = x != NOTHING ? x : w->x, w->y = y != NOTHING ? y : w->y;
    w->x += size_of(n, W_dx, in.w, 0), w->y += size_of(n, W_dy, in.h, 0);
    for (const struct node *c = n->first; c; c = c->after) {
        if (c->kind == ELEMENT && c->style && c->style->display != W_none && (c->name == W_tspan || c->name == W_a))
            collect_text(w, c, in);
        if (c->kind != TEXT || !n->style)
            continue;
        struct run r = { .node = n, .start = w->text.count, .y = w->y, .starts = w->starts };
        for (size_t i = 0; i < c->length; i++) {
            const char letter = is_blank(c->text[i]) ? ' ' : c->text[i];
            if (letter == ' ' && (!w->text.count || w->text.items[w->text.count - 1] == ' '))
                continue;
            ADD(&w->text) = letter;
            r.letters += (letter & 0xc0) != 0x80;
        }
        r.length = w->text.count - r.start;
        if (!r.length)
            continue;
        r.x = w->x;
        r.wide = text_width(n->style, w->text.items + r.start, r.length);
        w->x += r.wide;
        w->starts = 0;
        ADD(&w->runs) = r;
    }
}

static const char *around(const struct node *n, word name) {  // what the part says, or something around it
    const char *value = NULL;
    for (; n && n->space == SVG && !value; n = n->parent)
        value = node_value(n, name);
    return value ? value : "";
}

static void draw_text(const struct node *n, struct matrix m, struct sight in) {
    struct writing w = { .starts = 1 };
    collect_text(&w, n, in);
    for (size_t i = 0, end; i < w.runs.count; i = end) {
        const struct run *first = &w.runs.items[i];
        const struct style *s = first->node->style;
        int letters = 0;
        for (end = i; end < w.runs.count && (end == i || !w.runs.items[end].starts); end++)
            letters += w.runs.items[end].letters;
        if (end == w.runs.count && w.text.items[w.text.count - 1] == ' ') {  // a blank at the end doesn't count
            struct run *last = &w.runs.items[end - 1];
            last->length--, last->letters--, letters--;
            last->wide = text_width(last->node->style, w.text.items + last->start, last->length);
        }
        float wide = w.runs.items[end - 1].x + w.runs.items[end - 1].wide - first->x, more = 0;
        const float wanted = size_of(first->node, W_textlength, in.w, NOTHING);
        if (wanted != NOTHING && letters > 1)  // the letters move apart, so that it's as long as it says
            more = (wanted - wide) / (letters - 1), wide = wanted;
        const float left = s->text_anchor == W_middle ? -wide / 2 : s->text_anchor == W_end ? -wide : 0;
        const char *line = around(first->node, W_dominant_baseline);
        const float down = !strcmp(line, "middle") || !strcmp(line, "central") ? s->font_size * 0.35f : !strcmp(line, "hanging") ? s->font_size * 0.8f : 0;
        int count = 0;
        for (size_t k = i; k < end; k++) {
            const struct run *r = &w.runs.items[k];
            if (job != DRAWS) {
                const struct style *own = r->node->style;
                const struct node *in = r->node;
                while (only && in && in != only)
                    in = in->parent;
                if (only && !in)
                    continue;
                take_room(r->node, (struct area){ r->x + left, r->y + down - letters_up(own), r->wide, letters_up(own) + letters_down(own) }, m);
                continue;
            }
            struct shape shape = { .detail = scale_of(m) };
            struct letters l = { .at = w.text.items + r->start, .end = w.text.items + r->start + r->length, .style = r->node->style };
            while (next_letter(&l))
                font_outline(l.now.font, l.now.glyph, l.now.size, r->x + left + l.x + more * count++, r->y + down, 0, &shape);
            draw_outline(r->node, &shape, m, in);
            shape_free(&shape);
        }
    }
    free(w.text.items);
    free(w.runs.items);
}

// How the numbers of a drawing fit into the room that it has: "viewBox" and "preserveAspectRatio".
static struct matrix view_of(const struct node *n, struct sight *in) {
    const char *view = node_value(n, W_viewbox), *way = node_value(n, W_preserveaspectratio);
    struct numbers t = { view, view ? view + strlen(view) : view };
    float v[4];
    for (int i = 0; i < 4; i++)
        if (!view || !next_number(&t, &v[i]))
            return same_place;
    if (v[2] <= 0 || v[3] <= 0)
        return same_place;
    float by_x = in->w / v[2], by_y = in->h / v[3], x = 0, y = 0;
    way = way ? way : "";
    if (!strstr(way, "none")) {
        const float by = strstr(way, "slice") ? max2(by_x, by_y) : min2(by_x, by_y), room_x = in->w - v[2] * by, room_y = in->h - v[3] * by;
        x = strstr(way, "xMin") ? 0 : strstr(way, "xMax") ? room_x : room_x / 2;
        y = strstr(way, "YMin") ? 0 : strstr(way, "YMax") ? room_y : room_y / 2;
        by_x = by_y = by;
    }
    *in = (struct sight){ v[2], v[3] };
    return (struct matrix){ by_x, 0, 0, by_y, x - v[0] * by_x, y - v[1] * by_y };
}

static void draw_all(const struct node *n, struct matrix m, struct sight in) {
    for (const struct node *c = n->first; c; c = c->after)
        draw_part(c, m, in);
}

// A drawing in a drawing. What's outside of its room is cut off.
static void draw_view(const struct node *n, struct matrix m, float w, float h) {
    const char *overflow = node_value(n, W_overflow);
    struct sight in = { w, h };
    const struct matrix own = matrix_then(view_of(n, &in), m);
    if (job == MEASURES || (overflow && !strcmp(overflow, "visible"))) {
        draw_all(n, own, in);
        return;
    }
    struct shape room = { 0 };
    shape_round(&room, (struct area){ 0, 0, w, h }, NULL);
    struct mask mask = mask_of(&room, m, SIMPLE, layer->clip);
    shape_free(&room);
    if (!mask.cover)
        return;
    const struct clip before = clip_to_mask(mask);
    draw_all(n, own, in);
    clip_back(before);
}

static void draw_picture(const struct node *n, struct matrix m, struct sight in) {
    const char *link = link_of(n);
    if (job != DRAWS) {
        take_room(n, (struct area){ size_of(n, W_x, in.w, 0), size_of(n, W_y, in.h, 0), extent_of(n, 0, in, 0), extent_of(n, 1, in, 0) }, m);
        return;
    }
    struct file *file = link ? page_file(link, strlen(link), PICTURES) : NULL;
    float w, h, ratio;
    if (!picture_size(file, &w, &h, &ratio))
        return;
    picture_fill_in(&w, &h, ratio, 300, 150);
    const float wide = extent_of(n, 0, in, w), high = extent_of(n, 1, in, h), scale = scale_of(m);
    const char *way = node_value(n, W_preserveaspectratio);
    const float by_x = wide / w, by_y = high / h, by = way && strstr(way, "slice") ? max2(by_x, by_y) : min2(by_x, by_y);
    const int is_free = !ratio || (way && strstr(way, "none"));
    const float new_w = is_free ? wide : w * by, new_h = is_free ? high : h * by;
    const int dots_w = roundf(new_w * scale), dots_h = roundf(new_h * scale);
    struct paint paint = { .kind = PICTURE, .alpha = 1, .dots = picture_dots(file, dots_w, dots_h), .wide = dots_w, .high = dots_h };
    if (!paint.dots)
        return;
    const float x = size_of(n, W_x, in.w, 0) + (wide - new_w) / 2, y = size_of(n, W_y, in.h, 0) + (high - new_h) / 2;
    paint.from_window = matrix_back(matrix_then((struct matrix){ new_w / dots_w, 0, 0, new_h / dots_h, x, y }, m));
    struct shape shape = { 0 };
    shape_round(&shape, (struct area){ x, y, new_w, new_h }, NULL);
    draw_shape(&shape, m, SIMPLE, &paint);
    shape_free(&shape);
}

// What a <clipPath> or a <mask> leaves of something else.
static struct mask cut_by(const struct node *from, const struct node *n, struct matrix m, struct sight in) {
    const int is_clip = from->name == W_clippath, before = only_covers;
    const char *own = node_value(from, W_style), *type = node_value(from, W_mask_type);
    const int goes_by_alpha = is_clip || (own && strstr(own, "alpha")) || (type && !strcmp(type, "alpha"));
    const char *units = node_value(from, is_clip ? W_clippathunits : W_maskcontentunits);
    if (units && same(units, strlen(units), "objectBoundingBox")) {
        struct shape shape = { 0 };
        const struct area box = outline_of(n, &shape, in) ? box_around(&shape) : (struct area){ 0, 0, in.w, in.h };
        shape_free(&shape);
        m = matrix_then((struct matrix){ box.wide, 0, 0, box.high, box.x, box.y }, m);
        in = (struct sight){ 1, 1 };
    }
    struct layer drawn;
    const typeof(job) job_before = job;
    job = DRAWS;
    layer_start(&drawn, layer->clip);
    only_covers = is_clip;
    draw_all(from, from->style ? matrix_then(turns_of(from->style, (struct area){ 0, 0, in.w, in.h }), m) : m, in);
    only_covers = before;
    job = job_before;
    layer = drawn.below;
    const size_t count = (size_t)drawn.at.wide * drawn.at.high;
    struct mask mask = { drawn.at, malloc(count + 1) };
    if (!mask.cover)
        page_failed("There isn't enough memory for that.");
    for (size_t i = 0; i < count; i++) {
        const uint32_t c = drawn.dots[i];
        mask.cover[i] = goes_by_alpha ? c >> 24 : (54 * (c >> 16 & 255) + 183 * (c >> 8 & 255) + 19 * (c & 255)) >> 8;
    }
    free(drawn.dots);
    return mask;
}

static void draw_kind(const struct node *n, struct matrix m, struct sight in) {
    struct shape shape = { .detail = job == MEASURES ? 1000 : scale_of(m) };
    if (outline_of(n, &shape, in)) {
        draw_outline(n, &shape, m, in);
        shape_free(&shape);
        return;
    }
    const struct matrix moved = matrix_then((struct matrix){ 1, 0, 0, 1, size_of(n, W_x, in.w, 0), size_of(n, W_y, in.h, 0) }, m);
    switch (n->name) {
    case W_g: case W_a:
        draw_all(n, m, in);
        break;
    case W_switch:                   // only the first one that a browser understands
        for (const struct node *c = n->first; c; c = c->after)
            if (c->kind == ELEMENT && c->name != W_foreignobject && !node_has(c, W_requiredextensions)) {
                draw_part(c, m, in);
                break;
            }
        break;
    case W_svg:
        draw_view(n, moved, extent_of(n, 0, in, in.w), extent_of(n, 1, in, in.h));
        break;
    case W_use: {
        const struct node *c = n->first, *found_before = found;
        if (c && c->style && c->style->display != W_none && (c->name == W_symbol || c->name == W_svg))
            draw_view(c, moved, size_of(n, W_width, in.w, extent_of(c, 0, in, in.w)), size_of(n, W_height, in.h, extent_of(c, 1, in, in.h)));
        else if (c)
            draw_part(c, moved, in);
        if (found != found_before)   // nobody knows about the copy
            found = n;
        break;
    }
    case W_text:
        draw_text(n, m, in);
        break;
    case W_image:
        draw_picture(n, m, in);
        break;
    }
}

static void draw_part(const struct node *n, struct matrix m, struct sight in) {
    static int FLEETING depth;
    const struct style *s = n->style;
    if (n->kind != ELEMENT || n->space != SVG || !s || s->display == W_none || depth > 60)
        return;
    if (job != MEASURES && ((job == DRAWS && s->opacity <= 0) || !layer->clip.wide || !layer->clip.high))
        return;
    const struct token *clip = s->clip_path.at;
    const char *by_mask = node_value(n, W_mask);
    if (clip && clip < s->clip_path.end && clip->kind == FUNCTION)
        clip++;
    const struct node *cut = clip && clip < s->clip_path.end && clip->text ? linked(n, clip->text, clip->length) : NULL;
    const struct node *mask = by_mask ? linked(n, by_mask, strlen(by_mask)) : NULL;
    depth++;
    m = matrix_then(turns_of(s, (struct area){ 0, 0, in.w, in.h }), m);
    struct clip before = { 0 };
    struct mask left = { 0 };
    struct layer own;
    const int is_layer = job == DRAWS && !only_covers && (s->opacity < 1 || (mask && mask->name == W_mask)), is_cut = job != MEASURES && cut && cut->name == W_clippath;
    if (is_cut)
        before = clip_to_mask(cut_by(cut, n, m, in));
    if (is_layer) {
        if (mask && mask->name == W_mask)
            left = cut_by(mask, n, m, in);
        layer_start(&own, layer->clip);
    }
    draw_kind(n, m, in);
    if (is_layer) {
        if (left.cover)
            layer_end_masked(s->opacity, &left);
        else
            layer_end(s->opacity, NULL);
        free(left.cover);
    }
    if (is_cut)
        clip_back(before);
    depth--;
}

// The way from the numbers of a part to those of the area that the whole drawing has. Also says how big the drawing around it is.
static struct matrix way_out(const struct node *n, struct sight *in, struct area area) {
    if (!n->parent || n->parent->space != SVG || n->name == W_foreignobject) {
        *in = (struct sight){ area.wide, area.high };
        return matrix_then(view_of(n, in), (struct matrix){ 1, 0, 0, 1, area.x, area.y });
    }
    struct matrix m = way_out(n->parent, in, area);
    if (n->style)
        m = matrix_then(turns_of(n->style, (struct area){ 0, 0, in->w, in->h }), m);
    if (n->name != W_svg)
        return m;
    m = matrix_then((struct matrix){ 1, 0, 0, 1, size_of(n, W_x, in->w, 0), size_of(n, W_y, in->h, 0) }, m);
    *in = (struct sight){ extent_of(n, 0, *in, in->w), extent_of(n, 1, *in, in->h) };
    return matrix_then(view_of(n, in), m);
}

int svg_measure(const struct node *n, struct area *own, struct matrix *out) {
    const struct node *svg = n;
    while (svg && svg->space == SVG && !(svg->name == W_svg && svg->box))
        svg = svg->parent;
    if (!svg || svg->space != SVG)
        return 0;
    const struct area area = inside_page(svg->box);
    struct sight in = { 0 };
    *out = way_out(n, &in, area);
    reach = (struct edges){ INFINITY, INFINITY, -INFINITY, -INFINITY };
    job = MEASURES;
    const struct node *text = n;
    while (text->space == SVG && text->name != W_text && text->parent)
        text = text->parent;
    only = text != n && text->space == SVG && text->name == W_text && text->style ? n : NULL;
    if (n->name == W_svg)
        draw_all(n, same_place, in);
    else if (n->style)
        draw_kind(only ? text : n, same_place, in);
    only = NULL;
    job = DRAWS;
    *own = reach.right >= reach.left ? (struct area){ reach.left, reach.top, reach.right - reach.left, reach.bottom - reach.top } : (struct area){ 0 };
    return 1;
}

float svg_length(const struct node *n, float at, struct point *point) {
    struct sight in = { 0 };
    struct shape s = { .detail = 8 };
    float length = 0;
    const struct node *svg = n;
    while (svg->parent && svg->parent->space == SVG)
        svg = svg->parent;
    way_out(n, &in, svg->box ? inside_page(svg->box) : (struct area){ 0 });
    *point = (struct point){ 0 };
    if (!outline_of(n, &s, in) || !s.points.count)
        return 0;
    int is_there = at == NOTHING;
    for (size_t p = 0; p < s.parts.count; p++) {
        const size_t start = s.parts.items[p].start, end = p + 1 < s.parts.count ? s.parts.items[p + 1].start : s.points.count;
        for (size_t i = start; i + !s.parts.items[p].closed < end; i++) {
            const struct point a = s.points.items[i], b = s.points.items[i + 1 < end ? i + 1 : start];
            const float step = hypotf(b.x - a.x, b.y - a.y), part = step > 0 ? max2(0, min2(1, (at - length) / step)) : 0;
            if (!is_there)
                *point = (struct point){ a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part };
            length += step;
            is_there |= length >= at;
        }
    }
    shape_free(&s);
    return length;
}

struct node *svg_find(const struct node *svg, struct area area, float w, float h) {
    found = NULL;
    job = FINDS;
    paint_svg(svg, area, w, h);
    job = DRAWS;
    return (struct node *)found;
}

void paint_svg(const struct node *svg, struct area area, float w, float h) {
    if (w <= 0 || h <= 0 || area.wide <= 0 || area.high <= 0)
        return;
    struct sight in = { w, h };
    const struct matrix own = view_of(svg, &in);
    draw_all(svg, matrix_then(own, (struct matrix){ area.wide / w, 0, 0, area.high / h, area.x, area.y }), in);
}

uint32_t *svg_dots(struct node *svg, int w, int h) {
    struct layer all;
    float own_w = w, own_h = h, ratio;
    if (!svg->style)
        style_drawing(svg);
    svg_size(svg, &own_w, &own_h, &ratio);
    if (node_value(svg, W_viewbox))  // rounding to whole dots changed the shape a bit, and that shouldn't leave an empty rim
        own_w = w, own_h = ratio && fabsf(w / ratio - h) < 1 ? w / ratio : h;
    else  // then all of it gets bigger or smaller
        own_w = own_w == NOTHING ? w : own_w, own_h = own_h == NOTHING ? h : own_h;
    const int before = only_covers;
    const typeof(job) job_before = job;
    only_covers = 0;
    job = DRAWS;
    layer_start(&all, (struct dots){ 0, 0, w, h });
    paint_svg(svg, (struct area){ 0, 0, w, h }, own_w, own_h);
    layer = all.below;
    only_covers = before;
    job = job_before;
    return all.dots;
}

// <use href="#icon"> shows a copy of another part. That can also be in a file of its own.
void svg_copy(struct node *use) {
    const char *link = link_of(use), *name = link ? strchr(link, '#') : NULL;
    int around = 0;
    for (const struct node *a = use->parent; a; a = a->parent)
        around += a->space == SVG && a->name == W_use;
    if (use->first || !name || !name[1] || around > 8)
        return;
    const struct node *in = use;
    if (name != link) {  // like a style sheet, it changes what's on the page, so it's wanted early
        struct file *file = page_file(link, name - link, STYLES);
        in = file && file->state == HERE ? picture_drawing(file) : NULL;
    }
    struct node *from = in ? node_by_id(in, name + 1, strlen(name + 1)) : NULL;
    for (const struct node *a = use; a && from; a = a->parent)
        if (a == from)
            return;
    if (from && from->space == SVG) {
        const uint32_t version = page_version;  // nobody finds the copy, so everything that was found is still right
        struct node *copy = node_copy(from, 1);
        copy->state |= IS_COPY;
        node_put(use, NULL, copy);
        page_version = version;
    }
}
