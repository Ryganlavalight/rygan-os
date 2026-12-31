// Reads values in style sheets: sizes, colors, places and pictures.
#include "style.h"

int read_mark(struct tokens *t, char mark) {
    if (t->at >= t->end || t->at->kind != MARK || t->at->name != (uint8_t)mark)
        return 0;
    t->at++;
    return 1;
}

int read_word(struct tokens *t, const word *choices, word *found) {
    if (t->at >= t->end || t->at->kind != NAME)
        return 0;
    for (; *choices; choices++)
        if (*choices == t->at->name) {
            *found = *choices;
            t->at++;
            return 1;
        }
    return 0;
}

static int is_function(const struct tokens *t, word name) {
    return t->at < t->end && t->at->kind == FUNCTION && t->at->name == name;
}

static struct tokens enter(struct tokens *t) {  // what's in a function. `t` goes on behind it
    const struct token *start = t->at + 1, *stop = start + t->at->length;
    stop = stop < t->end ? stop : t->end;
    t->at = stop < t->end ? stop + 1 : t->end;
    return (struct tokens){ start < stop ? start : stop, stop };
}

// How many dots a unit has, or NOTHING if it's not a unit for sizes.
static float unit_of(word unit, const struct context *c) {
    const struct style *s = c->style && c->style->fonts ? c->style : NULL;
    const struct font *f = s ? s->fonts->first : NULL;
    if (s && (unit == W_ex || unit == W_ch || unit == W_ic || unit == W_cap || unit == W_lh))
        ((struct fonts *)s->fonts)->is_measured = 1;
    switch (unit) {
    case W_px:
        return 1;
    case W_em:
        return c->style ? c->style->font_size : 16;
    case W_rem:
        return root_font_size;
    case W_ex:
        return s ? s->font_size * f->x_height / f->units : 8;
    case W_ch: case W_ic:
        return s ? s->font_size * font_advance(f, font_glyph(f, '0')) : 8;
    case W_cap:
        return s ? s->font_size * f->cap_height / f->units : 12;
    case W_lh:
        return s ? line_height_of(s) : 18;
    case W_rlh:
        return root_font_size * 1.2f;
    case W_vw: case W_svw: case W_lvw: case W_dvw: case W_vi:
        return screen.wide / 100;
    case W_vh: case W_svh: case W_lvh: case W_dvh: case W_vb:
        return screen.high / 100;
    case W_cqw: case W_cqi:
        return style_room(0) / 100;
    case W_cqh: case W_cqb:
        return style_room(1) / 100;
    case W_cqmin:
        return min2(style_room(0), style_room(1)) / 100;
    case W_cqmax:
        return max2(style_room(0), style_room(1)) / 100;
    case W_vmin:
        return min2(screen.wide, screen.high) / 100;
    case W_vmax:
        return max2(screen.wide, screen.high) / 100;
    case W_cm:
        return 96 / 2.54f;
    case W_mm:
        return 96 / 25.4f;
    case W_q:
        return 96 / 101.6f;
    case W_in:
        return 96;
    case W_pt:
        return 96 / 72.0f;
    case W_pc:
        return 16;
    default:
        return NOTHING;
    }
}

static float angle_of(word unit) {
    return unit == W_deg ? (float)M_PI / 180 : unit == W_rad ? 1 : unit == W_turn ? 2 * (float)M_PI : unit == W_grad ? (float)M_PI / 200 : NOTHING;
}

// calc(). Most of them come down to a fixed size and a percentage. Only min(), max() and so on may have to wait until it's
// known how big the percentage is.
struct sum {
    enum { JUST_NUMBER, SIZE_, PLUS, TIMES, LEAST, MOST, BETWEEN, ROUND_ } kind;
    float number, part;
    int no_gap;                  // like in struct length
    const struct sum *items[4];
    const struct sum *next;      // more of them
};

#define MOST_DOTS 33554432.0f  // for "infinity". Bigger numbers wouldn't be exact
static const struct sum *new_sum(struct sum sum) { return style_keep(&sum, sizeof sum); }

static float worth(const struct sum *s, float whole) {
    float a, b;
    switch (s->kind) {
    case JUST_NUMBER:
        return s->number;
    case SIZE_:
        return s->number + (s->part ? s->part * whole : 0);
    case PLUS:
        return worth(s->items[0], whole) + worth(s->items[1], whole) * s->number;
    case TIMES:
        return worth(s->items[0], whole) * s->number;
    case LEAST: case MOST:
        a = worth(s->items[0], whole);
        for (const struct sum *n = s->items[1]; n; n = n->next) {
            b = worth(n->items[0], whole);
            a = s->kind == LEAST ? min2(a, b) : max2(a, b);
        }
        return a;
    case BETWEEN:
        a = worth(s->items[1], whole);
        if (s->items[2])
            a = min2(a, worth(s->items[2], whole));
        return s->items[0] ? max2(a, worth(s->items[0], whole)) : a;
    default:
        a = worth(s->items[0], whole), b = worth(s->items[1], whole);
        return b ? floorf(a / b + s->number) * b : a;
    }
}

static int has_part(const struct sum *s) {
    if (!s)
        return 0;
    if (s->kind == SIZE_)
        return s->part != 0;
    if (s->kind == LEAST || s->kind == MOST)
        for (const struct sum *n = s->items[1]; n; n = n->next)
            if (has_part(n->items[0]))
                return 1;
    return has_part(s->items[0]) || (s->kind != LEAST && s->kind != MOST && (has_part(s->items[1]) || has_part(s->items[2])));
}

static int is_size(const struct sum *s) {  // or else it's a plain number
    return s->kind == SIZE_ || (s->kind != JUST_NUMBER && ((s->items[0] && is_size(s->items[0])) || (s->kind == BETWEEN && is_size(s->items[1]))));
}

static const struct sum *simpler(struct sum s) {
    const struct sum *kept = new_sum(s);
    if (has_part(kept))
        return kept;
    return new_sum((struct sum){ .kind = is_size(kept) ? SIZE_ : JUST_NUMBER, .number = worth(kept, 0) });
}

static const struct sum *read_sum(struct tokens *t, const struct context *c);

static const struct sum *read_function(struct tokens *t, const struct context *c) {
    const word name = t->at->name;
    struct tokens in = enter(t);
    const struct sum *first = read_sum(&in, c), *second = NULL, *third = NULL;
    switch (name) {
    case W_calc: case W__webkit_calc:
        return in.at >= in.end ? first : NULL;
    case W_min: case W_max: {
        struct sum all = { .kind = name == W_min ? LEAST : MOST, .items = { first } };
        const struct sum *list = NULL;
        while (first && read_mark(&in, ',')) {
            const struct sum *more = read_sum(&in, c);
            if (!more)
                return NULL;
            list = new_sum((struct sum){ .kind = TIMES, .number = 1, .items = { more }, .next = list });
        }
        all.items[1] = list;
        return first && in.at >= in.end ? simpler(all) : NULL;
    }
    case W_clamp:
        if (!first && in.at < in.end && in.at->kind == NAME && in.at->name == W_none)
            in.at++;
        else if (!first)
            return NULL;
        if (!read_mark(&in, ',') || !(second = read_sum(&in, c)) || !read_mark(&in, ','))
            return NULL;
        third = read_sum(&in, c);
        return simpler((struct sum){ .kind = BETWEEN, .items = { first, second, third } });
    case W_round: case W_mod: case W_rem: {
        float add = 0.5f;
        if (!first && in.at < in.end && in.at->kind == NAME) {
            add = in.at->name == W_up ? 0.9999f : in.at->name == W_nearest ? 0.5f : 0;
            in.at++;
            if (!read_mark(&in, ',') || !(first = read_sum(&in, c)))
                return NULL;
        }
        second = read_mark(&in, ',') ? read_sum(&in, c) : new_sum((struct sum){ .kind = JUST_NUMBER, .number = 1 });
        if (!first || !second)
            return NULL;
        if (name == W_round)
            return simpler((struct sum){ .kind = ROUND_, .number = add, .items = { first, second } });
        return new_sum((struct sum){ .kind = is_size(first) ? SIZE_ : JUST_NUMBER, .number = fmodf(worth(first, 0), worth(second, 0)) });
    }
    case W_env:  // how much of the window's edges is covered by a phone's camera and so on: nothing
        if (in.at < in.end && in.at->kind == NAME && !strncmp(word_text(in.at->name), "safe-area", 9))
            return new_sum((struct sum){ .kind = SIZE_ });
        while (in.at < in.end && !(in.at->kind == MARK && in.at->name == ','))
            in.at++;
        first = read_mark(&in, ',') ? read_sum(&in, c) : NULL;
        return first ? first : new_sum((struct sum){ .kind = SIZE_ });
    case W_abs: case W_sign: case W_sqrt: case W_sin: case W_cos: case W_pow: case W_hypot: {
        if (!first)
            return NULL;
        const float a = worth(first, 0), b = read_mark(&in, ',') && (second = read_sum(&in, c)) ? worth(second, 0) : 0;
        const float result = name == W_abs ? fabsf(a) : name == W_sign ? (a > 0) - (a < 0) : name == W_sqrt ? sqrtf(a) : name == W_sin ? sinf(a)
                             : name == W_cos ? cosf(a) : name == W_pow ? powf(a, b) : hypotf(a, b);
        const int size = is_size(first) && (name == W_abs || name == W_hypot);
        return new_sum((struct sum){ .kind = size ? SIZE_ : JUST_NUMBER, .number = isfinite(result) ? result : 0 });
    }
    default:
        return NULL;
    }
}

static const struct sum *read_item(struct tokens *t, const struct context *c) {
    if (t->at >= t->end)
        return NULL;
    const struct token *a = t->at;
    if (a->kind == FUNCTION)
        return read_function(t, c);
    if (a->kind == OPEN_ && a->name == '(') {
        struct tokens in = enter(t);
        const struct sum *s = read_sum(&in, c);
        return in.at >= in.end ? s : NULL;
    }
    t->at++;
    if (a->kind == NUMBER)
        return new_sum((struct sum){ .kind = JUST_NUMBER, .number = a->number });
    if (a->kind == PERCENT)
        return new_sum((struct sum){ .kind = SIZE_, .part = a->number ? a->number / 100 : NO_PART });
    if (a->kind == SIZED) {
        const float unit = unit_of(a->name, c), angle = angle_of(a->name);
        if (unit != NOTHING)
            return new_sum((struct sum){ .kind = SIZE_, .number = a->number * unit });
        if (angle != NOTHING)
            return new_sum((struct sum){ .kind = JUST_NUMBER, .number = a->number * angle });
        if (a->name == W_s || a->name == W_ms)
            return new_sum((struct sum){ .kind = JUST_NUMBER, .number = a->number });
    }
    if (a->kind == NAME && (a->name == W_infinity || a->name == W_pi || a->name == W_e || a->name == W__infinity))
        return new_sum((struct sum){ .kind = JUST_NUMBER, .number = a->name == W_pi ? (float)M_PI : a->name == W_e ? (float)M_E : a->name == W_infinity ? MOST_DOTS : -MOST_DOTS });
    t->at--;
    return NULL;
}

static const struct sum *times(const struct sum *s, float number) {
    if (s->kind == JUST_NUMBER || s->kind == SIZE_)
        return new_sum((struct sum){ .kind = s->kind, .number = s->number * number, .part = s->part * number });
    return new_sum((struct sum){ .kind = TIMES, .number = number, .items = { s } });
}

static const struct sum *read_product(struct tokens *t, const struct context *c) {
    const struct sum *a = read_item(t, c);
    while (a && t->at < t->end && t->at->kind == MARK && (t->at->name == '*' || t->at->name == '/')) {
        const int by = t->at++->name == '/';
        const struct sum *b = read_item(t, c);
        if (!b)
            return NULL;
        if (by) {
            const float d = worth(b, 0);
            a = is_size(b) && is_size(a) ? new_sum((struct sum){ .kind = JUST_NUMBER, .number = d ? worth(a, 0) / d : 0 }) : times(a, d ? 1 / d : 0);
        } else {
            a = is_size(b) ? times(b, worth(a, 0)) : times(a, worth(b, 0));
        }
    }
    return a;
}

static const struct sum *read_sum(struct tokens *t, const struct context *c) {
    static int FLEETING depth;
    if (depth > 30)
        return NULL;
    depth++;
    const struct sum *a = read_product(t, c);
    while (a && t->at < t->end && t->at->kind == MARK && (t->at->name == '+' || t->at->name == '-')) {
        const float sign = t->at++->name == '-' ? -1 : 1;
        const struct sum *b = read_product(t, c);
        if (!b)
            a = NULL;
        else if (is_size(a) != is_size(b))
            a = NULL;
        else if ((a->kind == JUST_NUMBER || a->kind == SIZE_) && (b->kind == JUST_NUMBER || b->kind == SIZE_))
            a = new_sum((struct sum){ .kind = a->kind == SIZE_ || b->kind == SIZE_ ? SIZE_ : JUST_NUMBER, .number = a->number + sign * b->number,
                                      .part = a->part + sign * b->part });
        else
            a = simpler((struct sum){ .kind = PLUS, .number = sign, .items = { a, b } });
    }
    depth--;
    return a;
}

static int is_math(const struct token *a) {
    if (a->kind != FUNCTION)
        return 0;
    switch (a->name) {
    case W_calc: case W_min: case W_max: case W_clamp: case W_env: case W_round: case W_abs: case W_mod: case W_rem: case W_sign:
    case W_sqrt: case W_pow: case W_hypot: case W_sin: case W_cos: case W__webkit_calc:
        return 1;
    default:
        return 0;
    }
}

float length_of(struct length l, float whole) {
    if (l.kind == FIXED)
        return l.part ? whole == NOTHING ? NOTHING : l.px + l.part * whole : l.px;
    if (l.kind == SUM)
        return whole == NOTHING && has_part(l.sum) ? NOTHING : worth(l.sum, whole == NOTHING ? 0 : whole);
    return NOTHING;
}

// Adds up what a sum is made of. Returns 0 if there's more in it, like min().
static int add_parts(const struct sum *s, float by, float *px, float *part) {
    if (s->kind == SIZE_) {
        *px += by * s->number, *part += by * s->part;
        return 1;
    }
    if (s->kind == PLUS)
        return add_parts(s->items[0], by, px, part) && add_parts(s->items[1], by * s->number, px, part);
    return s->kind == TIMES && add_parts(s->items[0], by * s->number, px, part);
}

int length_parts(struct length l, float *px, float *part) {
    *px = l.px, *part = l.part;
    if (l.kind != SUM)
        return l.kind == FIXED;
    *px = *part = 0;
    return add_parts(l.sum, 1, px, part);
}

int length_has_part(struct length l) {
    return (l.kind == FIXED && l.part != 0) || (l.kind == SUM && has_part(l.sum));
}

int read_length(struct tokens *t, const struct context *c, int can, struct length *length) {
    if (t->at >= t->end)
        return 0;
    const struct token *a = t->at;
    struct length l = { 0 };
    if (a->kind == SIZED) {
        const float unit = unit_of(a->name, c);
        if (unit == NOTHING)
            return 0;
        l.px = a->number * unit;
        t->at++;
    } else if (a->kind == NUMBER) {
        if (a->number != 0 && !c->plain_numbers)
            return 0;
        l.px = a->number;
        t->at++;
    } else if (a->kind == PERCENT) {
        if (can & ONLY_FIXED)
            return 0;
        l.part = a->number ? a->number / 100 : NO_PART;
        t->at++;
    } else if (is_math(a)) {
        const struct sum *s = read_function(t, c);
        if (!s || (!is_size(s) && !c->plain_numbers && s->number != 0) || ((can & ONLY_FIXED) && has_part(s))) {
            t->at = a;
            return 0;
        }
        if (s->kind == SIZE_ || s->kind == JUST_NUMBER)
            l = (struct length){ .px = s->number, .part = s->part };
        else
            l = (struct length){ .kind = SUM, .sum = s };
        if ((can & NOT_NEGATIVE) && l.kind == FIXED && !l.part)
            l.px = max2(l.px, 0);
        *length = l;
        return 1;
    } else if (a->kind == NAME) {
        switch (a->name) {
        case W_auto:
            l.kind = AUTO;
            if (!(can & CAN_AUTO))
                return 0;
            break;
        case W_none:
            l.kind = NONE;
            if (!(can & CAN_NONE))
                return 0;
            break;
        case W_normal:
            if (!(can & CAN_NORMAL))
                return 0;
            l.kind = AUTO;
            break;
        case W_min_content: case W__webkit_min_content: case W__moz_min_content:
            l.kind = MIN_CONTENT;
            break;
        case W_max_content: case W__webkit_max_content: case W__moz_max_content:
            l.kind = MAX_CONTENT;
            break;
        case W_fit_content: case W__webkit_fit_content: case W__moz_fit_content:
            l.kind = FIT_CONTENT;
            break;
        case W_stretch: case W__webkit_fill_available: case W__moz_available:
            l.kind = STRETCH;
            break;
        default:
            return 0;
        }
        if (l.kind >= MIN_CONTENT && !(can & CAN_CONTENT))
            return 0;
        t->at++;
    } else if (a->kind == FUNCTION && a->name == W_fit_content && (can & CAN_CONTENT)) {
        struct tokens in = enter(t);
        if (!read_length(&in, c, NOT_NEGATIVE, &l)) {
            t->at = a;
            return 0;
        }
        l.kind = FIT_CONTENT;
        *length = l;
        return 1;
    } else {
        return 0;
    }
    if ((can & NOT_NEGATIVE) && l.kind == FIXED && (l.px < 0 || l.part < 0)) {
        t->at = a;
        return 0;
    }
    *length = l;
    return 1;
}

// Without a style it's for a question about the window. There, even "rem" isn't what the page made of it.
float css_dots(struct tokens t, const struct style *style) {
    float px;
    const float root = root_font_size;
    root_font_size = style ? root : 16;
    const int good = read_px(&t, &(struct context){ .style = style }, &px) && t.at == t.end;
    root_font_size = root;
    return good ? px : NOTHING;
}

int read_px(struct tokens *t, const struct context *c, float *px) {
    struct length l;
    if (!read_length(t, c, ONLY_FIXED, &l))
        return 0;
    *px = l.px;
    return 1;
}

int read_number(struct tokens *t, const struct context *c, float *number) {
    if (t->at >= t->end)
        return 0;
    if (t->at->kind == NUMBER) {
        *number = t->at++->number;
        return 1;
    }
    if (!is_math(t->at))
        return 0;
    const struct token *start = t->at;
    const struct sum *s = read_function(t, c);
    if (!s || s->kind != JUST_NUMBER) {
        t->at = start;
        return 0;
    }
    *number = s->number;
    return 1;
}

int read_angle(struct tokens *t, const struct context *c, float *angle) {
    if (t->at >= t->end)
        return 0;
    if (t->at->kind == SIZED && angle_of(t->at->name) != NOTHING) {
        *angle = t->at->number * angle_of(t->at->name);
        t->at++;
        return 1;
    }
    if (t->at->kind == NUMBER && (!t->at->number || c->plain_numbers)) {
        *angle = t->at++->number * (float)M_PI / 180;
        return 1;
    }
    return read_number(t, c, angle);
}

// Colors
static const char color_names[] =
    "aliceblue f0f8ff antiquewhite faebd7 aqua 00ffff aquamarine 7fffd4 azure f0ffff beige f5f5dc bisque ffe4c4 black 000000 "
    "blanchedalmond ffebcd blue 0000ff blueviolet 8a2be2 brown a52a2a burlywood deb887 cadetblue 5f9ea0 chartreuse 7fff00 "
    "chocolate d2691e coral ff7f50 cornflowerblue 6495ed cornsilk fff8dc crimson dc143c cyan 00ffff darkblue 00008b "
    "darkcyan 008b8b darkgoldenrod b8860b darkgray a9a9a9 darkgreen 006400 darkgrey a9a9a9 darkkhaki bdb76b darkmagenta 8b008b "
    "darkolivegreen 556b2f darkorange ff8c00 darkorchid 9932cc darkred 8b0000 darksalmon e9967a darkseagreen 8fbc8f "
    "darkslateblue 483d8b darkslategray 2f4f4f darkslategrey 2f4f4f darkturquoise 00ced1 darkviolet 9400d3 deeppink ff1493 "
    "deepskyblue 00bfff dimgray 696969 dimgrey 696969 dodgerblue 1e90ff firebrick b22222 floralwhite fffaf0 forestgreen 228b22 "
    "fuchsia ff00ff gainsboro dcdcdc ghostwhite f8f8ff gold ffd700 goldenrod daa520 gray 808080 green 008000 greenyellow adff2f "
    "grey 808080 honeydew f0fff0 hotpink ff69b4 indianred cd5c5c indigo 4b0082 ivory fffff0 khaki f0e68c lavender e6e6fa "
    "lavenderblush fff0f5 lawngreen 7cfc00 lemonchiffon fffacd lightblue add8e6 lightcoral f08080 lightcyan e0ffff "
    "lightgoldenrodyellow fafad2 lightgray d3d3d3 lightgreen 90ee90 lightgrey d3d3d3 lightpink ffb6c1 lightsalmon ffa07a "
    "lightseagreen 20b2aa lightskyblue 87cefa lightslategray 778899 lightslategrey 778899 lightsteelblue b0c4de lightyellow ffffe0 "
    "lime 00ff00 limegreen 32cd32 linen faf0e6 magenta ff00ff maroon 800000 mediumaquamarine 66cdaa mediumblue 0000cd "
    "mediumorchid ba55d3 mediumpurple 9370db mediumseagreen 3cb371 mediumslateblue 7b68ee mediumspringgreen 00fa9a "
    "mediumturquoise 48d1cc mediumvioletred c71585 midnightblue 191970 mintcream f5fffa mistyrose ffe4e1 moccasin ffe4b5 "
    "navajowhite ffdead navy 000080 oldlace fdf5e6 olive 808000 olivedrab 6b8e23 orange ffa500 orangered ff4500 orchid da70d6 "
    "palegoldenrod eee8aa palegreen 98fb98 paleturquoise afeeee palevioletred db7093 papayawhip ffefd5 peachpuff ffdab9 peru cd853f "
    "pink ffc0cb plum dda0dd powderblue b0e0e6 purple 800080 rebeccapurple 663399 red ff0000 rosybrown bc8f8f royalblue 4169e1 "
    "saddlebrown 8b4513 salmon fa8072 sandybrown f4a460 seagreen 2e8b57 seashell fff5ee sienna a0522d silver c0c0c0 skyblue 87ceeb "
    "slateblue 6a5acd slategray 708090 slategrey 708090 snow fffafa springgreen 00ff7f steelblue 4682b4 tan d2b48c teal 008080 "
    "thistle d8bfd8 tomato ff6347 turquoise 40e0d0 violet ee82ee wheat f5deb3 white ffffff whitesmoke f5f5f5 yellow ffff00 "
    "yellowgreen 9acd32 ";
static struct { word name; uint32_t color; } colors[160];
static int color_count;
static word first_color;         // the lowest one. A page can have used some of these words before

void colors_start(void) {
    color_count = 0;
    first_color = 0xffffffff;
    for (const char *at = color_names; *at; at += 7) {
        const char *end = strchr(at, ' ');
        const word name = colors[color_count].name = word_of(at, end - at);
        first_color = name < first_color ? name : first_color;
        at = end + 1;
        colors[color_count++].color = 0xff000000 | strtoul(at, NULL, 16);
    }
}

static int color_of(word name, const struct context *c, uint32_t *color) {
    const int dark = c->style && c->style->dark;
    switch (name) {
    case W_transparent:
        *color = 0;
        return 1;
    case W_currentcolor:
        *color = CURRENT;
        return 1;
    case W_canvas: case W_field: case W_window: case W_menu: case W_infobackground:
        *color = dark ? 0xff121212 : 0xffffffff;
        return 1;
    case W_canvastext: case W_fieldtext: case W_buttontext: case W_windowtext: case W_menutext: case W_infotext: case W_marktext: case W_captiontext:
        *color = dark ? 0xffffffff : 0xff000000;
        return 1;
    case W_linktext: case W__webkit_link:
        *color = dark ? 0xff9e9eff : 0xff0000ee;
        return 1;
    case W_visitedtext:
        *color = dark ? 0xffd0adf0 : 0xff551a8b;
        return 1;
    case W_activetext:
        *color = 0xffff0000;
        return 1;
    case W_buttonface: case W_threedface: case W_threedhighlight: case W_threedlightshadow: case W_threedshadow: case W_threeddarkshadow:
        *color = dark ? 0xff6b6b6b : 0xffefefef;
        return 1;
    case W_buttonborder:
        *color = dark ? 0xffffffff : 0xff000000;
        return 1;
    case W_graytext:
        *color = 0xff808080;
        return 1;
    case W_highlight:
        *color = 0xcc0041c6;
        return 1;
    case W_selecteditem:
        *color = 0xff1967d2;
        return 1;
    case W_accentcolor:
        *color = 0xff0075ff;
        return 1;
    case W_highlighttext: case W_selecteditemtext: case W_accentcolortext:
        *color = 0xffffffff;
        return 1;
    case W_mark:
        *color = 0xffffff00;
        return 1;
    }
    if (name < first_color)
        return 0;
    for (int i = 0; i < color_count; i++)
        if (colors[i].name == name) {
            *color = colors[i].color;
            return 1;
        }
    return 0;
}

static uint32_t byte_of(float number) {
    return number >= 1 ? 255 : number > 0 ? number * 255 + 0.5f : 0;
}

static uint32_t color_from(const float rgb[3], float alpha) {
    return byte_of(alpha) << 24 | byte_of(rgb[0]) << 16 | byte_of(rgb[1]) << 8 | byte_of(rgb[2]);
}

static float curve(float x) {  // from an amount of light to what screens expect
    const float a = fabsf(x), y = a <= 0.0031308f ? 12.92f * a : 1.055f * powf(a, 1 / 2.4f) - 0.055f;
    return x < 0 ? -y : y;
}

static float curve_back(float x) {
    return x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f);
}

static void from_hue(float hue, float saturation, float lightness, float rgb[3]) {
    hue = fmodf(hue, 360);
    hue += hue < 0 ? 360 : 0;
    const float a = saturation * min2(lightness, 1 - lightness);
    static const float start[3] = { 0, 8, 4 };
    for (int i = 0; i < 3; i++) {
        const float k = fmodf(start[i] + hue / 30, 12);
        rgb[i] = lightness - a * max2(-1, min2(min2(k - 3, 9 - k), 1));
    }
}

static void from_oklab(float l, float a, float b, float rgb[3]) {
    const float x = powf(l + 0.3963377774f * a + 0.2158037573f * b, 3), y = powf(l - 0.1055613458f * a - 0.0638541728f * b, 3);
    const float z = powf(l - 0.0894841775f * a - 1.2914855480f * b, 3);
    rgb[0] = curve(4.0767416621f * x - 3.3077115913f * y + 0.2309699292f * z);
    rgb[1] = curve(-1.2684380046f * x + 2.6097574011f * y - 0.3413193965f * z);
    rgb[2] = curve(-0.0041960863f * x - 0.7034186147f * y + 1.7076147010f * z);
}

static void to_oklab(const float rgb[3], float lab[3]) {
    const float r = curve_back(rgb[0]), g = curve_back(rgb[1]), b = curve_back(rgb[2]);
    const float x = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float y = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float z = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    lab[0] = 0.2104542553f * x + 0.7936177850f * y - 0.0040720468f * z;
    lab[1] = 1.9779984951f * x - 2.4285922050f * y + 0.4505937099f * z;
    lab[2] = 0.0259040371f * x + 0.7827717662f * y - 0.8086757660f * z;
}

static void from_lab(float l, float a, float b, float rgb[3]) {
    const float fy = (l + 16) / 116, fx = fy + a / 500, fz = fy - b / 200, e = 216 / 24389.0f, k = 24389 / 27.0f;
    const float x = (fx * fx * fx > e ? fx * fx * fx : (116 * fx - 16) / k) * 0.9642956f;
    const float y = l > k * e ? fy * fy * fy : l / k, z = (fz * fz * fz > e ? fz * fz * fz : (116 * fz - 16) / k) * 0.8251046f;
    rgb[0] = curve(3.1341359f * x - 1.6173864f * y - 0.4906619f * z);
    rgb[1] = curve(-0.9787955f * x + 1.9162543f * y + 0.0334423f * z);
    rgb[2] = curve(0.0719554f * x - 0.2289768f * y + 1.4053860f * z);
}

// The numbers in a color function. A percentage stands for a part of `whole`.
static int read_parts(struct tokens *in, const struct context *c, const float whole[3], float parts[4]) {
    parts[3] = 1;
    for (int i = 0; i < 4; i++) {
        if (i == 3 && !read_mark(in, '/') && !read_mark(in, ','))
            return 0;
        if (i && i < 3)
            read_mark(in, ',');
        if (in->at >= in->end)
            return 0;
        const struct token *a = in->at;
        if (a->kind == PERCENT) {
            parts[i] = a->number / 100 * (i == 3 ? 1 : whole[i]);
            in->at++;
        } else if (a->kind == SIZED && angle_of(a->name) != NOTHING) {
            parts[i] = a->number * angle_of(a->name) * 180 / (float)M_PI;
            in->at++;
        } else if (a->kind == NAME && a->name == W_none) {
            parts[i] = 0;
            in->at++;
        } else if (is_math(a)) {
            const struct sum *s = read_function(in, c);
            if (!s)
                return 0;
            parts[i] = is_size(s) ? worth(s, i == 3 ? 1 : whole[i]) : s->number;
        } else if (!read_number(in, c, &parts[i])) {
            return 0;
        }
        if (i == 2 && in->at >= in->end)
            return 1;
    }
    return in->at >= in->end;
}

static int read_mix(struct tokens *in, const struct context *c, uint32_t *color) {
    uint32_t two[2];
    float share[2] = { -1, -1 };
    int in_oklab = 0;
    if (in->at < in->end && in->at->kind == NAME && in->at->name == W_in) {
        in->at++;
        in_oklab = in->at < in->end && (in->at->name == W_oklab || in->at->name == W_oklch || in->at->name == W_lab || in->at->name == W_lch);
        while (in->at < in->end && !(in->at->kind == MARK && in->at->name == ','))
            in->at++;
        if (!read_mark(in, ','))
            return 0;
    }
    for (int i = 0; i < 2; i++) {
        for (int side = 0; side < 2; side++) {
            if (in->at < in->end && in->at->kind == PERCENT)
                share[i] = in->at++->number / 100;
            if (!side && !read_color(in, c, &two[i]))
                return 0;
        }
        if (two[i] == CURRENT)
            two[i] = c->style ? c->style->color : 0xff000000;
        if (!i && !read_mark(in, ','))
            return 0;
    }
    if (share[0] < 0 && share[1] < 0)
        share[0] = share[1] = 0.5f;
    share[0] = share[0] < 0 ? 1 - share[1] : share[0];
    share[1] = share[1] < 0 ? 1 - share[0] : share[1];
    const float sum = share[0] + share[1];
    if (sum <= 0)
        return 0;
    const float a[2] = { (two[0] >> 24) / 255.0f, (two[1] >> 24) / 255.0f };
    const float p = share[0] / sum, q = 1 - p, alpha = a[0] * p + a[1] * q;
    float parts[2][3], rgb[3], mixed[3];
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 3; j++)
            parts[i][j] = (two[i] >> (16 - 8 * j) & 255) / 255.0f;
        if (in_oklab) {
            memcpy(rgb, parts[i], sizeof rgb);
            to_oklab(rgb, parts[i]);
        }
    }
    for (int j = 0; j < 3; j++)
        mixed[j] = alpha > 0 ? (parts[0][j] * a[0] * p + parts[1][j] * a[1] * q) / alpha : 0;
    if (in_oklab)
        from_oklab(mixed[0], mixed[1], mixed[2], rgb);
    else
        memcpy(rgb, mixed, sizeof rgb);
    *color = color_from(rgb, alpha * min2(sum, 1));
    return 1;
}

static int read_color_function(struct tokens *t, const struct context *c, uint32_t *color) {
    const word name = t->at->name;
    struct tokens in = enter(t);
    float p[4], rgb[3];
    if (name == W_color_mix)
        return read_mix(&in, c, color);
    if (name == W_light_dark) {
        struct tokens light = css_split(&in, ',');
        return read_color(c->style && c->style->dark ? &in : &light, c, color);
    }
    if (in.at < in.end && in.at->kind == NAME && in.at->name == W_from)  // shortcut: colors made out of others, like rgb(from red r g b), when a page needs them
        return 0;
    switch (name) {
    case W_rgb: case W_rgba:
        if (!read_parts(&in, c, (float[]){ 255, 255, 255 }, p))
            return 0;
        for (int i = 0; i < 3; i++)
            rgb[i] = floorf(p[i] + 0.5f) / 255;
        break;
    case W_hsl: case W_hsla:
        if (!read_parts(&in, c, (float[]){ 360, 100, 100 }, p))
            return 0;
        from_hue(p[0], max2(0, min2(p[1] / 100, 1)), max2(0, min2(p[2] / 100, 1)), rgb);
        break;
    case W_hwb:
        if (!read_parts(&in, c, (float[]){ 360, 100, 100 }, p))
            return 0;
        from_hue(p[0], 1, 0.5f, rgb);
        for (int i = 0; i < 3; i++) {
            const float sum = p[1] + p[2];
            rgb[i] = sum >= 100 ? p[1] / sum : rgb[i] * (1 - sum / 100) + p[1] / 100;
        }
        break;
    case W_oklab: case W_oklch:
        if (!read_parts(&in, c, name == W_oklab ? (float[]){ 1, 0.4f, 0.4f } : (float[]){ 1, 0.4f, 360 }, p))
            return 0;
        if (name == W_oklch)
            from_oklab(p[0], p[1] * cosf(p[2] * (float)M_PI / 180), p[1] * sinf(p[2] * (float)M_PI / 180), rgb);
        else
            from_oklab(p[0], p[1], p[2], rgb);
        break;
    case W_lab: case W_lch:
        if (!read_parts(&in, c, name == W_lab ? (float[]){ 100, 125, 125 } : (float[]){ 100, 150, 360 }, p))
            return 0;
        if (name == W_lch)
            from_lab(p[0], p[1] * cosf(p[2] * (float)M_PI / 180), p[1] * sinf(p[2] * (float)M_PI / 180), rgb);
        else
            from_lab(p[0], p[1], p[2], rgb);
        break;
    case W_color: {
        const word space = in.at < in.end ? in.at++->name : 0;
        if (!read_parts(&in, c, (float[]){ 1, 1, 1 }, p))
            return 0;
        memcpy(rgb, p, sizeof rgb);
        if (space == W_srgb_linear)
            for (int i = 0; i < 3; i++)
                rgb[i] = curve(p[i]);
        if (space == W_display_p3) {
            const float r = curve_back(p[0]), g = curve_back(p[1]), b = curve_back(p[2]);
            rgb[0] = curve(1.2249401f * r - 0.2249404f * g);
            rgb[1] = curve(-0.0420569f * r + 1.0420571f * g);
            rgb[2] = curve(-0.0196376f * r - 0.0786361f * g + 1.0982735f * b);
        }
        break;
    }
    default:
        return 0;
    }
    *color = color_from(rgb, max2(0, min2(p[3], 1)));
    return 1;
}

static int read_hex(const struct token *a, uint32_t *color) {
    uint32_t digits[8];
    const uint32_t count = a->length;
    if (count != 3 && count != 4 && count != 6 && count != 8)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        const char d = a->text[i] | 32;
        if (!is_digit(a->text[i]) && !(d >= 'a' && d <= 'f'))
            return 0;
        digits[i] = is_digit(a->text[i]) ? a->text[i] - '0' : d - 'a' + 10;
    }
    uint32_t p[4] = { 0, 0, 0, 255 };
    for (uint32_t i = 0; i < (count < 6 ? count : count / 2); i++)
        p[i] = count < 6 ? digits[i] * 17 : digits[2 * i] * 16 + digits[2 * i + 1];
    *color = p[3] << 24 | p[0] << 16 | p[1] << 8 | p[2];
    return 1;
}

int read_color(struct tokens *t, const struct context *c, uint32_t *color) {
    if (t->at >= t->end)
        return 0;
    const struct token *start = t->at;
    if ((start->kind == HASH && read_hex(start, color)) || (start->kind == NAME && color_of(start->name, c, color))) {
        t->at++;
        return 1;
    }
    if (start->kind == FUNCTION && read_color_function(t, c, color))
        return 1;
    t->at = start;
    return 0;
}

// Places like "center", "right 10px top 20%" or "50% 0"
int read_position(struct tokens *t, const struct context *c, struct position *position) {
    static const word sides[] = { W_left, W_right, W_top, W_bottom, W_center, 0 };
    struct { word side; struct length at; int has; } items[2] = { 0 };
    int count = 0;
    for (; count < 2; count++) {
        const int named = read_word(t, sides, &items[count].side);
        items[count].has = (!named || items[count].side != W_center) && read_length(t, c, 0, &items[count].at);
        if (!named && !items[count].has)
            break;
        if (named && items[count].has && count == 0) {  // is it "left 10px", or "left" and "10px" from the top?
            const struct tokens rest = *t;
            struct tokens probe = rest;
            word side;
            if (!read_word(&probe, sides, &side)) {
                items[1].at = items[0].at;
                items[1].has = 1;
                items[0].at = (struct length){ 0 };
                count = 2;
                break;
            }
        }
    }
    if (!count)
        return 0;
    struct length x = { .part = 0.5f }, y = { .part = 0.5f };
    const int swapped = items[0].side == W_top || items[0].side == W_bottom || items[1].side == W_left || items[1].side == W_right;
    for (int i = 0; i < count && i < 2; i++) {
        struct length l = items[i].at;
        if (items[i].side == W_center)
            continue;
        if (items[i].side == W_right || items[i].side == W_bottom) {
            if (l.kind == SUM)
                l = (struct length){ .kind = SUM, .sum = new_sum((struct sum){ .kind = PLUS, .number = -1, .items = { new_sum((struct sum){ .kind = SIZE_, .part = 1 }), l.sum } }) };
            else
                l = (struct length){ .px = -l.px, .part = 1 - l.part };
        }
        *((i == 1) != swapped ? &y : &x) = l;
    }
    *position = (struct position){ x, y };
    return 1;
}

static int read_stops(struct tokens *in, const struct context *c, struct gradient *g) {
    LIST(struct gradient_stop) stops = { 0 };
    int good = 1;
    while (good && in->at < in->end) {
        struct tokens one = css_split(in, ',');
        struct gradient_stop stop = { 0 };
        int places = 0;
        const int has_color = read_color(&one, c, &stop.color);
        if (stop.color == CURRENT && has_color)
            stop.color = c->style ? c->style->color : 0xff000000;
        while (one.at < one.end && good && places < 2) {
            float angle;
            struct tokens before = one;
            if (g->kind == CONIC && one.at->kind == SIZED && read_angle(&one, c, &angle)) {
                stop.at = (struct length){ .part = angle / (2 * (float)M_PI) };
            } else {
                one = before;
                good = read_length(&one, c, 0, &stop.at);
            }
            stop.has_place = 1;
            places++;
            if (has_color && good)
                ADD(&stops) = stop;
        }
        if (!has_color && places)
            continue;  // shortcut: a place without a color moves the middle between two of them, when a page needs that
        good &= has_color && one.at >= one.end;
        if (!places && good)
            ADD(&stops) = stop;
        if (!has_color && read_color(&one, c, &stop.color))
            good = 0;
    }
    if (good && stops.count) {
        g->count = stops.count;
        g->stops = style_keep(stops.items, stops.count * sizeof *g->stops);
    }
    free(stops.items);
    return good && g->count;
}

static int read_gradient(struct tokens *t, const struct context *c, struct image *image) {
    struct gradient new, *g = memset(&new, 0, sizeof new);
    const word name = t->at->name;
    struct tokens in = enter(t), rest = in, first = css_split(&rest, ',');
    int taken = 0;
    g->repeats = name == W_repeating_linear_gradient || name == W_repeating_radial_gradient || name == W_repeating_conic_gradient;
    g->x = g->y = (struct length){ .part = 0.5f };
    if (name == W_linear_gradient || name == W_repeating_linear_gradient || name == W__webkit_linear_gradient || name == W__moz_linear_gradient) {
        const int old = name == W__webkit_linear_gradient || name == W__moz_linear_gradient;
        static const word sides[] = { W_left, W_right, W_top, W_bottom, 0 };
        word side;
        g->kind = LINEAR;
        g->angle = (float)M_PI;
        if (first.at < first.end && first.at->kind != NAME && read_angle(&first, c, &g->angle)) {
            taken = 1;
            if (old)
                g->angle = (float)M_PI / 2 - g->angle;
        } else {
            const int to = first.at < first.end && first.at->kind == NAME && first.at->name == W_to;
            first.at += to;
            while ((to || old) && read_word(&first, sides, &side)) {
                const int way = old ? -1 : 1;  // the old ones say where it comes from
                g->to_x += side == W_left ? -way : side == W_right ? way : 0;
                g->to_y += side == W_top ? -way : side == W_bottom ? way : 0;
                taken = 1;
            }
        }
    } else if (name == W_radial_gradient || name == W_repeating_radial_gradient) {
        static const word shapes[] = { W_circle, W_ellipse, 0 };
        static const word reaches[] = { W_closest_side, W_farthest_side, W_closest_corner, W_farthest_corner, 0 };
        word shape = 0;
        int sizes = 0;
        g->kind = RADIAL;
        g->reach = W_farthest_corner;
        for (int more = 1; more && first.at < first.end;) {
            more = read_word(&first, shapes, &shape) || read_word(&first, reaches, &g->reach);
            if (!more && first.at->kind != NAME && read_length(&first, c, NOT_NEGATIVE, sizes ? &g->high : &g->wide)) {
                more = 1;
                g->reach = 0;
                g->high = sizes++ ? g->high : g->wide;
            }
            taken |= more;
        }
        g->circle = shape == W_circle || (sizes == 1 && shape != W_ellipse);
        if (first.at < first.end && first.at->kind == NAME && first.at->name == W_at) {
            struct position p;
            first.at++;
            if (!read_position(&first, c, &p))
                return 0;
            g->x = p.x, g->y = p.y;
            taken = 1;
        }
    } else {
        g->kind = CONIC;
        if (first.at < first.end && first.at->kind == NAME && first.at->name == W_from) {
            first.at++;
            taken = read_angle(&first, c, &g->angle);
        }
        if (first.at < first.end && first.at->kind == NAME && first.at->name == W_at) {
            struct position p;
            first.at++;
            if (!read_position(&first, c, &p))
                return 0;
            g->x = p.x, g->y = p.y;
            taken = 1;
        }
    }
    if (first.at < first.end && first.at->kind == NAME && first.at->name == W_in) {  // in which kind of colors it's mixed
        first.at = first.end;
        taken = 1;
    }
    if (taken && first.at < first.end)
        return 0;
    if (!read_stops(taken ? &rest : &in, c, g))
        return 0;
    *image = (struct image){ .kind = FROM_GRADIENT, .gradient = style_keep(g, sizeof *g) };
    return 1;
}

int read_image(struct tokens *t, const struct context *c, struct image *image) {
    if (t->at >= t->end)
        return 0;
    const struct token *a = t->at;
    if (a->kind == NAME && a->name == W_none) {
        *image = (struct image){ 0 };
        t->at++;
        return 1;
    }
    if (a->kind == ADDRESS || is_function(t, W_url)) {
        struct tokens in = { a, a + 1 };
        if (a->kind == FUNCTION)
            in = enter(t);
        else
            t->at++;
        if (in.at >= in.end || (in.at->kind != ADDRESS && in.at->kind != STRING))
            return 0;
        *image = (struct image){ .kind = in.at->length ? FROM_ADDRESS : NO_IMAGE, .address = in.at->text, .length = in.at->length };
        return 1;
    }
    if (is_function(t, W_image_set) || is_function(t, W__webkit_image_set)) {
        struct tokens in = enter(t), one = css_split(&in, ',');
        if (one.at < one.end && one.at->kind == STRING) {
            *image = (struct image){ .kind = FROM_ADDRESS, .address = one.at->text, .length = one.at->length };
            return 1;
        }
        return read_image(&one, c, image);
    }
    if (a->kind != FUNCTION)
        return 0;
    switch (a->name) {
    case W_linear_gradient: case W_repeating_linear_gradient: case W__webkit_linear_gradient: case W__moz_linear_gradient:
    case W_radial_gradient: case W_repeating_radial_gradient: case W_conic_gradient: case W_repeating_conic_gradient:
        return read_gradient(t, c, image);
    default:
        return 0;
    }
}
