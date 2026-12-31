// Text: its letters, the lines below or through them, and the signs in front of the items of a list.
#include "paint.h"

#define DOTS "\xe2\x80\xa6"      // where a text was cut off

uint32_t FLEETING paint_text_as;

static void draw_letter(const struct style *s, const struct letter *l, float x, float base, uint32_t color) {
    draw_glyph(l->font, l->glyph, l->size, x + l->shift, base, s->italic && !l->font->italic, color, paint_text_as != 0);
}

float paint_letters(const struct style *s, const char *text, size_t length, float x, float base, uint32_t color) {
    struct letters l = { .at = text, .end = text + length, .style = s };
    while (next_letter(&l))
        if (l.character != ' ' && l.character != 0xa0)
            draw_letter(s, &l.now, x + l.x, base, color);
    return l.x + l.wide;
}

// A piece of text on a line: all of its letters up to the limit. Returns where the last one ends.
static float piece_letters(const struct box *b, const struct piece *p, float x, float base, float limit, uint32_t color) {
    const struct style *s = p->box->style;
    const struct dots c = layer->clip;
    struct letters l = { .at = b->lines->text + p->start, .style = s, .stretch = p->stretch };
    float end = x;
    l.end = l.at + p->length;
    while (next_letter(&l)) {
        const float at = x + l.x;
        if (at + l.now.advance > limit + 0.02f)
            return end;
        if (l.character == ' ' || l.character == 0xa0)
            continue;
        end = at + l.wide;
        if (color && at < c.x + c.wide + s->font_size && at > c.x - 2 * s->font_size)
            draw_letter(s, &l.now, at, base, color);
    }
    if (p->hyphen) {
        const struct letter hyphen = letter_of(s, '-');
        end = x + p->w;
        if (color)
            draw_letter(s, &hyphen, end - hyphen.advance, base, color);
    }
    return end;
}

static int has_line(const struct style *s, const struct underline *u) {
    const struct underline *i = s->underlines;
    while (i && i != u)
        i = i->next;
    return i != NULL;
}

// The line below a raised letter belongs to the part around it, and stays as high as below the rest of that. Returns how much lower that is.
static float line_shift(const struct box *b, const struct piece *p, const struct underline *u) {
    const struct lines *l = b->lines;
    const struct box *own = NULL, *i = p->box->parent;
    int is_shifted = 0;
    for (; i != b && has_line(i->style, u); i = i->parent) {
        is_shifted |= own && own->style->vertical_align != W_baseline;
        own = i;
    }
    const int is_whole = i == b && has_line(b->style, u);  // it belongs to all lines in this block
    if (!own || !(is_shifted || (is_whole && own->style->vertical_align != W_baseline)))
        return 0;
    const float base = p->y + letters_up(p->box->style);
    size_t at = p - l->pieces, line = 0;
    if (is_whole) {
        while (line + 1 < l->count && l->items[line + 1].first <= at)
            line++;
        return l->items[line].y + l->items[line].base - base;
    }
    while (at && l->pieces[at].box != own)
        at--;
    return l->pieces[at].y + own->border[TOP] + own->padding[TOP] + letters_up(own->style) - base;
}

// The line below a text leaves out the letters that go through it, like g and y.
struct gap { float from, to; };

static int find_gaps(const struct box *b, const struct piece *p, float x, float base, float top, float bottom, struct gap *gaps, int most) {
    const struct style *s = p->box->style;
    struct letters l = { .at = b->lines->text + p->start, .style = s, .stretch = p->stretch };
    static struct shape shape;
    int count = 0;
    l.end = l.at + p->length;
    while (next_letter(&l) && count < most) {
        if (l.character == ' ' || (l.character >= 'A' && l.character <= 'Z' && l.character != 'Q' && l.character != 'J'))
            continue;
        shape_clear(&shape);
        font_outline(l.now.font, l.now.glyph, l.now.size, x + l.x + l.now.shift, base, 1, &shape);
        float left = INFINITY, right = -INFINITY;
        for (size_t i = 0; i < shape.parts.count; i++) {
            const size_t start = shape.parts.items[i].start, end = i + 1 < shape.parts.count ? shape.parts.items[i + 1].start : shape.points.count;
            for (size_t k = start; k < end; k++) {
                const struct point a = shape.points.items[k], z = shape.points.items[k + 1 < end ? k + 1 : start];
                if ((a.y <= top && z.y <= top) || (a.y >= bottom && z.y >= bottom))
                    continue;
                // Only the part of this edge that's really in the line counts.
                const float high = z.y - a.y, one = high ? max2(0, min2(1, (top - a.y) / high)) : 0, two = high ? max2(0, min2(1, (bottom - a.y) / high)) : 1;
                left = min2(left, a.x + (z.x - a.x) * min2(one, two)), left = min2(left, a.x + (z.x - a.x) * max2(one, two));
                right = max2(right, a.x + (z.x - a.x) * min2(one, two)), right = max2(right, a.x + (z.x - a.x) * max2(one, two));
            }
        }
        if (right > left)
            gaps[count++] = (struct gap){ left - 1, right + 1 };
    }
    return count;
}

static void line_piece(float from, float to, float y, float high, word style, uint32_t color, float by) {  // `by`: how far a second line is away
    if (to <= from)
        return;
    if (style == W_wavy) {
        struct shape shape = { 0 }, thick = { 0 };
        const float step = 0.5f + roundf(2 * high + 0.5f), far = 0.5f + roundf(3 * high + 0.5f), middle = y + by + 0.5f;  // as other browsers do
        shape_move(&shape, from, middle);
        for (float x = from; x < to; x += 2 * step)
            shape_cubic(&shape, x + step, middle + far, x + step, middle - far, x + 2 * step, middle);
        shape_stroke(&thick, &shape, &(struct stroke){ .width = high, .miter = 4, .cap = W_butt, .join = W_round });
        const struct clip before = clip_to((struct area){ from, middle - far, to - from, 2 * far }, NULL);
        const struct paint paint = plain(color);
        draw_shape(&thick, same_place, NOT_ZERO, &paint);
        clip_back(before);
        shape_free(&shape);
        shape_free(&thick);
    } else if (style == W_double) {
        draw_box((struct area){ from, y, to - from, high }, color);
        draw_box((struct area){ from, y + (by ? by : high + 1), to - from, high }, color);
    } else {
        paint_edge((struct area){ from, y, to - from, high }, TOP, style, color);
    }
}

static void text_lines(const struct box *b, const struct piece *p, float x, float base, float stand, float end, int through) {
    for (const struct underline *u = p->box->style->underlines; u; u = u->next) {
        const uint32_t color = paint_text_as ? paint_text_as : u->color;
        const float size = length_of(u->size, u->font_size), thick = max2(1, size == NOTHING ? u->font_size / 10 : size);
        const float high = u->style == W_wavy ? thick : floorf(thick), by = high + 1, all = u->style == W_double ? high + by : high;
        const float offset = length_of(u->offset, u->font_size), up = font_up(u->fonts->first, u->font_size), own = base + line_shift(b, p, u);
        if (!through && u->line & 1) {
            const float y = floorf(own + (offset == NOTHING ? max2(1, ceilf(thick / 2)) : offset) + 0.5f);
            struct gap gaps[200];
            const int is_whole = u->style == W_wavy || p->box->style->skip_ink == W_none;
            const int count = is_whole ? 0 : find_gaps(b, p, x, floorf(stand + 0.5f), y, y + all, gaps, 200);
            float from = x;
            for (int i = 0; i < count; i++) {
                if (gaps[i].from < end)
                    line_piece(from, gaps[i].from, y, high, u->style, color, by);
                from = max2(from, gaps[i].to);
            }
            line_piece(from, end, y, high, u->style, color, by);
        }
        if (!through && u->line & 2)
            line_piece(x, end, floorf(own - up + 0.5f) - high, high, u->style, color, -by);  // these grow away from the letters
        if (through && u->line & 4)
            line_piece(x, end, floorf(own - up / 3 - high / 2 + 0.5f), high, u->style, color, 0);
    }
}

static void paint_all_as(uint32_t color, const struct box *b, const struct piece *p, float x, float base, float stand, float end, float limit) {
    paint_text_as = color;
    text_lines(b, p, x, base, stand, end, 0);
    piece_letters(b, p, x, stand, limit, color);
    text_lines(b, p, x, base, stand, end, 1);
    paint_text_as = 0;
}

static void text_shadows(const struct box *b, const struct piece *p, float x, float base, float stand, float end, float limit) {
    const struct shadow *list[16];
    int count = 0;
    for (const struct shadow *i = p->box->style->text_shadow; i && count < 16; i = i->next)
        list[count++] = i;
    while (count--) {
        const struct shadow *i = list[count];
        if (i->blur <= 0) {
            paint_all_as(i->color, b, p, x + i->x, base + i->y, stand + i->y, end + i->x, limit + i->x);
            continue;
        }
        const float more = p->box->style->font_size / 2 + i->blur * 2;
        const struct dots all = dots_of((struct area){ x - more, base - letters_up(p->box->style) - more, p->w + 2 * more, p->h + 2 * more });
        const int reach = ceilf(i->blur * 2 + max2(fabsf(i->x), fabsf(i->y)));
        const struct dots c = layer->clip, at = dots_both(all, (struct dots){ c.x - reach, c.y - reach, c.wide + 2 * reach, c.high + 2 * reach });
        if (!at.wide || !at.high)
            continue;
        struct layer letters;
        layer_start(&letters, at);
        paint_all_as(0xff000000, b, p, x, base, stand, end, limit);
        layer = letters.below;
        struct mask mask = { at, malloc((size_t)at.wide * at.high) };
        if (!mask.cover)
            page_failed("There isn't enough memory for that.");
        for (size_t k = 0; k < (size_t)at.wide * at.high; k++)
            mask.cover[k] = letters.dots[k] >> 24;
        free(letters.dots);
        mask_blur(&mask, i->blur / 2, i->blur / 2);
        mask.at.x += roundf(i->x), mask.at.y += roundf(i->y);
        const struct paint paint = plain(i->color);
        draw_area(mask.at, &mask, &paint);
        free(mask.cover);
    }
}

// `shift` is how much its letters are moved, so that they stand on a whole dot. The lines below them aren't.
void paint_text(const struct box *b, const struct piece *p, struct move move, float shift, float limit) {
    const struct style *s = p->box->style;
    const float x = b->page_x + move.x + p->x, base = b->page_y + move.y + p->y + letters_up(s), stand = base + shift;
    const struct dots c = layer->clip;
    if (!p->length || x > c.x + c.wide + s->font_size || x + p->w < c.x - s->font_size)
        return;
    limit += b->page_x + move.x;
    uint32_t from, to;
    if (s->user_select != W_none && select_in(b, p->start, p->length, &from, &to)) {
        struct letters l = { .at = b->lines->text + p->start, .end = b->lines->text + from, .style = s, .stretch = p->stretch };
        while (next_letter(&l))
            ;
        const float left = x + l.x + l.wide;
        l.end = b->lines->text + to;
        while (next_letter(&l))
            ;
        draw_box((struct area){ left, b->page_y + move.y + p->y, min2(x + l.x + l.wide, limit) - left, p->h }, SELECTED);
    }
    float end = x + p->w;
    if (s->underlines)
        end = min2(end, piece_letters(b, p, x, stand, limit, 0) + (limit < INFINITY ? 0 : INFINITY));
    if (s->text_shadow && !paint_text_as)
        text_shadows(b, p, x, base, stand, end, limit);
    if (s->underlines)
        text_lines(b, p, x, base, stand, end, 0);
    const uint32_t color = paint_text_as ? paint_text_as : real_color(s->text_fill, s);
    if (color >> 24)
        piece_letters(b, p, x, stand, limit, color);
    if (s->underlines)
        text_lines(b, p, x, base, stand, end, 1);
}

float ellipsis_width(const struct box *b) {
    return text_width(b->style, DOTS, 3);
}

// A line with three dots at its end shows only what fits in front of them, but always what comes first.
int piece_fits(const struct box *b, const struct line *line, uint32_t piece, float limit) {
    const struct piece *all = b->lines->pieces;
    int is_first = 1;
    for (uint32_t i = line->first; i < piece && limit != INFINITY; i++)
        is_first &= all[i].box->kind == INLINE_BOX || !all[i].w;
    return is_first || all[piece].x + all[piece].w <= limit;
}

// The three dots come right after the last letter that fits.
void paint_ellipsis(const struct box *b, const struct line *line, struct move move, float limit) {
    const float left = b->page_x + move.x;
    float end = b->border[LEFT] + b->padding[LEFT];
    if (b->style->visibility != W_visible)
        return;
    for (uint32_t k = line->first; k < line->first + line->count; k++) {
        const struct piece *p = &b->lines->pieces[k];
        if (p->box->kind == TEXT_BOX && p->length) {
            end = max2(end, piece_letters(b, p, left + p->x, 0, left + limit, 0) - left);
        } else if (p->box->kind != INLINE_BOX && piece_fits(b, line, k, limit)) {
            end = max2(end, p->x + p->w);
        }
    }
    paint_letters(b->style, DOTS, 3, left + end, b->page_y + move.y + line->y + line->base, paint_text_as ? paint_text_as : real_color(b->style->text_fill, b->style));
}

void paint_mark(const struct marker *m, const struct style *s, float x, float y, float size) {
    struct shape shape = { 0 };
    const uint32_t color = real_color(m->style->text_fill, m->style);
    const struct paint paint = plain(color);
    x = roundf(x), y = roundf(y);
    switch (m->kind) {
    case DISC:
        shape_oval(&shape, x + size / 2, y + size / 2, size / 2, size / 2);
        break;
    case CIRCLE:
        shape_oval(&shape, x + size / 2, y + size / 2, size / 2 + 0.5f, size / 2 + 0.5f);
        shape_oval(&shape, x + size / 2, y + size / 2, size / 2 - 0.5f, size / 2 - 0.5f);
        break;
    case SQUARE:
        draw_box((struct area){ x, y, size, size }, color);
        return;
    case CLOSED:                     // these are cut out of a square of the same size
        shape_move(&shape, x + size * 0.1f, y), shape_line(&shape, x + size * 0.966f, y + size / 2), shape_line(&shape, x + size * 0.1f, y + size);
        shape_close(&shape);
        break;
    case OPENED:
        shape_move(&shape, x, y + size * 0.134f), shape_line(&shape, x + size, y + size * 0.134f), shape_line(&shape, x + size / 2, y + size);
        shape_close(&shape);
        break;
    default:
        break;
    }
    (void)s;
    draw_shape(&shape, same_place, EVEN_ODD, &paint);
    shape_free(&shape);
}

// In front of an item of a list, outside of its box.
void paint_marker(const struct box *b, struct move move) {
    const struct marker *m = b->marker;
    const struct style *s = m->style;
    const float up = letters_up(s);
    const int is_right = b->style->direction == W_rtl;
    const float edge = b->page_x + move.x + m->side + (is_right ? b->w : 0);
    const float base = b->page_y + move.y + (b->base == NOTHING ? b->border[TOP] + b->padding[TOP] + up : b->base);
    if (m->kind == MARK_TEXT) {
        paint_letters(s, m->text, m->length, edge - (is_right ? 0 : text_width(s, m->text, m->length)), base, real_color(s->text_fill, s));
    } else if (m->kind == MARK_IMAGE) {
        const struct dots at = dots_of((struct area){ edge + (is_right ? 7 : -m->w - 7), base - m->h, m->w, m->h });
        const struct paint paint = { .kind = PICTURE, .alpha = 1, .dots = picture_dots(m->image, at.wide, at.high), .wide = at.wide, .high = at.high,
                                     .from_window = { 1, 0, 0, 1, -at.x, -at.y } };
        if (paint.dots)
            draw_area(at, NULL, &paint);
    } else {
        const int part = up * 2 / 3, size = m->kind == OPENED || m->kind == CLOSED ? s->font_size * 0.66f : (part + 1) / 2;
        paint_mark(m, s, edge + (is_right ? part + 8 - size : -part - 8) + 1, base - up + floorf(3 * (up - part) / 2), size);
    }
}
