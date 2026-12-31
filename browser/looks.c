// The styles of a page, for scripts: what they write into the attribute "style", and what a part looks like in the end.
#include "script.h"
#include <stdio.h>
#include <strings.h>


static void add(chars *to, const char *text) {
    while (*text)
        ADD(to) = *text++;
}

static JSValue text_from(JSContext *ctx, chars *text) {
    const JSValue value = new_text(ctx, text->items ? text->items : "", text->count);
    free(text->items);
    *text = (chars){ 0 };
    return value;
}

static void add_number(chars *to, float number, const char *unit) {
    char text[60];
    snprintf(text, sizeof text, fabsf(number) >= 1e6f ? "%.0f" : "%.6g", number ? (double)number : 0.0);
    if (strchr(text, 'e'))
        snprintf(text, sizeof text, "%.7f", number);
    add(to, text);
    add(to, unit);
}

static void add_color(chars *to, uint32_t c) {
    char text[60];
    const int alpha = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    const float short_one = roundf(alpha / 2.55f) / 100;
    snprintf(text, sizeof text, alpha == 255 ? "rgb(%d, %d, %d)" : "rgba(%d, %d, %d, ", r, g, b);
    add(to, text);
    if (alpha != 255)
        add_number(to, (int)roundf(short_one * 255) == alpha ? short_one : roundf(alpha / 0.255f) / 1000, ")");
}

static void add_text(chars *to, const char *text, size_t length) {  // in quotes
    ADD(to) = '"';
    for (size_t i = 0; i < length; i++) {
        char sign[8];
        if ((uint8_t)text[i] < ' ' || text[i] == 127) {  // like the end of a line
            snprintf(sign, sizeof sign, "\\%x ", text[i]);
            add(to, sign);
            continue;
        }
        if (text[i] == '"' || text[i] == '\\')
            ADD(to) = '\\';
        ADD(to) = text[i];
    }
    ADD(to) = '"';
}

// Values the way browsers write them: "0" is "0px" where it's a size, and #fff is rgb(255, 255, 255).
static int needs_unit(word property) {
    static const word others[] = { W_font_size, W_border_top_left_radius, W_border_top_right_radius, W_border_bottom_left_radius, W_border_bottom_right_radius,
        W_border_radius, W_margin, W_padding, W_scroll_margin, W_scroll_padding, W_inset, W_border_width, W_gap, W_transform_origin, W_background_position, W_background_size, W_box_shadow,
        W_text_shadow, W_border_spacing, W_translate, W_border, W_border_top, W_border_right, W_border_bottom, W_border_left, W_outline, W_object_position,
        W_background_position_x, W_background_position_y, W_vertical_align, W_perspective, 0 };
    const struct field *f = style_field(property);
    if (f)
        return f->kind == LENGTH_ || f->kind == WIDTH_ || f->kind == PIXELS_;
    for (const word *w = others; *w; w++)
        if (*w == property)
            return 1;
    return 0;
}

static int keeps_case(word property) {  // there can be names in it that a page has made up
    return property == W_font_family || property == W_font || !strncmp(word_text(property), "animation", 9) || !strncmp(word_text(property), "grid", 4)
        || !strncmp(word_text(property), "counter", 7) || !strncmp(word_text(property), "list-style", 10) || !strncmp(word_text(property), "container", 9);
}

static void add_function(chars *to, word name) {  // like "translateX". Those are the only ones with a big letter
    const char *text = word_text(name);
    const size_t length = strlen(text);
    add(to, text);
    if ((!strncmp(text, "translate", 9) || !strncmp(text, "scale", 5) || !strncmp(text, "rotate", 6) || !strncmp(text, "skew", 4)) && strchr("xyz", text[length - 1]))
        to->items[to->count - 1] -= 'a' - 'A';
    ADD(to) = '(';
}

void write_tokens(struct tokens t, word property, chars *to) {
    const int is_size = needs_unit(property), is_own = !property;  // own: the value of a name like --color stays the way it is
    const struct token *start = t.at, *colors = NULL;
    int depth = 0, in_move = 0;
    for (const struct token *a = t.at; a < t.end; a++) {
        const int is_comma = a->kind == MARK && a->name == ',', after_open = a > start && (a[-1].kind == FUNCTION || (a[-1].kind == OPEN_ && a[-1].name == '('));
        const int after_comma = a > start && a[-1].kind == MARK && a[-1].name == ',', is_slash = a->kind == MARK && a->name == '/';
        if (a > start && !after_open && !(a->kind == CLOSE && a->name == ')') && !is_comma && (a->space || (!is_own && (after_comma || is_slash || (a[-1].kind == MARK && a[-1].name == '/')))))
            ADD(to) = ' ';
        if (a->kind == FUNCTION && !is_own && a >= colors) {
            uint32_t color;
            struct tokens rest = { a, t.end };
            const struct context c = { 0 };
            if ((a->name == W_rgb || a->name == W_rgba || a->name == W_hsl || a->name == W_hsla) && read_color(&rest, &c, &color)) {
                add_color(to, color);
                a = rest.at - 1;
                continue;
            }
        }
        switch (a->kind) {
        case NAME:
            if (!is_own && !keeps_case(property))
                add(to, word_text(a->name));
            for (uint32_t i = 0; (is_own || keeps_case(property)) && i < a->length; i++)
                ADD(to) = a->text[i];
            break;
        case FUNCTION:
            add_function(to, a->name);
            depth++;
            in_move = !strncmp(word_text(a->name), "translate", 9) ? depth : in_move;
            break;
        case HASH: {
            uint32_t color;
            struct tokens rest = { a, a + 1 };
            const struct context c = { 0 };
            if (!is_own && read_color(&rest, &c, &color)) {
                add_color(to, color);
                break;
            }
            ADD(to) = '#';
            for (uint32_t i = 0; i < a->length; i++)
                ADD(to) = a->text[i];
            break;
        }
        case STRING:
            add_text(to, a->text, a->length);
            break;
        case ADDRESS:
            add(to, "url(");
            add_text(to, a->text, a->length);
            add(to, ")");
            break;
        case NUMBER:
            add_number(to, a->number, !a->number && !is_own && ((is_size && !depth) || in_move) ? "px" : "");
            break;
        case PERCENT:
            add_number(to, a->number, "%");
            break;
        case SIZED:
            add_number(to, a->number, word_text(a->name));
            break;
        case AT:
            ADD(to) = '@';
            add(to, word_text(a->name));
            break;
        default:
            ADD(to) = a->name;
            if (a->kind == OPEN_ && a->name == '(')
                depth++;
            if (a->kind == CLOSE && a->name == ')')
                in_move = in_move == depth-- ? 0 : in_move;
        }
    }
}

float look_width(const char *font, const char *text, size_t length) {
    struct style style;
    float wide = 0;
    FOR_A_MOMENT(font, strlen(font), {
        style_with_font(css_tokens(now_read, strlen(font)), &style);
        wide = text_width(&style, text, length);
    });
    return wide;
}

static int is_custom(const char *name) { return name[0] == '-' && name[1] == '-'; }

static int has_var(struct tokens t) {
    for (; t.at < t.end; t.at++)
        if (t.at->kind == FUNCTION && t.at->name == W_var)
            return 1;
    return 0;
}

static int makes_sense(word property, struct tokens value) {
    struct style style;
    for (const struct token *a = value.at; a < value.end; a++)
        if (a->kind == MARK && (a->name == '!' || a->name == ';'))
            return 0;
    return value.at < value.end && (has_var(value) || style_usual(property) || style_try(property, value, &style));
}

FUNCTION(clean_value) {          // the property and a value for it. Returns how a browser writes that, or nothing if it makes no sense
    (void)this, (void)argc;
    size_t length;
    const char *name = JS_ToCString(ctx, argv[0]), *text = JS_ToCStringLen(ctx, &length, argv[1]);
    JSValue result = JS_UNDEFINED;
    if (name && text && is_custom(name)) {
        while (length && is_blank(*text))
            text++, length--;
        while (length && is_blank(text[length - 1]))
            length--;
        result = new_text(ctx, text, length);
    } else if (name && text) {
        const word property = word_of(name, strlen(name));
        chars clean = { 0 };
        FOR_A_MOMENT(text, length, {
            const struct tokens value = css_tokens(now_read, length);
            if (makes_sense(property, value))
                write_tokens(value, property, &clean);
        });
        if (clean.count)
            result = text_from(ctx, &clean);
    }
    JS_FreeCString(ctx, name);
    return result;
}

FUNCTION(read_declarations) {    // of a style attribute: [name, value, is important, name, ...], without what makes no sense
    (void)this, (void)argc;
    size_t length;
    uint32_t count = 0;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!text)
        return JS_EXCEPTION;
    const JSValue list = JS_NewArray(ctx);
    FOR_A_MOMENT(text, length, {
        const struct body *body = css_body(now_read, length);
        for (int i = 0; body && i < body->count; i++) {
            const struct declaration *d = &body->items[i];
            const int is_own = is_custom(word_text(d->property));
            chars value = { 0 };
            if (!is_own && !makes_sense(d->property, d->value))
                continue;
            write_tokens(d->value, is_own ? W_NONE : d->property, &value);
            JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewString(ctx, word_text(d->property)), JS_PROP_C_W_E);
            JS_DefinePropertyValueUint32(ctx, list, count++, text_from(ctx, &value), JS_PROP_C_W_E);
            JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewBool(ctx, d->important), JS_PROP_C_W_E);
        }
    });
    JS_FreeCString(ctx, text);
    return list;
}

// The look of a part in the end.
static void write_times(const float *times, int count, const char *unit, const char *usual, chars *to) {
    for (int i = 0; i < count; i++) {
        add(to, i ? ", " : "");
        if (times[i] == INFINITY)
            add(to, "infinite");
        else
            add_number(to, times[i], unit);
    }
    if (!count)
        add(to, usual);
}

static void write_words(const word *words, int count, const char *between, const char *usual, chars *to) {
    for (int i = 0; i < count; i++)
        add(to, i ? between : ""), add(to, word_text(words[i]));
    add(to, count ? "" : usual);
}

static void write_length(struct length l, chars *to) {
    static const char *const names[] = { [AUTO] = "auto", [NONE] = "none", [MIN_CONTENT] = "min-content", [MAX_CONTENT] = "max-content", [FIT_CONTENT] = "fit-content", [STRETCH] = "stretch" };
    float px, part;
    if (l.kind != FIXED && l.kind != SUM) {
        add(to, names[l.kind]);
        return;
    }
    if (!length_parts(l, &px, &part))  // shortcut: min() and max() only come out right if there are no percents in them
        px = length_of(l, 0), part = 0;
    if (!part) {
        add_number(to, px, "px");
        return;
    }
    if (px)
        add(to, "calc(");
    add_number(to, part == NO_PART ? 0 : part * 100, "%");
    if (px) {
        add(to, px < 0 ? " - " : " + ");
        add_number(to, fabsf(px), "px)");
    }
}

static void write_shadows(const struct shadow *s, int has_spread, chars *to) {
    if (!s)
        add(to, "none");
    for (; s; s = s->next) {
        add_color(to, s->color);
        const float sizes[] = { s->x, s->y, s->blur, s->spread };
        for (int i = 0; i < 3 + has_spread; i++)
            ADD(to) = ' ', add_number(to, sizes[i], "px");
        add(to, s->inside ? " inset" : "");
        add(to, s->next ? ", " : "");
    }
}

static void write_image(const struct image *i, chars *to) {
    if (i->kind == FROM_ADDRESS) {
        add(to, "url(");
        add_text(to, i->address, i->length);
        add(to, ")");
    } else {
        add(to, i->kind == FROM_GRADIENT ? "linear-gradient()" : "none");  // shortcut: without its colors, until a page needs those
    }
}

static void write_size(struct length l, float whole, int is_there, chars *to) {  // in dots if everything has its place
    if (is_there && (l.kind == FIXED || l.kind == SUM))
        add_number(to, length_of(l, whole), "px");
    else
        write_length(l, to);
}

static float moved(const struct box *b, int side) {  // top, right, bottom and left of something that has its own place
    const struct box *a = box_is_above(b) ? NULL : b->parent;
    while (a && !(holds_away(a->style) || (a->style->position != W_static && b->style->position != W_fixed)))
        a = a->parent;
    if (b->style->inset[side].kind != AUTO)
        return length_of(b->style->inset[side], side == TOP || side == BOTTOM ? a ? a->h - a->border[TOP] - a->border[BOTTOM] : screen.high
                                                                               : a ? a->w - a->border[LEFT] - a->border[RIGHT] : screen.wide);
    const float left = a ? a->page_x + a->border[LEFT] : 0, top = a ? a->page_y + a->border[TOP] : 0;
    const float right = a ? a->page_x + a->w - a->border[RIGHT] : screen.wide, bottom = a ? a->page_y + a->h - a->border[BOTTOM] : screen.high;
    return side == TOP ? b->page_y - b->margin[TOP] - top : side == LEFT ? b->page_x - b->margin[LEFT] - left
           : side == RIGHT ? right - b->page_x - b->w - b->margin[RIGHT] : bottom - b->page_y - b->h - b->margin[BOTTOM];
}

static int is_just_dots(struct length l) { return l.kind == FIXED && !l.part; }

static float own_margin(const struct box *b, const struct style *s, int side) {  // what "auto" came to
    const struct box *a = b->parent;
    if (is_just_dots(s->margin[side]))
        return s->margin[side].px;
    if (s->margin[side].kind != AUTO || is_loose(b) || b->on_line || !a || a->has_lines || a->kind != FLOW_BOX || (side != LEFT && side != RIGHT))
        return b->margin[side];
    return side == LEFT ? b->x - a->border[LEFT] - a->padding[LEFT] : a->w - a->border[RIGHT] - a->padding[RIGHT] - b->x - b->w;
}


static int write_from_box(const struct box *b, const struct style *s, word property, chars *to) {  // what's only known from its place
    int side;
    const int has_size = b->kind != INLINE_BOX, is_whole = s->box_sizing == W_border_box;
    switch (property) {
    case W_width:
        return has_size ? add_number(to, max2(0, b->w - (is_whole ? 0 : across(b))), "px"), 1 : 0;
    case W_height:
        return has_size ? add_number(to, max2(0, b->h - (is_whole ? 0 : upright(b))), "px"), 1 : 0;
    case W_margin_top: case W_margin_right: case W_margin_bottom: case W_margin_left:
        side = property == W_margin_top ? TOP : property == W_margin_right ? RIGHT : property == W_margin_bottom ? BOTTOM : LEFT;
        if (!has_size && s->margin[side].kind == AUTO)
            return 0;
        add_number(to, own_margin(b, s, side), "px");
        return 1;
    case W_padding_top: case W_padding_right: case W_padding_bottom: case W_padding_left:
        side = property == W_padding_top ? TOP : property == W_padding_right ? RIGHT : property == W_padding_bottom ? BOTTOM : LEFT;
        add_number(to, is_just_dots(s->padding[side]) ? s->padding[side].px : b->padding[side], "px");
        return 1;
    case W_top: case W_right: case W_bottom: case W_left:
        side = property == W_top ? TOP : property == W_right ? RIGHT : property == W_bottom ? BOTTOM : LEFT;
        if (is_just_dots(s->inset[side]))
            return add_number(to, s->inset[side].px, "px"), 1;
        if (s->position == W_relative)
            return add_number(to, snap(side == TOP ? b->move_y : side == BOTTOM ? -b->move_y : side == LEFT ? b->move_x : -b->move_x), "px"), 1;
        return is_out(b) ? add_number(to, snap(moved(b, side)), "px"), 1 : 0;
    default:
        return 0;
    }
}

static void write_position(struct position p, float w, float h, int is_there, chars *to) {
    write_size(p.x, w, is_there, to);
    ADD(to) = ' ';
    write_size(p.y, h, is_there, to);
}

static void write_grid_line(struct grid_line l, chars *to) {
    if (l.span)
        add(to, "span ");
    if (l.number || l.span > 1)
        add_number(to, l.span ? l.span : l.number, "");
    else
        add(to, l.name ? word_text(l.name) : "auto");
}

static void write_look(const struct style *s, const struct box *b, word property, chars *to);

static void write_group(const struct style *s, const struct box *b, const word *parts, chars *to) {
    chars values[8] = { 0 };
    int count = 0;
    for (; parts[count] && count < 8; count++)
        write_look(s, b, parts[count], &values[count]);
    #define SAME(a, b) (values[a].count == values[b].count && !memcmp(values[a].items, values[b].items, values[a].count))
    int shown = count;
    const word name = parts[0];
    static const word sides[] = { W_margin_top, W_margin_left, W_padding_top, W_padding_left, W_scroll_margin_top, W_scroll_margin_left, W_scroll_padding_top,
        W_scroll_padding_left, W_top, W_left, W_border_top_width, W_border_left_width, W_border_top_style, W_border_left_style, W_border_top_color,
        W_border_left_color, W_border_top_left_radius, W_overflow_x, W_row_gap, 0 };
    int is_side = 0;
    for (const word *w = sides; *w; w++)
        is_side |= *w == name;
    if (is_side && count == 4)
        shown = !SAME(1, 3) ? 4 : !SAME(0, 2) ? 3 : !SAME(0, 1) ? 2 : 1;
    if (is_side && count == 2)
        shown = SAME(0, 1) ? 1 : 2;
    for (int i = 0; i < count; i++) {
        if (i < shown && i)
            ADD(to) = ' ';
        for (size_t c = 0; i < shown && c < values[i].count; c++)
            ADD(to) = values[i].items[c];
        free(values[i].items);
    }
}

static void write_look(const struct style *s, const struct box *b, word property, chars *to) {
    const struct field *f = style_field(property);
    const void *value = f ? (const char *)s + f->offset : NULL;
    const int is_mask = !strncmp(word_text(property), "mask", 4);
    const struct layers *l = is_mask ? s->mask ? s->mask : &(struct layers){ 0 } : &s->back;
    if (b && write_from_box(b, s, property, to))
        return;
    if (f) {
        const float number = f->kind == WORDS_ONLY || f->kind == LENGTH_ || f->kind == COLOR_ ? 0 : *(const float *)value;
        if (f->kind == WORDS_ONLY)
            add(to, word_text(*(const word *)value));
        else if (f->kind == LENGTH_ && ((struct length *)value)->kind == AUTO && (f->can & CAN_NORMAL))
            add(to, "normal");
        else if ((property == W_min_width || property == W_min_height) && ((struct length *)value)->kind == AUTO && !s->is_flex_item)
            add(to, "0px");
        else if (f->kind == LENGTH_)
            write_length(*(const struct length *)value, to);
        else if (f->kind == COLOR_)
            add_color(to, real_color(*(const uint32_t *)value, s));
        else if (f->kind == NUMBER_)
            add_number(to, number, "");
        else if (property == W_letter_spacing && !number)
            add(to, "normal");
        else
            add_number(to, number, "px");
        return;
    }
    const float w = b ? b->w : 0, h = b ? b->h : 0;
    switch (property) {
    case W_color:
        add_color(to, s->color);
        return;
    case W_display:
        add(to, word_text(s->display));
        return;
    case W_font_size:
        add_number(to, s->font_size, "px");
        return;
    case W_font_weight:
        add_number(to, s->weight, "");
        return;
    case W_font_style:
        add(to, s->italic ? "italic" : "normal");
        return;
    case W_font_stretch:
        add_number(to, s->font_width, "%");
        return;
    case W_font:                 // nothing if it can't say everything about the letters
        if (s->font_width != 100 || s->joins || s->figures || s->feature_count || s->axis_count || s->kerning != W_auto || s->small_caps == W_all_small_caps)
            return;
        add(to, s->italic ? "italic " : "");
        add(to, s->small_caps ? "small-caps " : "");
        if (s->weight != 400)
            add_number(to, s->weight, " ");
        add_number(to, s->font_size, "px");
        if (s->line_height != NOTHING || s->line_factor != NOTHING)
            add(to, " / "), add_number(to, line_height_of(s), "px");
        add(to, " ");
        write_look(s, b, W_font_family, to);
        return;
    case W_font_synthesis:
        add(to, s->fake_weight == W_auto ? "weight" : "");
        add(to, s->fake_style == W_auto ? to->count ? " style" : "style" : "");
        add(to, s->fake_caps == W_auto ? to->count ? " small-caps" : "small-caps" : "");
        add(to, to->count ? "" : "none");
        return;
    case W_font_family:
        for (const word *family = s->families; family && *family; family++) {
            const char *name = word_text(*family);
            add(to, family != s->families ? ", " : "");
            if (css_is_name(name))
                add(to, name);
            else
                add_text(to, name, strlen(name));
        }
        return;
    case W_font_variant: case W_font_variant_ligatures: case W_font_variant_numeric: case W_font_variant_caps: {
        int count = 0;
        const int no_joins = property != W_font_variant_numeric && property != W_font_variant_caps && s->joins == NO_JOINS;
        for (const struct font_variant *v = font_variants; v->name && !no_joins; v++)
            if ((property == W_font_variant || property == v->property) && ((s->joins | s->figures) & 1u << (v - font_variants) || v->name == s->small_caps))
                add(to, count++ ? " " : ""), add(to, word_text(v->name));
        add(to, no_joins ? "none" : count ? "" : "normal");
        return;
    }
    case W_font_feature_settings: case W_font_variation_settings: {
        const int is_feature = property == W_font_feature_settings, count = is_feature ? s->feature_count : s->axis_count;
        for (const struct axis *start = is_feature ? s->features : s->axes, *a = start; a < start + count; a++) {
            const char name[] = { a->name >> 24, a->name >> 16, a->name >> 8, a->name };
            add(to, a > start ? ", " : "");
            add_text(to, name, 4);
            if (!is_feature || a->value != 1)
                add(to, " "), add_number(to, a->value, "");
        }
        add(to, count ? "" : "normal");
        return;
    }
    case W_line_height:
        if (s->line_height == NOTHING && s->line_factor == NOTHING)
            add(to, "normal");
        else
            add_number(to, line_height_of(s), "px");
        return;
    case W_white_space:
        add(to, s->white_space == W_collapse ? s->text_wrap == W_nowrap ? "nowrap" : "normal" : s->white_space == W_preserve ? s->text_wrap == W_nowrap ? "pre" : "pre-wrap"
                : s->white_space == W_preserve_breaks ? "pre-line" : "break-spaces");
        return;
    case W_text_wrap:
        add(to, s->text_wrap == W_nowrap ? "nowrap" : s->balances ? "balance" : "wrap");
        return;
    case W_cursor:
        add(to, s->cursor ? word_text(s->cursor) : "auto");
        return;
    case W_list_style_type:
        if (s->list_type == W_text)
            add_text(to, s->list_mark, s->list_mark_length);
        else
            add(to, word_text(s->list_type));
        return;
    case W_list_style_image:
        write_image(&s->list_image, to);
        return;
    case W_background_image: case W_mask_image:
        for (int i = 0; i < l->image_count; i++)
            add(to, i ? ", " : ""), write_image(&l->images[i], to);
        add(to, l->image_count ? "" : "none");
        return;
    case W_background_position: case W_mask_position:
        for (int i = 0; i < l->position_count; i++)
            add(to, i ? ", " : ""), write_length(l->positions[i].x, to), add(to, " "), write_length(l->positions[i].y, to);
        add(to, l->position_count ? "" : "0% 0%");
        return;
    case W_background_size: case W_mask_size:
        for (int i = 0; i < l->size_count; i++) {
            const struct picture_size *p = &l->sizes[i];
            add(to, i ? ", " : "");
            if (p->fit) {
                add(to, word_text(p->fit));
                continue;
            }
            write_length(p->wide, to);
            if (p->high.kind != AUTO)
                add(to, " "), write_length(p->high, to);
        }
        add(to, l->size_count ? "" : "auto");
        return;
    case W_background_repeat: case W_mask_repeat:
        for (int i = 0; i < l->repeat_count; i++) {
            const struct repeats r = l->repeats[i];
            add(to, i ? ", " : "");
            add(to, r.x == r.y ? word_text(r.x) : r.x == W_repeat && r.y == W_no_repeat ? "repeat-x" : r.x == W_no_repeat && r.y == W_repeat ? "repeat-y" : word_text(r.x));
        }
        add(to, l->repeat_count ? "" : "repeat");
        return;
    case W_clip:
        add(to, s->has_clip ? "rect(" : "auto");
        for (int i = 0; s->has_clip && i < 4; i++)
            add(to, i ? ", " : ""), write_length(s->clip[i], to);
        add(to, s->has_clip ? ")" : "");
        return;
    case W_background_attachment: case W_mask_mode:
        write_words(l->attachments, l->attachment_count, ", ", is_mask ? "match-source" : "scroll", to);
        return;
    case W_background_blend_mode: case W_mask_composite:
        write_words(l->blends, l->blend_count, ", ", is_mask ? "add" : "normal", to);
        return;
    case W_background_clip: case W_mask_clip:
        write_words(l->clips, l->clip_count, ", ", "border-box", to);
        return;
    case W_background_origin: case W_mask_origin:
        write_words(l->origins, l->origin_count, ", ", is_mask ? "border-box" : "padding-box", to);
        return;
    case W_box_shadow: case W_text_shadow:
        write_shadows(property == W_box_shadow ? s->shadow : s->text_shadow, property == W_box_shadow, to);
        return;
    case W_transform: {
        if (!s->turn_count) {
            add(to, "none");
            return;
        }
        struct style own = *s;
        own.own_translate = own.own_rotate = own.own_scale = NULL;
        own.turn_origin = (struct position){ 0 };
        const struct matrix m = turns_of(&own, (struct area){ 0, 0, w, h });
        const float parts[] = { m.a, m.b, m.c, m.d, m.e, m.f };
        add(to, "matrix(");
        for (int i = 0; i < 6; i++)
            add_number(to, roundf(parts[i] * 1e6f) / 1e6f, i < 5 ? ", " : ")");
        return;
    }
    case W_translate: case W_rotate: case W_scale: {
        const struct turn *t = property == W_translate ? s->own_translate : property == W_rotate ? s->own_rotate : s->own_scale;
        if (!t)
            add(to, "none");
        else if (property == W_translate)
            write_length(t->x, to), add(to, " "), write_length(t->y, to);
        else
            add_number(to, property == W_rotate ? t->a * 180 / (float)M_PI : t->a, property == W_rotate ? "deg" : "");
        return;
    }
    case W_transform_origin:
        write_position(s->turn_origin, w, h, b != NULL, to);
        return;
    case W_object_position:
        write_position(s->object_position, 0, 0, 0, to);
        return;
    case W_filter: case W_backdrop_filter: {
        const struct filter *list = property == W_filter ? s->filters : s->backdrops;
        const int count = property == W_filter ? s->filter_count : s->backdrop_count;
        for (int i = 0; i < count; i++) {
            add(to, i ? " " : ""), add(to, word_text(list[i].kind)), add(to, "(");
            if (list[i].kind == W_url)
                add(to, "\""), add_text(to, list[i].address, list[i].length), add(to, "\"");
            else if (list[i].kind == W_drop_shadow)
                write_shadows(list[i].shadow, 0, to);
            else
                add_number(to, list[i].kind == W_hue_rotate ? list[i].amount * 180 / (float)M_PI : list[i].amount, list[i].kind == W_blur ? "px" : list[i].kind == W_hue_rotate ? "deg" : "");
            add(to, ")");
        }
        add(to, count ? "" : "none");
        return;
    }
    case W_contain: {
        int left = s->contain;
        for (const struct contain *way = contain_ways; way->name; way++)
            if (way->apart ? (left & way->apart) == way->apart : !left) {
                add(to, left != s->contain ? " " : ""), add(to, word_text(way->name));
                left &= ~way->apart;
                if (!way->apart)
                    break;
            }
        return;
    }
    case W_container_name: case W_will_change: {
        const int is_change = property == W_will_change;
        const word *names = is_change ? s->will_change : s->container_names;
        int count = 0;
        while (names && names[count])
            count++;
        write_words(names, count, is_change ? ", " : " ", is_change ? "auto" : "none", to);
        return;
    }
    case W_container:
        write_look(s, b, W_container_name, to);
        if (s->container_type != W_normal)
            add(to, " / "), add(to, word_text(s->container_type));
        return;
    case W_contain_intrinsic_width: case W_contain_intrinsic_height:
        write_length(property == W_contain_intrinsic_width ? s->empty_width : s->empty_height, to);
        return;
    case W_vertical_align:
        if (s->vertical_align == W_length)
            write_length(s->vertical, to);
        else
            add(to, word_text(s->vertical_align));
        return;
    case W_text_decoration_line:
        add(to, s->line ? word_text(s->line) : "none");
        return;
    case W_text_decoration:
        add(to, s->line ? word_text(s->line) : "none");
        return;
    case W_z_index:
        if (s->has_z)
            add_number(to, s->z, "");
        else
            add(to, "auto");
        return;
    case W_order:
        add_number(to, s->order, "");
        return;
    case W_content:
        if (s->has_content > 0)
            write_tokens(s->content, W_content, to);
        else
            add(to, s->has_content ? "none" : "normal");
        return;
    case W_border_top_left_radius: case W_border_top_right_radius: case W_border_bottom_right_radius: case W_border_bottom_left_radius: {
        const int corner = property == W_border_top_left_radius ? 0 : property == W_border_top_right_radius ? 1 : property == W_border_bottom_right_radius ? 2 : 3;
        chars two[2] = { 0 };
        write_length(s->radius[2 * corner], &two[0]), write_length(s->radius[2 * corner + 1], &two[1]);
        const int is_same = two[0].count == two[1].count && !memcmp(two[0].items, two[1].items, two[0].count);
        for (int i = 0; i < 2 - is_same; i++) {
            add(to, i ? " " : "");
            for (size_t c = 0; c < two[i].count; c++)
                ADD(to) = two[i].items[c];
        }
        free(two[0].items), free(two[1].items);
        return;
    }
    case W_border_spacing:
        add_number(to, s->spacing[0], "px");
        if (s->spacing[1] != s->spacing[0])
            add(to, " "), add_number(to, s->spacing[1], "px");
        return;
    case W_grid_template_columns: case W_grid_template_rows: case W_grid_auto_columns: case W_grid_auto_rows: {  // shortcut: without the real sizes
        const struct tracks *t = property == W_grid_template_columns ? s->grid_columns : property == W_grid_template_rows ? s->grid_rows
                                 : property == W_grid_auto_columns ? s->auto_columns : s->auto_rows;
        for (int i = 0; t && i < t->count; i++) {
            add(to, i ? " " : "");
            if (t->items[i].share)
                add_number(to, t->items[i].share, "fr");
            else
                write_length(t->items[i].most, to);
        }
        if (!t || !t->count)
            add(to, property == W_grid_template_columns || property == W_grid_template_rows ? "none" : "auto");
        return;
    }
    case W_grid_auto_flow:
        add(to, s->auto_flow ? word_text(s->auto_flow) : "row");
        add(to, s->dense ? " dense" : "");
        return;
    case W_grid_column_start: case W_grid_column_end:
        write_grid_line(s->column[property == W_grid_column_end], to);
        return;
    case W_grid_row_start: case W_grid_row_end:
        write_grid_line(s->row[property == W_grid_row_end], to);
        return;
    case W_column_count:
        if (s->columns)
            add_number(to, s->columns, "");
        else
            add(to, "auto");
        return;
    case W_line_clamp:
        if (s->line_clamp)
            add_number(to, s->line_clamp, "");
        else
            add(to, "none");
        return;
    case W_aspect_ratio:
        if (s->ratio)
            add(to, s->ratio_auto ? "auto " : ""), add_number(to, s->ratio, " / 1");
        else
            add(to, "auto");
        return;
    case W_appearance:
        add(to, word_text(s->appearance));
        return;
    case W_color_scheme:
        add(to, s->dark ? "dark" : "normal");
        return;
    case W_fill: case W_stroke: {
        const struct ink *i = property == W_fill ? &s->fill : &s->stroke;
        if (i->kind == NO_INK)
            add(to, "none");
        else
            add_color(to, i->kind == INK_CURRENT ? s->color : i->color);
        return;
    }
    case W_tab_size:
        add_number(to, fabsf(s->tab_size), s->tab_size < 0 ? "px" : "");
        return;
    case W_transition_property: case W_animation_name: {
        const struct motions *m = property == W_transition_property ? &s->change : &s->act;
        for (int i = 0; i < m->name_count; i++)
            add(to, i ? ", " : ""), add(to, word_text(m->names[i]));
        if (!m->name_count)
            add(to, property == W_transition_property ? "all" : "none");
        return;
    }
    case W_transition_duration:
        write_times(s->change.times, s->change.time_count, "s", "0s", to);
        return;
    case W_transition_delay:
        write_times(s->change.delays, s->change.delay_count, "s", "0s", to);
        return;
    case W_animation_duration:
        write_times(s->act.times, s->act.time_count, "s", "0s", to);
        return;
    case W_animation_delay:
        write_times(s->act.delays, s->act.delay_count, "s", "0s", to);
        return;
    case W_animation_iteration_count:
        write_times(s->act.counts, s->act.counts_count, "", "1", to);
        return;
    case W_caret_color:
        add_color(to, s->caret ? real_color(s->caret, s) : s->color);
        return;
    case W_accent_color:
        if (s->accent)
            add_color(to, real_color(s->accent, s));
        else
            add(to, "auto");
        return;
    case W_marker_start: case W_marker_mid: case W_marker_end: {
        const int i = property == W_marker_start ? 0 : property == W_marker_mid ? 1 : 2;
        const int is_there = s->marks && s->marks->address[i];
        add(to, is_there ? "url(\"" : "none");
        if (is_there)
            add_text(to, s->marks->address[i], s->marks->length[i]), add(to, "\")");
        return;
    }
    // What never happens here, or doesn't matter:
    case W_touch_action: case W_user_select: case W_scrollbar_gutter: case W_scrollbar_width: case W_scrollbar_color:
        add(to, "auto");
        return;
    case W_clip_path: case W_resize: case W_quotes: case W_counter_reset: case W_counter_increment: case W_grid_template_areas:
        add(to, "none");
        return;
    case W_zoom:
        add(to, "1");
        return;
    }
    if (property == W_mask && !s->mask)
        add(to, "none");
    else if (style_parts(property))
        write_group(s, b, style_parts(property), to);
}

FUNCTION(get_look) {             // a part, "" or "::before" and the like, and a property
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    const char *pseudo = JS_ToCString(ctx, argv[1]), *name = JS_ToCString(ctx, argv[2]);
    chars text = { 0 };
    page_settle();
    const struct style *own = n && n->kind == ELEMENT && node_top(n) == now.page.root ? style_hidden(n, 0) : NULL;
    const word which = strstr(pseudo, "before") ? W_before : strstr(pseudo, "after") ? W_after : strstr(pseudo, "marker") ? W_marker : 0;
    const struct style *s = own && which ? style_hidden(n, which) : own;
    const int is_nothing = own && !s;  // no rule is for it. It still has the colors and so on of the part
    if (is_nothing)
        s = style_plain(own);
    if (is_nothing && !strcmp(name, "content")) {
        add(&text, strstr(pseudo, "marker") ? "normal" : "none");
    } else if (s && is_custom(name)) {
        const word w = word_known(name, strlen(name));
        write_tokens(w ? style_variable(s, w) : (struct tokens){ 0 }, W_NONE, &text);
    } else if (s) {
        const word property = word_of(name, strlen(name));
        const char *usual = style_usual(property);
        if (usual)
            add(&text, usual);
        else
            write_look(s, *pseudo ? NULL : n->box, style_name(property), &text);
    }
    JS_FreeCString(ctx, pseudo);
    JS_FreeCString(ctx, name);
    return text_from(ctx, &text);
}

// Nothing moves in this browser. But scripts wait for the end of changes and animations, so they get to know what begins and how long it would take.
static struct { const struct style *before, *after; JSValue part, list; uint32_t count; int i; } change;

static int can_move(word property, const char *value) {  // whether there's something between two values of it
    static const word can[] = { W_visibility, W_color, W_font_size, W_font_weight, W_line_height, W_background_position, W_background_size, W_box_shadow, W_transform, W_translate,
        W_rotate, W_scale, W_transform_origin, W_object_position, W_filter, W_clip_path, W_vertical_align, W_z_index, W_order, W_column_count, W_fill, W_stroke,
        W_border_top_left_radius, W_border_top_right_radius, W_border_bottom_left_radius, W_border_bottom_right_radius, 0 };
    const struct field *f = style_field(property);
    if (f && f->kind != WORDS_ONLY)
        return f->kind != LENGTH_ || is_digit(*value) || *value == '-' || *value == 'c';  // not "auto" or "none"
    for (const word *w = can; *w; w++)
        if (*w == property)
            return 1;
    return 0;
}

static void add_motion(const struct motions *m, int i, word name) {
    JSContext *ctx = scripts;
    const double time = motion_time(m->times, m->time_count, i, 0), delay = motion_time(m->delays, m->delay_count, i, 0);
    const JSValue values[] = { JS_DupValue(ctx, change.part), JS_NewString(ctx, word_text(name)), JS_NewFloat64(ctx, round(time * 1e6) / 1e6),
                               JS_NewFloat64(ctx, round(delay * 1e6) / 1e6), JS_NewFloat64(ctx, motion_time(m->counts, m->counts_count, i, 1)) };
    for (int v = 0; v < 5; v++)
        JS_DefinePropertyValueUint32(ctx, change.list, change.count++, values[v], JS_PROP_C_W_E);
}

static int is_text_color(const struct style *s, word property) {
    const struct field *f = style_field(property);
    return f && f->kind == COLOR_ && *(const uint32_t *)((const char *)s + f->offset) == s->color;
}

static void note_change(word property) {
    const struct motions *m = &change.after->change;
    chars before = { 0 }, after = { 0 };
    for (int later = change.i + 1; later < m->name_count; later++)
        if (style_covers(m->names[later] == W_all ? 0 : m->names[later], property))
            return;
    if (is_text_color(change.before, property) && is_text_color(change.after, property))  // only what it's the color of has changed
        return;
    write_look(change.before, NULL, property, &before);
    write_look(change.after, NULL, property, &after);
    ADD(&before) = ADD(&after) = 0;
    if (strcmp(before.items, after.items) && can_move(property, before.items) && can_move(property, after.items))
        add_motion(m, change.i, property);
    free(before.items);
    free(after.items);
}

static uint64_t known_animations;    // which ones there were the last time

static void looks_changed(const struct looked *seen, size_t count, int has_animations) {
    static const word everything[] = { W_all };
    uint64_t hash = 0;
    change.list = JS_NewArray(scripts);
    change.count = 0;
    for (size_t i = 0; i < count; i++) {
        change.before = seen[i].style, change.after = seen[i].node->style;
        const struct motions *m = change.after ? &change.after->change : NULL;
        if (!m || !m->time_count || change.before->display == W_none || change.after->display == W_none)
            continue;
        const word *names = m->name_count ? m->names : everything;
        change.part = JS_UNDEFINED;
        for (change.i = 0; change.i < max2(m->name_count, 1); change.i++) {
            const float time = motion_time(m->times, m->time_count, change.i, 0);
            if (names[change.i] == W_none || time + motion_time(m->delays, m->delay_count, change.i, 0) <= 0)
                continue;
            if (JS_IsUndefined(change.part))
                change.part = object_of(scripts, seen[i].node);
            style_compare(change.before, change.after, names[change.i] == W_all ? 0 : names[change.i], note_change);
        }
        JS_FreeValue(scripts, change.part);
    }
    const JSValue changes = change.count ? change.list : (JS_FreeValue(scripts, change.list), JS_UNDEFINED);
    for (const struct node *n = has_animations ? now.page.root : NULL; n; n = node_next(n, NULL))
        for (int i = 0; n->style && n->style->display != W_none && i < n->style->act.name_count; i++)
            hash = (hash ^ (uintptr_t)n ^ (uint64_t)n->style->act.names[i] << 40) * 0x9e3779b97f4a7c15, hash ^= hash >> 32;
    JSValue acts = JS_UNDEFINED;
    if (hash != known_animations) {
        known_animations = hash;
        acts = change.list = JS_NewArray(scripts);
        change.count = 0;
        for (struct node *n = has_animations ? now.page.root : NULL; n; n = node_next(n, NULL))
            if (n->style && n->style->display != W_none && n->style->act.name_count) {
                change.part = object_of(scripts, n);
                for (int i = 0; i < n->style->act.name_count; i++)
                    if (n->style->act.names[i] != W_none && css_frames(n, n->style->act.names[i]))
                        add_motion(&n->style->act, i, n->style->act.names[i]);
                JS_FreeValue(scripts, change.part);
            }
    }
    if (JS_IsUndefined(changes) && JS_IsUndefined(acts))
        return;
    script_tell(HOOK_motion, 2, (JSValue[]){ changes, acts });
}

void looks_watch(int is_on) {
    known_animations = 0;
    style_watcher = is_on ? looks_changed : NULL;
}

static void add_parts(JSContext *ctx, JSValue list, uint32_t *count, word property) {
    const word *parts = style_parts(property);
    if (!parts)
        JS_DefinePropertyValueUint32(ctx, list, (*count)++, JS_NewString(ctx, word_text(property)), JS_PROP_C_W_E);
    for (; parts && *parts; parts++)
        add_parts(ctx, list, count, *parts);
}

FUNCTION(get_parts) {            // of a property like margin. Of all others, only its real name, or nothing if the browser doesn't know it
    (void)this, (void)argc;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (!name)
        return JS_EXCEPTION;
    const word wanted = word_of(name, strlen(name)), property = style_usual(wanted) || wanted == W_all ? wanted : style_name(wanted);
    uint32_t count = 0;
    JS_FreeCString(ctx, name);
    if (!property)
        return JS_UNDEFINED;
    const JSValue list = JS_NewArray(ctx);
    add_parts(ctx, list, &count, property);
    return list;
}

FUNCTION(get_part_value) {       // what "border: 1px solid" says about border-top-width, for example
    (void)this, (void)argc;
    size_t length;
    const char *group = JS_ToCString(ctx, argv[0]), *part = JS_ToCString(ctx, argv[2]), *text = JS_ToCStringLen(ctx, &length, argv[1]);
    chars value = { 0 };
    if (group && part && text)
        FOR_A_MOMENT(text, length, {
            struct style style;
            if (style_try(word_of(group, strlen(group)), css_tokens(now_read, length), &style))
                write_look(&style, NULL, word_of(part, strlen(part)), &value);
        });
    JS_FreeCString(ctx, group);
    JS_FreeCString(ctx, part);
    JS_FreeCString(ctx, text);
    return text_from(ctx, &value);
}

FUNCTION(fits_screen) {          // whether this media query is true
    (void)this, (void)argc;
    size_t length;
    int is_true = 0;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (text)
        FOR_A_MOMENT(text, length, is_true = css_media(css_tokens(now_read, length)););
    JS_FreeCString(ctx, text);
    return JS_NewBool(ctx, is_true);
}

FUNCTION(is_supported) {         // whether this condition, like for @supports, is true
    (void)this, (void)argc;
    size_t length;
    int is_true = 0;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (text)
        FOR_A_MOMENT(text, length, is_true = css_can(css_tokens(now_read, length)) || css_supports(css_tokens(now_read, length)););
    JS_FreeCString(ctx, text);
    return JS_NewBool(ctx, is_true);
}

FUNCTION(get_properties) {       // the names of all that this browser knows
    (void)this, (void)argc, (void)argv;
    const JSValue list = JS_NewArray(ctx);
    uint32_t count = 0;
    char old[100];
    for (word w = 1; w < WORD_COUNT; w++) {
        if (!style_knows(w))
            continue;
        JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewString(ctx, word_text(w)), JS_PROP_C_W_E);
        const int length = snprintf(old, sizeof old, "-webkit-%s", word_text(w));
        if (style_name(word_of(old, length)) != W_NONE && word_of(old, length) >= WORD_COUNT)
            JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewStringLen(ctx, old, length), JS_PROP_C_W_E);
    }
    for (const struct unused *u = style_unused; u->names; u++)
        for (const char *at = u->names; *at; at += strcspn(at, " "), at += *at == ' ')
            JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewStringLen(ctx, at, strcspn(at, " ")), JS_PROP_C_W_E);
    return list;
}

// Style sheets. Scripts get their texts, and take care of what they change in there themselves.
static int is_foreign(const char *address) {  // from another website, so what's in it is none of this page's business
    const char *path = path_in(address), *here = path_in(now.address);
    return path - address != here - now.address || strncasecmp(address, now.address, path - address);
}

FUNCTION(get_sheet) {            // of a <style> or a <link>: [text, address or null, whether it's from another website]. Nothing if there's none yet
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    if (!n || (node_is(n, W_link) && (!page_sheet(n) || page_sheet(n)->state != HERE)))
        return JS_UNDEFINED;
    const JSValue result = JS_NewArray(ctx);
    if (node_is(n, W_link)) {
        const struct file *f = page_sheet(n);
        const int foreign = !same(f->address, 5, "data:") && is_foreign(f->address);
        JS_DefinePropertyValueUint32(ctx, result, 0, new_text(ctx, foreign ? "" : (const char *)f->data, foreign ? 0 : f->size), JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, result, 1, JS_NewString(ctx, f->address), JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, result, 2, JS_NewBool(ctx, foreign), JS_PROP_C_W_E);
        return result;
    }
    const size_t length = node_text_length(n);
    char *text = heap_take(length + 1);
    node_text(n, text, length + 1);
    JS_DefinePropertyValueUint32(ctx, result, 0, new_text(ctx, text, length), JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(ctx, result, 1, JS_NULL, JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(ctx, result, 2, JS_FALSE, JS_PROP_C_W_E);
    heap_give_back(text, length + 1);
    return result;
}

FUNCTION(change_sheet) {         // of a <style> or a <link>, or one that only a document or an inside has. null if more of them can have it
    (void)ctx, (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    if (n)
        n->state |= n->kind == ELEMENT ? OWN_RULES : HAS_SHEETS;
    if (!n)
        news |= STYLES_TOO;
    else if (node_top(n) == now.page.root)
        change_rules(node_root(n));
    return JS_UNDEFINED;
}

static size_t skip(const char *text, size_t at, size_t length) {  // a letter, or all of a string, a comment or a pair of brackets
    const char c = text[at++];
    if (c == '\\')
        return at < length ? at + 1 : length;
    if (c == '"' || c == '\'') {
        while (at < length && text[at] != c && text[at] != '\n')
            at += text[at] == '\\' ? 2 : 1;
        return at < length ? at + 1 : length;
    }
    if (c == '/' && at < length && text[at] == '*') {
        for (at++; at + 1 < length && !(text[at] == '*' && text[at + 1] == '/'); at++)
            ;
        return at + 1 < length ? at + 2 : length;
    }
    if (c == '(' || c == '[' || c == '{') {      // shortcut: any closing one ends it, count each kind alone if a page has a stray one
        while (at < length && !strchr(")]}", text[at]))
            at = skip(text, at, length);
        return at < length ? at + 1 : length;
    }
    return at;
}

static JSValue clean_text(JSContext *ctx, const char *text, size_t length, int is_selector) {  // without comments, and with one blank instead of many
    chars clean = { 0 };
    for (size_t i = 0, next; i < length; i = next) {
        next = skip(text, i, length);
        const int is_comment = text[i] == '/' && next > i + 1, is_gap = is_comment || is_blank(text[i]);
        if (is_gap && clean.count && clean.items[clean.count - 1] != ' ')
            ADD(&clean) = ' ';
        const int is_joint = is_selector && next == i + 1 && strchr(",>+~", text[i]);
        if (is_joint && clean.count && (clean.items[clean.count - 1] == ' ') == (text[i] == ','))
            clean.count += text[i] == ',' ? -1 : (ADD(&clean) = ' ', 0);
        for (size_t k = i; !is_gap && k < next; k++)
            ADD(&clean) = text[k];
        if (is_joint)
            ADD(&clean) = ' ';
    }
    clean.count -= clean.count && clean.items[clean.count - 1] == ' ';
    return text_from(ctx, &clean);
}

// native.rules(text, isInFrames): [selector or @name and the rest, what's inside or nothing, the next one, ...]
FUNCTION(split_rules) {
    (void)this, (void)argc;
    size_t length;
    uint32_t count = 0;
    const int has_selectors = !JS_ToBool(ctx, argv[1]);
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!text)
        return JS_EXCEPTION;
    const JSValue list = JS_NewArray(ctx);
    struct chunk *memory = chunk_new(length), *before = read_into(memory);
    for (size_t at = 0; at < length;) {
        if (is_blank(text[at]) || text[at] == ';' || text[at] == '}' || (text[at] == '/' && at + 1 < length && text[at + 1] == '*')) {
            at = skip(text, at, length);
            continue;
        }
        const size_t from = at;
        while (at < length && text[at] != '{' && text[at] != ';')
            at = skip(text, at, length);
        const size_t end = at < length ? skip(text, at, length) : length;
        const int has_body = at < length && text[at] == '{', is_closed = has_body && end > at + 1 && text[end - 1] == '}', is_selector = has_selectors && text[from] != '@';
        int selectors;
        if (!is_selector || (has_body && css_selectors(css_tokens(text + from, at - from), &selectors))) {
            JS_DefinePropertyValueUint32(ctx, list, count++, clean_text(ctx, text + from, at - from, is_selector), JS_PROP_C_W_E);
            JS_DefinePropertyValueUint32(ctx, list, count++, has_body ? new_text(ctx, text + at + 1, end - at - 1 - is_closed) : JS_UNDEFINED, JS_PROP_C_W_E);
        }
        at = end;
    }
    read_into(before);
    chunk_drop(memory);
    JS_FreeCString(ctx, text);
    return list;
}

// native.hide(part, name, text or null): an attribute that only styles see, see dom.h
FUNCTION(hide_attribute) {
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    size_t length = 0;
    const char *name = JS_ToCString(ctx, argv[1]), *text = JS_IsNull(argv[2]) ? NULL : JS_ToCStringLen(ctx, &length, argv[2]);
    if (n && name && is_hidden_attribute(word_of(name, strlen(name)))) {
        node_set(n, word_of(name, strlen(name)), text, length);
        style_attributes_changed(n);
        change_name(n, word_of(name, strlen(name)) == W_MOVED ? ITSELF : css_uses(ATTRIBUTE, word_of(name, strlen(name))));
    }
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

const struct functions look_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("cleanStyle", 2, clean_value), JS_CFUNC_DEF("declarations", 1, read_declarations), JS_CFUNC_DEF("look", 3, get_look),
              JS_CFUNC_DEF("styleParts", 1, get_parts), JS_CFUNC_DEF("partValue", 3, get_part_value), JS_CFUNC_DEF("fitsScreen", 1, fits_screen),
              JS_CFUNC_DEF("supports", 1, is_supported), JS_CFUNC_DEF("properties", 0, get_properties), JS_CFUNC_DEF("sheet", 1, get_sheet),
              JS_CFUNC_DEF("sheetChanged", 1, change_sheet), JS_CFUNC_DEF("rules", 2, split_rules), JS_CFUNC_DEF("hide", 3, hide_attribute)),
    { 0 }
};
