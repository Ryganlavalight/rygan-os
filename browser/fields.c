// The fields of forms: how big they are, and where the text in them stands.
#include "picture.h"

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

static int is_mono(const struct style *s) {  // all letters are as wide
    return font_advance(s->font, font_glyph(s->font, 'i')) == font_advance(s->font, font_glyph(s->font, 'm'));
}

static float letter_width(const struct style *s) {  // of a usual one
    return font_advance(s->font, font_glyph(s->font, '0')) * s->font_size * (is_mono(s) ? 1 : 1.045f);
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

static float widest_option(const struct node *n, const struct style *s) {
    float widest = 0;
    char text[1000];
    for (const struct node *o = n->first; o; o = node_next(o, n))
        if (node_is(o, W_option)) {
            const char *label = node_value(o, W_label);
            const size_t length = label && *label ? strlen(label) : option_text(o, text, sizeof text);
            widest = max2(widest, text_width(s, label && *label ? label : text, length));
        }
    return ceilf(widest - 0.01f);
}

struct box *field_box(struct node *n) {
    const int kind = field_kind(n);
    const struct style *s = n->style;
    if (kind == NO_FIELD || (kind == IMAGE_FIELD && picture_file(n) && picture_file(n)->state != MISSING))
        return NULL;
    const float line = line_height_of(s), letter = letter_width(s);
    struct box *b = pool_take(&layout_pool, sizeof *b);
    b->node = n;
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
        b->natural_w = ceilf(letter - 0.01f) * number_in(n, W_size, 20) + (is_mono(s) ? ceilf(letter - 0.01f) : ceilf(s->font_size * 1.25f - 0.51f));
        b->natural_h = line;
        break;
    case AREA_FIELD:
        b->natural_w = letter * number_in(n, W_cols, 20) + 15;
        b->natural_h = line * number_in(n, W_rows, 2);
        break;
    case CHOICE_FIELD:
        b->natural_w = widest_option(n, s) + (s->appearance == W_none ? 0 : 20);
        b->natural_h = line + (s->appearance == W_none ? 0 : 2);
        break;
    case LIST_FIELD:
        b->natural_w = widest_option(n, s) + 4;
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
