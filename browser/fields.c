// The fields of forms: how big they are, and where the text in them stands.
#include "script.h"
#include <strings.h>

int field_is(const struct node *n) {
    return n->kind == ELEMENT && n->space == HTML && (n->name == W_input || n->name == W_button || n->name == W_select || n->name == W_textarea
                                                      || n->name == W_option || n->name == W_optgroup || n->name == W_fieldset || n->state & IS_FIELD);
}

int field_is_off(const struct node *n) {
    if (!field_is(n))
        return 0;
    const struct node *below = NULL;  // a group turns off everything in it, but not what's in its title
    for (const struct node *p = n; p && p->kind != FRAGMENT; below = p, p = p->parent) {
        const struct node *title = below && node_is(p, W_fieldset) ? p->first : NULL;
        while (title && !node_is(title, W_legend))
            title = title->after;
        if (node_has(p, W_disabled) && (p == n || (node_is(p, n->name == W_option ? W_optgroup : W_fieldset) && (!title || title != below))))
            return 1;
    }
    return 0;
}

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
    const float w = s->fonts->first->average * (floorf(s->font_size * 64) / 64) / s->fonts->first->units;
    return max2(w, roundf(w));
}

int number_in(const struct node *n, word name, int usual) {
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

static const char no_file[] = "No file chosen";
static const char *file_button(const struct node *n) { return node_has(n, W_multiple) ? "Choose Files" : "Choose File"; }
static float file_button_width(const struct node *n, const struct style *s) { return text_width(s, file_button(n), strlen(file_button(n))) + 16; }

static float widest_option(const struct node *n, const struct style *s, float inside, int with_titles) {  // `inside` is how much further right the ones in a group are
    float widest = 0;
    char text[1000];
    int is_hidden = 0;           // that only counts in lists
    for (const struct node *o = n->first; o; o = is_hidden ? node_next_whole(o, n) : node_next(o, n)) {
        const char *label = node_value(o, W_label);
        is_hidden = with_titles && o->kind == ELEMENT && o->style && o->style->display == W_none;
        if (is_hidden)
            continue;
        if (node_is(o, W_option)) {
            const size_t length = label && *label ? strlen(label) : option_text(o, text, sizeof text);
            widest = max2(widest, text_width(s, label && *label ? label : text, length) + (node_is(o->parent, W_optgroup) ? inside : 0));
        } else if (with_titles && node_is(o, W_optgroup) && label && o->style) {
            widest = max2(widest, text_width(o->style, label, strlen(label)));
        }
    }
    return widest;
}

int is_check(const struct node *n) { return field_kind(n) == CHECK_FIELD || field_kind(n) == RADIO_FIELD; }

// Boxes to check can have parts of their own, like the knob that makes one look like a switch.
static int has_parts(const struct node *n) {
    const struct style *const before = n->before_style, *const after = n->after_style;
    return (before && before->has_content > 0 && before->display != W_none) || (after && after->has_content > 0 && after->display != W_none);
}

struct box *field_box(struct node *n) {
    const int kind = field_kind(n);
    const struct style *s = n->style;
    if (kind == NO_FIELD || (kind == IMAGE_FIELD && picture_file(n) && picture_file(n)->state != MISSING)
        || (is_check(n) && has_parts(n)))
        return NULL;
    font_sign(s->fonts, 'x');    // how big it is goes by its font, even as long as there are no letters in it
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
        const char *label = *field_label(n) ? field_label(n) : "\xe2\x80\x8b";  // nobody sees that one, but it's as high as others
        *t = (struct box){ .kind = TEXT_BOX, .node = n, .style = s, .text = label, .length = strlen(label), .on_line = 1, .parent = b };
        b->kind = FLOW_BOX;
        b->has_lines = b->centers = 1;
        b->first = b->last = t;
        b->natural_w = b->natural_h = NOTHING;
        break;
    }
    case TEXT_FIELD:
        b->natural_w = ceilf(letter * (number_in(n, W_size, 20) - 1) + roundf(s->fonts->first->widest * s->font_size / s->fonts->first->units) - 0.01f);
        b->natural_h = length_has_part(s->height) ? usual_line : max2(line, usual_line);  // the way it is in other browsers
        break;
    case AREA_FIELD:
        b->natural_w = ceilf(letter * number_in(n, W_cols, 20) - 0.01f) + (s->overflow_y == W_hidden || s->overflow_y == W_clip || s->no_bar[1] ? 0 : 15);
        b->natural_h = line * number_in(n, W_rows, 2);
        break;
    case CHOICE_FIELD:
        b->natural_w = ceilf(widest_option(n, s, text_width(s, "    ", 4), 0) - 0.01f) + (s->appearance == W_none ? 0 : 20);
        b->natural_h = line + (s->appearance == W_none ? 0 : 2);
        break;
    case LIST_FIELD:
        b->natural_w = widest_option(n, s, 18, 1) + 4;
        b->natural_h = number_in(n, W_size, 4) * (ceilf(s->font_size * 1.2f) + 1);
        break;
    case FILE_FIELD:
        b->natural_w = ceilf(max2(text_width(s, "0", 1) * 34, file_button_width(n, s) + 4 + text_width(s, no_file, sizeof no_file - 1)));
        b->natural_h = line + 6;
        break;
    case DATE_FIELD: {
        const char *type = node_value(n, W_type);
        b->natural_w = letter * (same(type, strlen(type), "time") ? 8 : same(type, strlen(type), "datetime-local") ? 19 : 11) + 32;
        b->natural_h = line + 2;
        break;
    }
    case CHECK_FIELD: case RADIO_FIELD:
        b->natural_w = b->natural_h = s->appearance == W_none ? 0 : CHECK_SIZE;
        break;
    case RANGE_FIELD:
        b->natural_w = 129;
        b->natural_h = 16;
        break;
    default:                     // the style sheet of the browser knows the size of the others
        break;
    }
    return b;
}

static int kind_of_box(const struct box *b) {
    return b->node && !b->part ? field_kind(b->node) : NO_FIELD;
}

int is_field_box(const struct box *b) {
    const int kind = kind_of_box(b);
    return kind != NO_FIELD && kind != IMAGE_FIELD;
}

void field_lines(struct box *b) {
    const int kind = kind_of_box(b);
    const struct style *s = b->style;
    if (kind == CHECK_FIELD || kind == RADIO_FIELD || kind == RANGE_FIELD || kind == BAR_FIELD)
        b->base = b->last_base = b->h;
    if (kind != TEXT_FIELD && kind != CHOICE_FIELD && kind != FILE_FIELD && kind != DATE_FIELD && kind != COLOR_FIELD)
        return;
    const float line = kind == TEXT_FIELD ? max2(line_height_of(s), usual_line_height(s)) : line_height_of(s), up = letters_up(s);
    b->base = b->border[TOP] + b->padding[TOP] + (b->h - upright(b) - line) / 2 + floorf((line - up - letters_down(s)) / 2) + up;
}

// Painting. As long as the page doesn't say how a field looks, it looks like in other browsers.
struct tones { uint32_t on, mark, box, line, track, edge; };  // what's on, the mark in it, an empty box with its line, and a bar with its line

static struct tones tones_of(const struct style *s, int is_off) {  // is_off: nobody can change it
    static const struct tones all[] = {
        { 0xff0075ff, 0xffffffff, 0xffffffff, 0xff767676, 0xffefefef, 0x80767676 }, { 0xff99c8ff, 0xff3b3b3b, 0xff3b3b3b, 0xff858585, 0xff3b3b3b, 0xff858585 },
        { 0xffd1d1d1, 0xffededed, 0xfff8f8f8, 0xffd1d1d1, 0xfffafafa, 0x4d767676 }, { 0xff757575, 0xff3b3b3b, 0xff3b3b3b, 0xff626262, 0xff363636, 0xff626262 },
    };
    struct tones own = all[2 * !!is_off + !!s->dark];
    if (!s->accent || is_off)
        return own;
    const uint32_t color = real_color(s->accent, s), clear = 255 - (color >> 24);
    own.on = 0xff000000;
    for (int i = 0; i < 24; i += 8)
        own.on |= ((color >> i & 255) * (255 - clear) + 255 * clear) / 255 << i;
    const struct tones *by = &all[brightness_of(own.on) > 0.3f];  // the mark has to stand out
    own.mark = by->mark, own.track = by->track, own.edge = by->edge;
    return own;
}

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
        rounded(a, 2, s->background_color, s->border_color[TOP] & 0xff000000 && field_is_off(b->node) ? s->border_color[TOP] : tones_of(s, 0).line);
        return 1;
    case TEXT_FIELD: case AREA_FIELD: case CHOICE_FIELD: case LIST_FIELD: case DATE_FIELD: {  // only the dots in the corners are missing
        const int is_off = field_is_off(b->node);
        const uint32_t line = is_off && !s->dark ? 0x4d767676 : tones_of(s, is_off).line;
        draw_box((struct area){ a.x + 1, a.y + 1, a.wide - 2, a.high - 2 }, kind == CHOICE_FIELD && !is_off ? tones_of(s, 0).box : s->background_color);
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

static void paint_check(struct area a, int is_round, int is_on, int is_mixed, struct tones t) {
    const float x = a.x, y = a.y, w = a.wide, h = a.high;
    const struct paint mark = plain(t.mark);
    if (is_round) {
        rounded(a, w / 2, is_on ? t.mark : t.box, is_on ? t.on : t.line);
        if (is_on)
            rounded((struct area){ x + 0.2f * w, y + 0.2f * h, 0.6f * w, 0.6f * h }, 0.3f * w, t.on, 0);
        return;
    }
    rounded(a, 2, is_on || is_mixed ? t.on : t.box, is_on || is_mixed ? 0 : t.line);
    if (is_mixed)
        rounded((struct area){ x + 0.18f * w, y + 0.42f * h, 0.64f * w, 0.16f * h }, 0.08f * h, t.mark, 0);
    if (!is_on || is_mixed)
        return;
    struct shape shape = { 0 }, thick = { 0 };
    shape_move(&shape, x + 0.2f * w, y + 0.5f * h);
    shape_line(&shape, x + 0.4f * w, y + 0.7f * h);
    shape_line(&shape, x + 0.8f * w, y + 0.2f * h);
    shape_stroke(&thick, &shape, &(struct stroke){ .width = 0.16f * w, .miter = 4, .cap = W_butt, .join = W_miter });
    draw_shape(&thick, same_place, NOT_ZERO, &mark);
    shape_free(&shape);
    shape_free(&thick);
}

static void paint_track(struct area a, float from, float to, struct tones t) {  // from and to are parts of it
    const float radii[8] = { 4, 4, 4, 4, 4, 4, 4, 4 };
    const struct clip before = clip_to(a, radii);
    draw_box(a, t.track);
    draw_box((struct area){ a.x + from * a.wide, a.y, (to - from) * a.wide, a.high }, t.on);
    clip_back(before);
    rounded(a, 4, 0, t.edge);
}

static float value_in(const struct node *n, word name, float usual) {
    const char *value = node_value(n, name), *at = value;
    const float number = value ? read_float(&at, value + strlen(value)) : 0;
    return at != value ? number : usual;
}

static void paint_bar(const struct node *n, struct area a, struct tones t, int is_dark) {
    const float least = n->name == W_meter ? value_in(n, W_min, 0) : 0, most = max2(least, value_in(n, W_max, 1));
    const float value = max2(least, min2(most, value_in(n, W_value, NOTHING))), part = most > least ? (value - least) / (most - least) : 0;
    a.y += a.high / 4, a.high /= 2;
    if (n->name == W_meter) {
        const float low = max2(least, value_in(n, W_low, least)), high = max2(low, min2(most, value_in(n, W_high, most)));
        const float best = value_in(n, W_optimum, (least + most) / 2);
        const int place = value < low ? 0 : value > high ? 2 : 1, wanted = best < low ? 0 : best > high ? 2 : 1, away = abs(place - wanted);
        a = whole(a);
        t.on = away == 0 ? is_dark ? 0xff74b374 : 0xff107c10 : away == 1 ? 0xffffb900 : 0xffd83b01;
        t.track = is_dark ? 0xff3b3b3b : 0xffefefef, t.edge = is_dark ? 0xff858585 : 0xffcbcbcb;
    } else if (!node_has(n, W_value)) {  // nobody knows how long it takes
        paint_track(a, 0.15f, 0.35f, t);
        return;
    }
    paint_track(a, 0, part, t);
}

static void paint_range(const struct node *n, struct area a, struct tones t) {
    const float least = value_in(n, W_min, 0), most = max2(least, value_in(n, W_max, 100)), value = max2(least, min2(most, value_in(n, W_value, (least + most) / 2)));
    const float part = most > least ? (value - least) / (most - least) : 0, x = a.x + 8 + part * (a.wide - 16), y = a.y + a.high / 2;
    paint_track(whole((struct area){ a.x + 1, y - 4, a.wide - 2, 8 }), 0, a.wide > 2 ? (x - a.x - 1) / (a.wide - 2) : 0, t);
    rounded((struct area){ x - 7.5f, y - 7.5f, 15, 15 }, 7.5f, t.on, 0);
}

static void paint_words(const struct style *s, const char *text, size_t length, struct area a, float base) {  // on one line, as far left or right as the page says
    const float wide = text_width(s, text, length), room = max2(0, a.wide - wide);
    const word way = s->text_align;
    const int is_right = way == W_right || way == W_end || way == W__webkit_right, is_middle = way == W_center || way == W__webkit_center;
    paint_letters(s, text, length, a.x + (is_right ? room : is_middle ? room / 2 : 0), base, real_color(s->text_fill, s));
}

static void paint_date(const struct box *b, struct area a) {  // shortcut: always the American way, until RYGAN knows other languages
    const char *type = node_value(b->node, W_type), *value = node_value(b->node, W_value);
    const int is_time = !strcasecmp(type, "time");
    const char *text = value && *value ? value : is_time ? "--:-- --" : !strcasecmp(type, "month") ? "---------" : "mm/dd/yyyy";
    const float base = a.y - b->border[TOP] - b->padding[TOP] + b->base, x = roundf(a.x + a.wide - 16), y = roundf(a.y + a.high / 2 - 6);
    if (!strcasecmp(type, "date"))
        paint_typed(b, a);
    else
        paint_letters(b->style, text, strlen(text), a.x + 2, base, b->style->color);
    rounded((struct area){ x, y, 12, 12 }, is_time ? 6 : 1, 0, b->style->color);
    if (is_time)
        draw_box((struct area){ x + 5, y + 3, 1, 4 }, b->style->color), draw_box((struct area){ x + 5, y + 6, 3, 1 }, b->style->color);
    else
        draw_box((struct area){ x, y, 12, 4 }, b->style->color);
}

const char *option_value(const struct node *option, char *to, size_t room) {
    if (node_has(option, W_value))
        return node_value(option, W_value);
    option_text(option, to, room);
    return to;
}

int field_is_empty(struct node *n) {
    const int kind = field_kind(n);
    const struct node *chosen = node_is(n, W_select) ? chosen_option(n) : NULL;
    char text[100];
    size_t length = 1;
    if (kind == TEXT_FIELD || kind == AREA_FIELD || kind == DATE_FIELD)
        field_text(n, &length);
    if (kind == CHECK_FIELD || kind == RADIO_FIELD)
        return !(n->state & CHECKED);
    if (kind == FILE_FIELD)
        return !upload_of(n, 0);
    return node_is(n, W_select) ? !chosen || !*option_value(chosen, text, sizeof text) : !length;
}

#define LETTERS "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"

static int is_mail(const char *text) {
    const char *at = text + strspn(text, LETTERS ".!#$%&'*+/=?^_`{|}~-");
    if (at == text || *at != '@')
        return 0;
    do {                         // the parts of a name like mail.example.com
        const size_t length = strspn(++at, LETTERS "-");
        if (!length || length > 63 || *at == '-' || at[length - 1] == '-')
            return 0;
        at += length;
    } while (*at == '.');
    return !*at;
}

// Dates and times in the way of websites, like 2026-12-31, are in their order as texts, too. Returns -1 or 1 if it's too little or too much.
static int is_out_of(const struct node *n, const char *text, int is_number) {
    const char *limits[2] = { node_value(n, W_min), node_value(n, W_max) };
    for (int i = 0; i < 2; i++) {
        const double differs = !limits[i] || !*limits[i] ? 0 : is_number ? strtod(text, NULL) - strtod(limits[i], NULL) : strcmp(text, limits[i]);
        if (i ? differs > 0 : differs < 0)
            return i ? 1 : -1;
    }
    return 0;
}

static int is_off_step(const struct node *n, const char *text) {
    const char *by = node_value(n, W_step), *base = node_value(n, W_min) ? node_value(n, W_min) : node_value(n, W_value);
    const double step = by && strtod(by, NULL) > 0 ? strtod(by, NULL) : 1, count = (strtod(text, NULL) - (base ? strtod(base, NULL) : 0)) / step;
    return !(by && !strcasecmp(by, "any")) && fabs(count - round(count)) > 1e-6;
}

static int has_wrong_text(struct node *n) {
    const char *type = node_is(n, W_input) && node_value(n, W_type) ? node_value(n, W_type) : "", *pattern = node_value(n, W_pattern);
    const int kind = field_kind(n), is_number = !strcasecmp(type, "number");
    size_t length;
    char *end;
    if (kind != TEXT_FIELD && kind != DATE_FIELD)
        return 0;
    const char *text = field_text(n, &length);
    if (!length)
        return 0;
    if (!strcasecmp(type, "email") && !node_has(n, W_multiple) && !is_mail(text))
        return 1;
    if (!strcasecmp(type, "url") && !scheme_of(text))
        return 1;
    if (is_number && (strtod(text, &end), end == text || *end))
        return 1;
    if ((is_number || kind == DATE_FIELD) && (is_out_of(n, text, is_number) || (is_number && is_off_step(n, text))))
        return 1;
    return scripts && pattern && *pattern && !is_number && kind == TEXT_FIELD && !engine_fits(scripts, pattern, text);  // shortcut: only with scripts
}

static int is_group_empty(const struct node *n) {  // for radio buttons: one of them has to be on, but none is
    int is_needed = 0;
    for (const struct node *top = node_root(n), *o = top; o; o = node_next_seen(o, top))
        if (node_is(o, W_input) && is_same_group(o, n)) {
            if (o->state & CHECKED)
                return 0;
            is_needed |= node_has(o, W_required);
        }
    return is_needed && node_value(n, W_name) && *node_value(n, W_name);
}

int field_has_text(const struct node *n) {
    const int kind = field_kind(n);
    return kind == TEXT_FIELD || kind == AREA_FIELD || kind == DATE_FIELD;
}

int field_is_needed(const struct node *n) {
    const int kind = field_kind(n);
    return node_has(n, W_required) && kind != NO_FIELD && kind != BUTTON_FIELD && kind != IMAGE_FIELD && kind != RANGE_FIELD && kind != COLOR_FIELD;
}

int field_is_checked(const struct node *n) {
    const int kind = field_kind(n);
    const char *type = node_value(n, W_type);
    if (node_is(n, W_form) || node_is(n, W_fieldset))
        return 1;
    if (!field_is(n) || n->name == W_option || n->name == W_optgroup || node_has(n, W_readonly) || field_is_off(n) || (kind == NO_FIELD && node_is(n, W_input)))
        return 0;
    return !((node_is(n, W_button) || kind == BUTTON_FIELD) && type && (!strcasecmp(type, "button") || !strcasecmp(type, "reset")));
}

int field_is_wrong(struct node *n) {
    int is_wrong = n->state & IS_WRONG;
    const int is_form = node_is(n, W_form), kind = field_kind(n);
    if (is_form || node_is(n, W_fieldset)) {
        struct node *top = is_form ? node_root(n) : n;
        for (struct node *o = node_next_seen(top, top); o && !is_wrong; o = node_next_seen(o, top))
            is_wrong = o != n && field_is(o) && o->name != W_fieldset && (!is_form || form_of(o) == n) && field_is_checked(o) && field_is_wrong(o);
        return is_wrong;
    }
    n->state |= TEXT_MATTERS;
    is_wrong = is_wrong || (kind == RADIO_FIELD ? is_group_empty(n) : node_has(n, W_required) && field_is_empty(n)) || has_wrong_text(n);
    if (n->edit)
        n->edit->was_wrong = is_wrong;
    return is_wrong;
}

struct node *chosen_option(const struct node *select) {
    for (struct node *o = select->first; o; o = node_next(o, select))
        if (node_is(o, W_option) && o->state & CHECKED)
            return o;
    return NULL;
}

size_t option_label(const struct node *option, char *to, size_t room) {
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
    const size_t length = chosen ? option_label(chosen, text, sizeof text) : 0;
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

float list_row(const struct style *s) { return ceilf(s->font_size * 1.2f) + 1; }  // how high a line in a list is

struct node *next_choice(const struct node *select, const struct node *before) {
    struct node *n = before ? node_next(before, select) : select->first;
    while (n && !((node_is(n, W_option) || node_is(n, W_optgroup)) && n->style && n->style->display != W_none))
        n = node_next(n, select);
    return n;
}

static void paint_list(const struct box *b, struct area a) {
    const struct style *s = b->style;
    const float high = list_row(s);
    float y = a.y - b->node->scroll_y;
    char text[1000];
    for (const struct node *o = NULL; (o = next_choice(b->node, o)) && y < a.y + a.high; y += high) {
        const struct style *own = o->style && o->style->display != W_none ? o->style : s;
        if (y + high < a.y)
            continue;
        if (o->state & CHECKED)
            draw_box((struct area){ a.x, y, a.wide, high }, 0xffcecece);
        paint_letters(own, text, option_label(o, text, sizeof text), a.x + (node_is(o->parent, W_optgroup) ? 20 : 2), y + letters_up(s), own->color);
    }
}

// A name that's too long loses something in the middle.
static void fit(char *text, size_t room, const struct style *s, float wide) {
    char *const all = strdup(text);
    size_t start = strlen(text) / 2, end = start;
    while (all && start && text_width(s, text, strlen(text)) > wide) {
        const int is_left = start > strlen(all) - end;
        do
            is_left ? start-- : end++;
        while (start && ((is_left ? all[start] : all[end]) & 0xc0) == 0x80);  // not in the middle of a letter
        snprintf(text, room, "%.*s\u2026%s", (int)start, all, all + end);
    }
    free(all);
}

static void paint_file(const struct box *b, struct area a, int is_off) {
    const char *button = file_button(b->node);
    char text[300];
    int count = 0;
    while (upload_of(b->node, count))
        count++;
    snprintf(text, sizeof text, count > 1 ? "%d files" : count ? upload_of(b->node, 0)->name : no_file, count);
    const struct style *s = b->style;
    const float wide = file_button_width(b->node, s), base = a.y - b->border[TOP] - b->padding[TOP] + b->base;
    rounded(whole((struct area){ a.x, a.y, wide, a.high }), 2, s->dark ? 0xff6b6b6b : 0xffefefef, tones_of(s, is_off).line);
    paint_letters(s, button, strlen(button), a.x + 8, base, is_off ? (s->dark ? 0x4dffffff : 0x4d101010) : s->color);
    fit(text, sizeof text, s, a.wide - wide - 4);
    paint_letters(s, text, strlen(text), a.x + wide + 4, base, s->color);
}

void paint_field(const struct box *b, struct area a) {
    const struct node *n = b->node;
    const int kind = field_kind(n), is_off = field_is_off(n);
    const float left = kind == AREA_FIELD ? b->padding[LEFT] : 0, right = kind == AREA_FIELD ? b->padding[RIGHT] : 0;
    const struct clip before = clip_to((struct area){ a.x - left, a.y - b->padding[TOP], a.wide + left + right,
                                                      a.high + b->padding[TOP] + b->padding[BOTTOM] }, NULL);
    if (kind == TEXT_FIELD || kind == AREA_FIELD)
        paint_typed(b, a);
    else if (kind == DATE_FIELD)
        paint_date(b, a);
    else if (kind == LIST_FIELD)
        paint_list(b, a);
    clip_back(before);
    if (kind == CHOICE_FIELD)
        paint_choice(b, a);
    if (kind == FILE_FIELD)
        paint_file(b, a, is_off);
    if (b->style->appearance == W_none)
        return;
    const struct tones tones = tones_of(b->style, is_off);
    const float size = min2(a.wide, a.high);  // of a mark. It stays square, even if the page stretches its box
    if (kind == CHECK_FIELD || kind == RADIO_FIELD)
        paint_check(whole((struct area){ a.x + (a.wide - size) / 2, a.y + (a.high - size) / 2, size, size }), kind == RADIO_FIELD,
                    n->state & CHECKED, kind == CHECK_FIELD && n->state & IS_MIXED, tones);
    else if (kind == RANGE_FIELD)
        paint_range(n, a, tones);
    else if (kind == BAR_FIELD)
        paint_bar(n, a, tones, b->style->dark);
    else if (kind == COLOR_FIELD) {
        const char *value = node_value(n, W_value);
        const uint32_t color = 0xff000000 | (value && *value == '#' ? strtoul(value + 1, NULL, 16) & 0xffffff : 0);
        a = whole((struct area){ a.x + 2, a.y + 4, a.wide - 4, a.high - 8 });
        draw_box(a, 0xff777777);
        draw_box((struct area){ a.x + 1, a.y + 1, a.wide - 2, a.high - 2 }, color);
    }
}

// Of those that want to be chosen, the last one is. If there's none, it's the first one, because that kind of list always shows one.
void choice_settle(struct node *select) {
    struct node *first = NULL, *chosen = NULL;
    for (struct node *o = select->first; o; o = node_next(o, select)) {
        if (!node_is(o, W_option))
            continue;
        first = first || field_is_off(o) ? first : o;
        if (!(o->state & CHECKED))
            continue;
        if (chosen && !node_has(select, W_multiple))
            chosen->state &= ~CHECKED;
        chosen = o;
    }
    if (!chosen && first && field_kind(select) == CHOICE_FIELD)
        first->state |= CHECKED;
}

static void set_checked(struct node *n, int is_on) { n->state = is_on ? n->state | CHECKED : n->state & ~CHECKED; }

void field_forget(struct node *n) {
    uploads_drop(n);
    if (n->edit) {
        heap_drop(n->edit->text, n->edit->room);
        heap_drop(n->edit, sizeof *n->edit);
    }
    n->edit = NULL;
    n->scroll_x = n->scroll_y = 0;
}

void field_write(struct node *n, const char *text, size_t length) {
    struct edit *e = field_edit(n);
    if (e->length == length && !memcmp(e->text, text, length)) {  // the cursor stays where it is
        e->is_new = 1;
        return;
    }
    if (length >= e->room) {
        heap_drop(e->text, e->room);
        e->text = heap_take(e->room = length + 100);
    }
    memcpy(e->text, text, length);
    e->text[e->length = length] = 0;
    e->is_new = 1;
    edit_move(e, length, 0);
}

static int has_text(int kind) { return kind == TEXT_FIELD || kind == RANGE_FIELD || kind == COLOR_FIELD || kind == DATE_FIELD; }

// Its type has changed. What's typed stays with it as far as the new type can have it.
void field_turns(struct node *n, int before) {
    const int kind = field_kind(n);
    if (has_text(kind) == has_text(before) && kind != FILE_FIELD)
        return;
    if (has_text(before) && n->edit && n->edit->length && kind != FILE_FIELD)
        change_attribute(n, W_value, n->edit->text, n->edit->length);
    field_forget(n);
}

// Radio buttons with the same name belong together, and only one of them can be on.
int is_same_group(const struct node *a, const struct node *b) {
    const char *name = field_kind(a) == RADIO_FIELD ? node_value(a, W_name) : NULL, *other = node_value(b, W_name);
    return a == b || (name && *name && other && field_kind(b) == RADIO_FIELD && !strcmp(name, other) && form_of(a) == form_of(b) && node_root(a) == node_root(b));
}

struct node *select_of(const struct node *option) {
    struct node *around = option->parent;
    while (around && !node_is(around, W_select))
        around = around->parent;
    return around;
}

// The page has one more option. A list that only shows one always has one that's chosen.
void option_joins(struct node *option) {
    struct node *select = select_of(option);
    if (select && (option->state & CHECKED || (field_kind(select) == CHOICE_FIELD && !chosen_option(select))))
        choice_settle(select);
}

void field_joins(struct node *n) {
    struct node *select = node_is(n, W_option) ? select_of(n) : NULL;
    const int is_only = select && !node_has(select, W_multiple);
    struct node *const top = field_kind(n) == RADIO_FIELD ? node_root(n) : is_only ? select : NULL;
    for (struct node *other = top; other; other = node_next_seen(other, top))
        if (other != n && (is_only ? node_is(other, W_option) : is_same_group(other, n)))
            other->state &= ~CHECKED;
}

void field_check(struct node *n, int is_on) {
    struct node *select = node_is(n, W_option) ? select_of(n) : NULL;
    if (is_on)
        field_joins(n);
    set_checked(n, is_on);
    n->state |= TOUCHED;
    if (select && !is_on)
        choice_settle(select);
}

// What's in it, checked or chosen is what the page says again.
void field_reset(struct node *n) {
    if (node_is(n, W_option))    // its <select> does that
        return;
    field_forget(n);
    n->state &= ~TOUCHED;
    set_checked(n, node_is(n, W_input) && node_has(n, W_checked));
    for (struct node *o = node_is(n, W_select) ? n->first : NULL; o; o = node_next(o, n))
        if (node_is(o, W_option))
            set_checked(o, node_has(o, W_selected));
    if (node_is(n, W_select))
        choice_settle(n);
}
