// The fields of forms: how big they are, and where the text in them stands.
#include "paint.h"
#include <strings.h>

int field_kind(const struct node *n) {
    static const struct { const char *type; int kind; } types[] = { { "hidden", NO_FIELD }, { "checkbox", CHECK_FIELD }, { "radio", RADIO_FIELD },
        { "submit", BUTTON_FIELD }, { "reset", BUTTON_FIELD }, { "button", BUTTON_FIELD }, { "image", IMAGE_FIELD }, { "file", FILE_FIELD },
        { "range", RANGE_FIELD }, { "color", COLOR_FIELD }, { "date", DATE_FIELD }, { "time", DATE_FIELD }, { "month", DATE_FIELD },
        { "week", DATE_FIELD }, { "datetime-local", DATE_FIELD } };
    if (n->kind != ELEMENT || n->space != HTML)
        return NO_FIELD;
    switch (n->name) {
    case W_input: {
        const char *type = node_value(n, W_type);
        for (size_t i = 0; type && i < sizeof types / sizeof *types; i++)
            if (same(type, strlen(type), types[i].type))
                return types[i].kind;
        return TEXT_FIELD;
    }
    case W_textarea:
        return AREA_FIELD;
    case W_select:
        return node_has(n, W_multiple) || (node_value(n, W_size) && atoi(node_value(n, W_size)) > 1) ? LIST_FIELD : CHOICE_FIELD;
    case W_progress: case W_meter:
        return BAR_FIELD;
    default:
        return NO_FIELD;
    }
}

const char *field_label(const struct node *n) {  // of a button
    const char *value = node_value(n, n->name == W_input && field_kind(n) == IMAGE_FIELD ? W_alt : W_value), *type = node_value(n, W_type);
    if (value)
        return value;
    return same(type, strlen(type), "reset") ? "Reset" : same(type, strlen(type), "button") ? "" : "Submit";
}

static float letter_width(const struct style *s) {  // of a usual one
    const float w = s->font->average * (floorf(s->font_size * 64) / 64) / s->font->units;
    return max2(w, roundf(w));
}

static int number_in(const struct node *n, word name, int usual) {
    const char *value = node_value(n, name);
    const int number = value ? atoi(value) : 0;
    return number > 0 ? number < 5000 ? number : 5000 : usual;
}

size_t option_text(const struct node *option, char *to, size_t room) {  // without the blanks around it
    char text[1000];
    size_t from = 0, length = 0;
    const size_t size = node_text(option, text, sizeof text);
    while (from < size && from < sizeof text - 1 && is_blank(text[from]))
        from++;
    for (; from < size && from < sizeof text - 1 && length < room - 1; from++)
        if (!is_blank(text[from]) || !is_blank(text[from - (from > 0)]))
            to[length++] = is_blank(text[from]) ? ' ' : text[from];
    while (length && to[length - 1] == ' ')
        length--;
    to[length] = 0;
    return length;
}

static float widest_option(const struct node *n, const struct style *s, float inside) {  // `inside` is how much further right the ones in a group are
    float widest = 0;
    char text[1000];
    for (const struct node *o = n->first; o; o = node_next(o, n))
        if (node_is(o, W_option)) {
            const char *label = node_value(o, W_label);
            const size_t length = label && *label ? strlen(label) : option_text(o, text, sizeof text);
            widest = max2(widest, text_width(s, label && *label ? label : text, length) + (node_is(o->parent, W_optgroup) ? inside : 0));
        }
    return ceilf(widest - 0.01f);
}

struct box *field_box(struct node *n) {
    const int kind = field_kind(n);
    const struct style *s = n->style;
    if (kind == NO_FIELD || (kind == IMAGE_FIELD && picture_file(n) && picture_file(n)->state != MISSING))
        return NULL;
    const float line = line_height_of(s), usual_line = usual_line_height(s), letter = letter_width(s);
    struct box *b = pool_take(&layout_pool, sizeof *b);
    b->node = n;
    n->box = b;
    b->style = s;
    b->kind = REPLACED_BOX;
    b->base = b->last_base = b->least = b->most = NOTHING;
    b->natural_w = b->natural_h = 0;
    switch (kind) {
    case BUTTON_FIELD: case IMAGE_FIELD: {
        struct box *t = pool_take(&layout_pool, sizeof *t);
        *t = (struct box){ .kind = TEXT_BOX, .node = n, .style = s, .text = field_label(n), .length = strlen(field_label(n)), .on_line = 1, .parent = b };
        b->kind = FLOW_BOX;
        b->has_lines = b->centers = 1;
        b->first = b->last = t;
        b->natural_w = b->natural_h = NOTHING;
        break;
    }
    case TEXT_FIELD:
        b->natural_w = ceilf(letter * (number_in(n, W_size, 20) - 1) + roundf(s->font->widest * s->font_size / s->font->units) - 0.01f);
        b->natural_h = length_has_part(s->height) ? usual_line : max2(line, usual_line);  // the way it is in other browsers
        break;
    case AREA_FIELD:
        b->natural_w = letter * number_in(n, W_cols, 20) + 15;
        b->natural_h = line * number_in(n, W_rows, 2);
        break;
    case CHOICE_FIELD:
        b->natural_w = widest_option(n, s, 0) + (s->appearance == W_none ? 0 : 20);
        b->natural_h = line + (s->appearance == W_none ? 0 : 2);
        break;
    case LIST_FIELD:
        b->natural_w = widest_option(n, s, 18) + 4;
        b->natural_h = number_in(n, W_size, 4) * (ceilf(s->font_size * 1.2f) + 1);
        break;
    case FILE_FIELD:
        b->natural_w = floorf(font_advance(s->font, font_glyph(s->font, '0')) * s->font_size) * 34;
        b->natural_h = line + 6;
        break;
    case DATE_FIELD: {
        const char *type = node_value(n, W_type);
        b->natural_w = letter * (same(type, strlen(type), "time") ? 8 : same(type, strlen(type), "datetime-local") ? 19 : 11) + 32;
        b->natural_h = line + 2;
        break;
    }
    default:                     // the style sheet of the browser knows the size of the others
        break;
    }
    return b;
}

void field_lines(struct box *b) {
    const int kind = b->node && !b->part ? field_kind(b->node) : NO_FIELD;
    const struct style *s = b->style;
    if (kind == CHECK_FIELD || kind == RADIO_FIELD || kind == RANGE_FIELD || kind == BAR_FIELD)
        b->base = b->h;
    if (kind != TEXT_FIELD && kind != CHOICE_FIELD && kind != FILE_FIELD && kind != DATE_FIELD && kind != COLOR_FIELD)
        return;
    const float line = line_height_of(s), up = letters_up(s);
    b->base = b->border[TOP] + b->padding[TOP] + (b->h - upright(b) - line) / 2 + floorf((line - up - letters_down(s)) / 2) + up;
}

// Painting. As long as the page doesn't say how a field looks, it looks like in other browsers.
#define BLUE  0xff0075ff
#define LINE  0xff767676
#define TRACK 0xffefefef

static struct area whole(struct area a) {
    const struct dots d = dots_of(a);
    return (struct area){ d.x, d.y, d.wide, d.high };
}

static void rounded(struct area a, float radius, uint32_t inside, uint32_t line) {  // with a thin line around it, or without if that's 0
    const float half = line ? 0.5f : 0, r = radius;
    struct shape shape = { 0 }, thick = { 0 };
    struct paint paint = plain(inside);
    shape_round(&shape, (struct area){ a.x + half, a.y + half, a.wide - 2 * half, a.high - 2 * half }, (float[8]){ r, r, r, r, r, r, r, r });
    draw_shape(&shape, same_place, SIMPLE, &paint);
    if (line) {
        shape_stroke(&thick, &shape, &(struct stroke){ .width = 1, .miter = 4, .cap = W_butt, .join = W_miter });
        paint = plain(line);
        draw_shape(&thick, same_place, NOT_ZERO, &paint);
    }
    shape_free(&shape);
    shape_free(&thick);
}

static int is_native(const struct box *b) {
    return b->node && !b->part && !b->style->own_look && b->style->appearance != W_none;
}

// The box of a field without a look of its own. Returns 0 if it's painted like any other box.
int paint_frame(const struct box *b, struct area a) {
    const int kind = is_native(b) ? node_is(b->node, W_button) ? BUTTON_FIELD : field_kind(b->node) : NO_FIELD;
    const struct style *s = b->style;
    a = whole(a);
    switch (kind) {
    case BUTTON_FIELD: case COLOR_FIELD:
        rounded(a, 2, s->background_color, s->border_color[TOP] & 0xff000000 && node_has(b->node, W_disabled) ? s->border_color[TOP] : LINE);
        return 1;
    case TEXT_FIELD: case AREA_FIELD: case CHOICE_FIELD: case LIST_FIELD: case DATE_FIELD: {  // only the dots in the corners are missing
        const uint32_t line = node_has(b->node, W_disabled) ? 0x4d767676 : LINE;
        draw_box((struct area){ a.x + 1, a.y + 1, a.wide - 2, a.high - 2 }, kind == CHOICE_FIELD && !node_has(b->node, W_disabled) ? 0xffffffff : s->background_color);
        draw_box((struct area){ a.x + 1, a.y, a.wide - 2, 1 }, line);
        draw_box((struct area){ a.x + 1, a.y + a.high - 1, a.wide - 2, 1 }, line);
        draw_box((struct area){ a.x, a.y + 1, 1, a.high - 2 }, line);
        draw_box((struct area){ a.x + a.wide - 1, a.y + 1, 1, a.high - 2 }, line);
        return 1;
    }
    default:
        return kind != NO_FIELD && kind != IMAGE_FIELD;
    }
}

static void paint_check(struct area a, int is_round, int is_on, int is_off) {  // is_off: nobody can change it
    const uint32_t line = is_off ? 0x4d767676 : LINE, on = is_off ? 0xffcfcfcf : BLUE, inside = is_off ? 0x4defefef : 0xffffffff;
    const float x = a.x, y = a.y, w = a.wide, h = a.high;
    const struct paint white = plain(0xffffffff);
    if (is_round) {
        rounded(a, w / 2, inside, is_on ? on : line);
        if (is_on)
            rounded((struct area){ x + 0.2f * w, y + 0.2f * h, 0.6f * w, 0.6f * h }, 0.3f * w, on, 0);
        return;
    }
    rounded(a, 2, is_on ? on : inside, is_on ? 0 : line);
    if (!is_on)
        return;
    struct shape shape = { 0 }, thick = { 0 };
    shape_move(&shape, x + 0.2f * w, y + 0.5f * h);
    shape_line(&shape, x + 0.4f * w, y + 0.7f * h);
    shape_line(&shape, x + 0.8f * w, y + 0.2f * h);
    shape_stroke(&thick, &shape, &(struct stroke){ .width = 0.16f * w, .miter = 4, .cap = W_butt, .join = W_miter });
    draw_shape(&thick, same_place, NOT_ZERO, &white);
    shape_free(&shape);
    shape_free(&thick);
}

static void paint_track(struct area a, float from, float to, uint32_t color) {  // from and to are parts of it
    const float radii[8] = { 4, 4, 4, 4, 4, 4, 4, 4 };
    const struct clip before = clip_to(a, radii);
    draw_box(a, TRACK);
    draw_box((struct area){ a.x + from * a.wide, a.y, (to - from) * a.wide, a.high }, color);
    clip_back(before);
    rounded(a, 4, 0, 0x80767676);
}

static float value_in(const struct node *n, word name, float usual) {
    const char *value = node_value(n, name), *at = value;
    const float number = value ? read_float(&at, value + strlen(value)) : 0;
    return at != value ? number : usual;
}

static void paint_bar(const struct node *n, struct area a) {
    const float least = n->name == W_meter ? value_in(n, W_min, 0) : 0, most = max2(least, value_in(n, W_max, 1));
    const float value = max2(least, min2(most, value_in(n, W_value, NOTHING))), part = most > least ? (value - least) / (most - least) : 0;
    uint32_t color = BLUE;
    a = whole((struct area){ a.x, a.y + a.high / 2 - 4, a.wide, 8 });
    if (n->name == W_meter) {
        const float low = max2(least, value_in(n, W_low, least)), high = max2(low, min2(most, value_in(n, W_high, most)));
        const float best = value_in(n, W_optimum, (least + most) / 2);
        const int place = value < low ? 0 : value > high ? 2 : 1, wanted = best < low ? 0 : best > high ? 2 : 1, away = abs(place - wanted);
        color = away == 0 ? 0xff107c10 : away == 1 ? 0xffffb900 : 0xffd83b01;
    } else if (!node_has(n, W_value)) {  // nobody knows how long it takes
        paint_track(a, 0.15f, 0.35f, color);
        return;
    }
    paint_track(a, 0, part, color);
}

static void paint_range(const struct node *n, struct area a, int is_off) {
    const float least = value_in(n, W_min, 0), most = max2(least, value_in(n, W_max, 100)), value = max2(least, min2(most, value_in(n, W_value, (least + most) / 2)));
    const float part = most > least ? (value - least) / (most - least) : 0, x = a.x + 8 + part * (a.wide - 16), y = a.y + a.high / 2;
    const uint32_t color = is_off ? 0xffcbcbcb : BLUE;
    paint_track(whole((struct area){ a.x + 1, y - 4, a.wide - 2, 8 }), 0, a.wide > 2 ? (x - a.x - 1) / (a.wide - 2) : 0, color);
    rounded((struct area){ x - 7.5f, y - 7.5f, 15, 15 }, 7.5f, color, 0);
}

// Cuts the text of a <textarea> into lines. Returns how long the first one is, and where the next one starts.
static size_t line_of(const struct style *s, const char *text, size_t length, float wide, size_t *next) {
    struct letters l = { .at = text, .end = text + length, .style = s };
    size_t fits = 0;                 // up to the last blank
    for (const char *before = text; next_letter(&l); before = l.at) {
        if (l.character == '\n') {
            *next = l.at - text;
            return before - text;
        }
        if (l.character == ' ') {
            fits = l.at - text;
        } else if (l.x + l.now.advance > wide && before > text) {
            *next = fits ? fits : (size_t)(before - text);
            return *next;
        }
    }
    *next = length;
    return length;
}

static void paint_words(const struct style *s, const char *text, size_t length, struct area a, float base) {  // on one line, as far left or right as the page says
    const float wide = text_width(s, text, length), room = max2(0, a.wide - wide);
    const word way = s->text_align;
    const int is_right = way == W_right || way == W_end || way == W__webkit_right, is_middle = way == W_center || way == W__webkit_center;
    paint_letters(s, text, length, a.x + (is_right ? room : is_middle ? room / 2 : 0), base, real_color(s->text_fill, s));
}

static void paint_texts(const struct box *b, struct area a, int kind) {
    const struct node *n = b->node;
    const struct style *s = b->style;
    const float base = a.y - b->border[TOP] - b->padding[TOP] + b->base;
    char letters[4000];
    const char *text = letters;
    size_t length = 0;
    if (kind == AREA_FIELD) {
        length = min2(node_text(n, letters, sizeof letters), sizeof letters - 1);
    } else {
        text = node_value(n, W_value) ? node_value(n, W_value) : "";
        length = strlen(text);
    }
    if (!length && node_value(n, W_placeholder) && n->placeholder_style) {
        s = n->placeholder_style;
        text = node_value(n, W_placeholder);
        length = strlen(text);
    } else if (node_value(n, W_type) && !strcasecmp(node_value(n, W_type), "password")) {  // a dot for each letter
        size_t count = 0;
        for (size_t i = 0; i < length; i++)
            count += (text[i] & 0xc0) != 0x80;
        for (length = 0; count-- && length < sizeof letters - 3; length += 3)
            memcpy(letters + length, "\xe2\x80\xa2", 3);
        text = letters;
    }
    if (kind != AREA_FIELD) {
        paint_words(s, text, length, a, base);
        return;
    }
    const float high = line_height_of(s);
    float y = a.y + floorf((high - letters_up(s) - letters_down(s)) / 2) + letters_up(s);
    for (size_t next; length && y < a.y + a.high + high; text += next, length -= next, y += high) {
        const size_t count = line_of(s, text, length, a.wide, &next);
        paint_words(s, text, count, a, y);
    }
}

static void paint_date(const struct box *b, struct area a) {  // shortcut: always the American way, until RYGAN knows other languages
    const char *type = node_value(b->node, W_type), *value = node_value(b->node, W_value);
    const int is_time = !strcasecmp(type, "time");
    char text[40];
    strcpy(text, is_time ? "--:-- --" : !strcasecmp(type, "month") ? "---------" : "mm/dd/yyyy");
    if (value && !is_time && strlen(value) >= 10 && value[4] == '-' && value[7] == '-')
        for (int i = 0; i < 10; i++)
            text[i] = "56/89/0123"[i] == '/' ? '/' : value["56/89/0123"[i] - '0'];
    else if (value && *value)
        strncpy(text, value, sizeof text - 1), text[sizeof text - 1] = 0;
    const float base = a.y - b->border[TOP] - b->padding[TOP] + b->base, x = roundf(a.x + a.wide - 16), y = roundf(a.y + a.high / 2 - 6);
    paint_letters(b->style, text, strlen(text), a.x + 2, base, b->style->color);
    rounded((struct area){ x, y, 12, 12 }, is_time ? 6 : 1, 0, b->style->color);
    if (is_time)
        draw_box((struct area){ x + 5, y + 3, 1, 4 }, b->style->color), draw_box((struct area){ x + 5, y + 6, 3, 1 }, b->style->color);
    else
        draw_box((struct area){ x, y, 12, 4 }, b->style->color);
}

const struct node *chosen_option(const struct node *select) {  // the last one that's selected, or the first one that can be
    const struct node *first = NULL, *chosen = NULL;
    for (const struct node *o = select->first; o; o = node_next(o, select))
        if (node_is(o, W_option)) {
            first = first || node_has(o, W_disabled) ? first : o;
            chosen = node_has(o, W_selected) ? o : chosen;
        }
    return chosen ? chosen : first;
}

static size_t label_of(const struct node *option, char *to, size_t room) {
    const char *label = node_value(option, W_label);
    if (!label || !*label)
        return node_is(option, W_option) ? option_text(option, to, room) : 0;
    const size_t length = strlen(label) < room - 1 ? strlen(label) : room - 1;
    memcpy(to, label, length);
    return length;
}

static void paint_choice(const struct box *b, struct area a) {
    const struct style *s = b->style;
    const struct node *chosen = chosen_option(b->node);
    char text[1000];
    const size_t length = chosen ? label_of(chosen, text, sizeof text) : 0;
    const float base = a.y - b->border[TOP] - b->padding[TOP] + b->base, inside = s->appearance == W_none ? 0 : 4;
    const struct clip before = clip_to((struct area){ a.x, a.y - 4, a.wide - 4 * inside, a.high + 8 }, NULL);
    paint_words(s, text, length, (struct area){ a.x + inside, a.y, a.wide - 5 * inside, a.high }, base);
    clip_back(before);
    if (s->appearance == W_none)
        return;
    struct shape shape = { 0 }, thick = { 0 };
    const float x = roundf(a.x + a.wide + b->padding[RIGHT]) - 12, y = floorf(a.y + a.high / 2 - 2 + 0.5f);
    const struct paint paint = plain(s->color);
    shape_move(&shape, x, y);
    shape_line(&shape, x + 4, y + 4);
    shape_line(&shape, x + 8, y);
    shape_stroke(&thick, &shape, &(struct stroke){ .width = 2, .miter = 4, .cap = W_butt, .join = W_miter });
    draw_shape(&thick, same_place, NOT_ZERO, &paint);
    shape_free(&shape);
    shape_free(&thick);
}

static void paint_list(const struct box *b, struct area a) {
    const struct style *s = b->style;
    const float high = ceilf(s->font_size * 1.2f) + 1;
    float y = a.y;
    char text[1000];
    for (const struct node *o = b->node->first; o && y < a.y + a.high; o = node_next(o, b->node)) {
        if (!node_is(o, W_option) && !node_is(o, W_optgroup))
            continue;
        const size_t length = label_of(o, text, sizeof text);
        const struct style *own = o->style && o->style->display != W_none ? o->style : s;
        if (node_has(o, W_selected))
            draw_box((struct area){ a.x, y, a.wide, high }, 0xffcecece);
        paint_letters(own, text, length, a.x + (node_is(o->parent, W_optgroup) ? 20 : 2), y + letters_up(s), own->color);
        y += high;
    }
}

static void paint_file(const struct box *b, struct area a) {
    static const char button[] = "Choose File", none[] = "No file chosen";
    const struct style *s = b->style;
    const float wide = ceilf(text_width(s, button, sizeof button - 1)) + 16, base = a.y + b->base;
    rounded(whole((struct area){ a.x, a.y, wide, a.high }), 2, TRACK, LINE);
    paint_letters(s, button, sizeof button - 1, a.x + 8, base, s->color);
    paint_letters(s, none, sizeof none - 1, a.x + wide + 4, base, s->color);
}

void paint_field(const struct box *b, struct area a) {
    const struct node *n = b->node;
    const int kind = field_kind(n), is_off = node_has(n, W_disabled);
    const struct clip before = clip_to((struct area){ a.x, a.y - b->padding[TOP], a.wide, a.high + b->padding[TOP] + b->padding[BOTTOM] }, NULL);
    if (kind == TEXT_FIELD || kind == AREA_FIELD)
        paint_texts(b, a, kind);
    else if (kind == DATE_FIELD)
        paint_date(b, a);
    else if (kind == LIST_FIELD)
        paint_list(b, a);
    clip_back(before);
    if (kind == CHOICE_FIELD)
        paint_choice(b, a);
    if (b->style->appearance == W_none)
        return;
    if (kind == CHECK_FIELD || kind == RADIO_FIELD)
        paint_check(whole(a), kind == RADIO_FIELD, n->state & CHECKED, is_off);
    else if (kind == RANGE_FIELD)
        paint_range(n, a, is_off);
    else if (kind == BAR_FIELD)
        paint_bar(n, a);
    else if (kind == FILE_FIELD)
        paint_file(b, a);
    else if (kind == COLOR_FIELD) {
        const char *value = node_value(n, W_value);
        const uint32_t color = 0xff000000 | (value && *value == '#' ? strtoul(value + 1, NULL, 16) & 0xffffff : 0);
        a = whole((struct area){ a.x + 2, a.y + 4, a.wide - 4, a.high - 8 });
        draw_box(a, 0xff777777);
        draw_box((struct area){ a.x + 1, a.y + 1, a.wide - 2, a.high - 2 }, color);
    }
}
