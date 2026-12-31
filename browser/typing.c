// What's typed into the fields of a page: painting it, and finding out which letter is where.
#include "paint.h"
#include <stdio.h>
#include <strings.h>

#define MOST_DOTS 1000           // a password can be longer, but nobody sees that

struct typed {                   // the text in a field, the way it's shown. All places are in the window
    const struct style *style;
    const char *text;
    size_t length;
    struct area area;            // where it goes
    float high, base;            // of a line, and where the letters of the first one stand
    int has_lines, breaks;       // breaks: lines that are too long go on in the next one
    int is_hint, is_secret;      // what's shown isn't what's in it, but something like "Search", or a dot for each letter
};
struct row {                     // one line of that
    size_t from, to, next;       // `next` is where the one after it starts
    int number, is_last;
    float x, base;
};

static int is_type(const struct node *n, const char *type) {
    return node_is(n, W_input) && node_value(n, W_type) && !strcasecmp(node_value(n, W_type), type);
}

struct edit *field_edit(struct node *n) {
    if (n->edit)
        return n->edit;
    const int is_area = node_is(n, W_textarea);
    const char *value = is_area ? NULL : node_value(n, W_value), *most = node_value(n, W_maxlength);
    char date[20];
    int year, month, day;
    if (is_type(n, "date") && value && sscanf(value, "%4d-%2d-%2d", &year, &month, &day) == 3)  // see field_text()
        snprintf(date, sizeof date, "%d/%d/%d", month, day, year), value = date;
    size_t length = value ? strlen(value) : 0;
    for (const struct node *t = is_area ? n->first : NULL; t; t = t->after)
        length += t->length;
    struct edit *e = heap_take(sizeof *e);
    *e = (struct edit){ .text = heap_take(length + 100), .length = length, .room = length + 100, .has_lines = is_area };
    if (is_area)
        node_text(n, e->text, e->room);
    else if (value)
        memcpy(e->text, value, length);
    e->is_secret = is_type(n, "password");
    e->most = most && is_digit(*most) ? atoi(most) : 0;
    n->edit = e;
    e->was_wrong = n->state & TEXT_MATTERS && field_is_wrong(n);
    return e;
}

// Websites want dates as 2026-12-31. People here type them as 12/31/2026.
const char *field_text(struct node *n, size_t *length) {
    static char date[20];
    int year, month, day;
    const char *text = n->edit || node_is(n, W_textarea) ? field_edit(n)->text : node_value(n, W_value);
    if (n->edit && is_type(n, "date") && sscanf(text, "%2d/%2d/%4d", &month, &day, &year) == 3)
        snprintf(date, sizeof date, "%04d-%02d-%02d", year, month, day), text = date;
    *length = text ? strlen(text) : 0;
    return text ? text : "";
}

static struct typed typed_in(struct node *n, struct area a) {
    static char dots[3 * MOST_DOTS];
    const struct box *b = n->box;
    const int is_date = is_type(n, "date");
    const char *hint = is_date ? "mm/dd/yyyy" : n->placeholder_style ? node_value(n, W_placeholder) : NULL;
    struct typed t = { .style = b->style, .area = a, .has_lines = node_is(n, W_textarea) };
    if (is_date)                 // there's a small calendar at the right
        t.area.x += 2, t.area.wide -= 22;
    t.text = n->edit || is_date ? field_edit(n)->text : field_text(n, &t.length);
    t.length = strlen(t.text);
    if (!t.length && hint) {
        t.is_hint = 1;
        t.text = hint;
        t.style = is_date ? t.style : n->placeholder_style;
        t.length = strlen(hint);
    } else if (is_type(n, "password")) {  // a dot for each letter
        const size_t count = count_letters(t.text, t.length);
        t.is_secret = 1;
        t.length = 3 * (count < MOST_DOTS ? count : MOST_DOTS);
        for (size_t i = 0; i < t.length; i++)
            dots[i] = "\xe2\x80\xa2"[i % 3];
        t.text = dots;
    }
    const float up = letters_up(t.style), down = letters_down(t.style);
    t.high = line_height_of(t.style);
    t.breaks = t.has_lines && t.style->text_wrap != W_nowrap;
    t.base = t.has_lines ? a.y - n->scroll_y + floorf((t.high - up - down) / 2) + up : a.y - b->border[TOP] - b->padding[TOP] + b->base;
    t.area.x -= n->scroll_x;
    return t;
}

// Goes on to the next line, or to the first one if the row is empty. Returns 0 after the last one.
static int next_row(const struct typed *t, struct row *r) {
    const struct style *s = t->style;
    if (r->is_last)
        return 0;
    r->from = r->next;
    r->to = r->next = t->length;
    r->is_last = 1;
    r->base = t->base + r->number++ * t->high;
    struct letters l = { .at = t->text + r->from, .end = t->text + t->length, .style = s };
    size_t fits = 0;                 // up to the last blank
    for (size_t before = r->from; t->has_lines && next_letter(&l); before = l.at - t->text) {
        const int is_full = t->breaks && l.character != ' ' && l.x + l.now.advance > t->area.wide && before > r->from;
        if (l.character == '\n' || is_full) {
            r->is_last = 0;
            r->to = is_full && fits ? fits : before;
            r->next = is_full ? r->to : (size_t)(l.at - t->text);
            break;
        }
        fits = l.character == ' ' ? (size_t)(l.at - t->text) : fits;
    }
    const float room = max2(0, t->area.wide - text_width(s, t->text + r->from, r->to - r->from));
    const word way = s->text_align;
    const int is_right = way == W_right || way == W_end || way == W__webkit_right, is_middle = way == W_center || way == W__webkit_center;
    r->x = t->area.x + (is_right ? room : is_middle ? room / 2 : 0);
    return 1;
}

static float place_in(const struct typed *t, const struct row *r, size_t at) {
    return r->x + text_width(t->style, t->text + r->from, at - r->from);
}

static size_t as_shown(const struct typed *t, const struct edit *e, size_t at) {
    return t->is_hint ? 0 : t->is_secret ? min2(3 * count_letters(e->text, at), t->length) : at;
}

void paint_typed(const struct box *b, struct area a) {
    struct node *n = b->node;
    const struct typed t = typed_in(n, a);
    const struct edit *e = n->state & FOCUSED ? n->edit : NULL;
    const size_t from = e ? as_shown(&t, e, edit_from(e)) : 0, to = e ? as_shown(&t, e, edit_to(e)) : 0, cursor = e ? as_shown(&t, e, e->cursor) : 0;
    const float up = letters_up(t.style), down = letters_down(t.style);
    const struct dots c = layer->clip;
    for (struct row r = { 0 }; next_row(&t, &r) && r.base - up < c.y + c.high;) {
        if (r.base + down < c.y)
            continue;
        if (from < to && from <= r.to && to > r.from) {
            const float left = place_in(&t, &r, from > r.from ? from : r.from), right = to > r.to ? place_in(&t, &r, r.to) + 4 : place_in(&t, &r, to);
            draw_box((struct area){ left, r.base - up, right - left, up + down }, SELECTED);
        }
        paint_letters(t.style, t.text + r.from, r.to - r.from, r.x, r.base, real_color(t.style->text_fill, t.style));
        if (e && now.shows_cursor && !node_has(n, W_readonly) && cursor >= r.from && (r.is_last || cursor < r.next))
            draw_box((struct area){ roundf(place_in(&t, &r, cursor)), r.base - up, 2, up + down }, real_color(b->style->caret, b->style));
    }
}

static struct area cursor_of(const struct typed *t, const struct edit *e) {
    const size_t cursor = as_shown(t, e, e->cursor);
    const float up = letters_up(t->style);
    struct row r = { 0 };
    while (next_row(t, &r) && !r.is_last && cursor >= r.next)
        ;
    return (struct area){ place_in(t, &r, cursor), r.base - up, 2, up + letters_down(t->style) };
}

size_t field_letter(struct node *n, float x, float y) {
    const struct edit *e = field_edit(n);
    const struct typed t = typed_in(n, inside_window(n->box));
    const float below = letters_down(t.style) + (t.high - letters_up(t.style) - letters_down(t.style)) / 2;
    struct row r = { 0 };
    while (next_row(&t, &r) && !r.is_last && y >= r.base + below)
        ;
    struct letters l = { .at = t.text + r.from, .end = t.text + r.to, .style = t.style };
    size_t at = r.from, before = at;
    while (next_letter(&l) && x > r.x + l.x + l.wide / 2)
        before = at, at = l.at - t.text;
    if (at == r.next && !r.is_last)  // that would be the start of the next line
        at = before;
    if (!t.is_secret)
        return t.is_hint ? 0 : at;
    size_t place = 0;
    for (size_t letters = at / 3; place < e->length && (letters || (e->text[place] & 0xc0) == 0x80); place++)
        letters -= (e->text[place] & 0xc0) != 0x80;
    return place;
}

void field_to_row(struct node *n, uint32_t key) {
    struct edit *e = field_edit(n);
    const struct area inside = inside_window(n->box);
    const struct typed t = typed_in(n, inside);
    const struct area c = cursor_of(&t, e);
    const uint32_t kind = key & ~KEY_SHIFT;
    const float middle = c.y + c.high / 2, page = max2(t.high, floorf(inside.high / t.high) * t.high);
    const float at = e->goal ? e->goal : c.x - t.area.x, x = kind == KEY_HOME ? -INFINITY : kind == KEY_END ? INFINITY : t.area.x + at;
    const float by = kind == KEY_UP ? -t.high : kind == KEY_DOWN ? t.high : kind == KEY_PAGE_UP ? -page : kind == KEY_PAGE_DOWN ? page : 0;
    edit_move(e, field_letter(n, x, middle + by), key & KEY_SHIFT);
    if (by && cursor_of(&t, e).y == c.y)  // there are no more lines
        edit_move(e, by < 0 ? 0 : e->length, key & KEY_SHIFT);
    e->goal = by ? at : 0;
}

void field_follow(struct node *n) {
    const struct typed t = typed_in(n, inside_window(n->box));
    const struct area a = { t.area.x + n->scroll_x, inside_window(n->box).y, t.area.wide, t.area.high };
    const struct area c = cursor_of(&t, field_edit(n));
    if (t.has_lines) {
        float right, down;
        field_measure(n);
        scroll_room(n->box, &right, &down);
        n->scroll_y += min2(0, c.y - a.y) + max2(0, c.y + c.high - a.y - a.high);
        n->scroll_y = max2(0, min2(down, n->scroll_y));
    }
    if (!t.breaks)
        n->scroll_x = max2(0, n->scroll_x + min2(0, c.x - a.x) + max2(0, c.x + c.wide - a.x - a.wide));
    if (!t.has_lines)            // there's no room on its right side as long as something is hidden on the left
        n->scroll_x = min2(n->scroll_x, max2(0, text_width(t.style, t.text, t.length) + c.wide - a.wide));
}

// Finds out how much there is to scroll in a field with several lines.
void field_measure(struct node *n) {
    struct box *b = n->box;
    const int kind = field_kind(n);
    int rows = 0;
    if (kind == AREA_FIELD) {
        const struct typed t = typed_in(n, inside_window(b));
        for (struct row r = { 0 }; next_row(&t, &r);)
            rows++;
        b->reach_bottom = b->border[TOP] + b->padding[TOP] + rows * t.high + b->padding[BOTTOM];
    } else if (kind == LIST_FIELD) {
        for (const struct node *o = NULL; (o = next_choice(n, o));)
            rows++;
        b->reach_bottom = b->border[TOP] + b->padding[TOP] + rows * list_row(b->style) + b->padding[BOTTOM];
    }
}
