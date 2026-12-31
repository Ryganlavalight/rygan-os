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

struct tokens enter_function(struct tokens *t) {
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
        fonts_want(s->fonts), ((struct fonts *)s->fonts)->is_measured = 1;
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

static float resolution_of(word unit) {
    return unit == W_dppx || unit == W_x ? 1 : unit == W_dpi ? 1.0f / 96 : unit == W_dpcm ? 2.54f / 96 : NOTHING;
}

// calc(). Most of them come down to a fixed size and a percentage. Only min(), max() and so on may have to wait until it's
// known how big the percentage is.
struct sum {
    enum { JUST_NUMBER, SIZE_, PLUS, TIMES, LEAST, MOST, BETWEEN, ROUND_ } kind;
    float number, part;
    enum { COUNT, ANGLE, TIME, DENSITY } sort;  // of a JUST_NUMBER: in radians, seconds, or dots for each dot
    const struct sum *items[4];
    const struct sum *next;      // more of them
};

#define TO_ZERO 2                // the way to round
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
        return !b ? 0 : (s->number == TO_ZERO ? truncf(a / b) : floorf(a / b + s->number)) * b;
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

static const struct sum *a_number(int sort, float number) { return new_sum((struct sum){ .kind = JUST_NUMBER, .sort = sort, .number = number }); }
static int is_alike(const struct sum *a, const struct sum *b) { return is_size(a) == is_size(b) && a->sort == b->sort; }

static const struct sum *simpler(struct sum s) {
    const struct sum *kept = new_sum(s);
    if (has_part(kept))
        return kept;
    return new_sum((struct sum){ .kind = is_size(kept) ? SIZE_ : JUST_NUMBER, .sort = s.sort, .number = worth(kept, 0) });
}

static const struct sum *read_sum(struct tokens *t, const struct context *c);

static const struct sum *read_function(struct tokens *t, const struct context *c) {
    const word name = t->at->name;
    struct tokens in = enter_function(t);
    const struct sum *first = read_sum(&in, c), *second = NULL, *third = NULL;
    switch (name) {
    case W_calc: case W__webkit_calc:
        return in.at >= in.end ? first : NULL;
    case W_min: case W_max: {
        struct sum all = { .kind = name == W_min ? LEAST : MOST, .sort = first ? first->sort : COUNT, .items = { first } };
        const struct sum *list = NULL;
        while (first && read_mark(&in, ',')) {
            const struct sum *more = read_sum(&in, c);
            if (!more || !is_alike(more, first))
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
        if ((first && !is_alike(first, second)) || (third && !is_alike(third, second)))
            return NULL;
        return simpler((struct sum){ .kind = BETWEEN, .sort = second->sort, .items = { first, second, third } });
    case W_round: case W_mod: case W_rem: {
        float add = 0.5f;
        if (!first && in.at < in.end && in.at->kind == NAME) {
            add = in.at->name == W_up ? 0.9999f : in.at->name == W_nearest ? 0.5f : in.at->name == W_to_zero ? TO_ZERO : 0;
            in.at++;
            if (!read_mark(&in, ',') || !(first = read_sum(&in, c)))
                return NULL;
        }
        second = read_mark(&in, ',') ? read_sum(&in, c) : a_number(COUNT, 1);
        if (!first || !second || !is_alike(first, second))
            return NULL;
        if (name == W_round)
            return simpler((struct sum){ .kind = ROUND_, .sort = first->sort, .number = add, .items = { first, second } });
        const float by = worth(second, 0), rest = by ? fmodf(worth(first, 0), by) : 0;
        return new_sum((struct sum){ .kind = is_size(first) ? SIZE_ : JUST_NUMBER, .sort = first->sort, .number = name == W_mod && rest * by < 0 ? rest + by : rest });
    }
    case W_env:                  // how much of the window's edges is covered by a phone's camera and so on: nothing
        if (in.at < in.end && in.at->kind == NAME && !strncmp(word_text(in.at->name), "safe-area", 9))
            return new_sum((struct sum){ .kind = SIZE_ });
        while (in.at < in.end && !(in.at->kind == MARK && in.at->name == ','))
            in.at++;
        first = read_mark(&in, ',') ? read_sum(&in, c) : NULL;
        return first ? first : new_sum((struct sum){ .kind = SIZE_ });
    case W_abs: case W_sign: case W_sqrt: case W_exp: case W_log: case W_pow: case W_hypot: case W_sin: case W_cos: case W_tan: case W_asin: case W_acos:
    case W_atan: case W_atan2: {
        const int keeps = name == W_abs || name == W_hypot, turns = name == W_asin || name == W_acos || name == W_atan || name == W_atan2;
        const int can_angle = name == W_sin || name == W_cos || name == W_tan;
        if (!first || (!keeps && name != W_sign && name != W_atan2 && (is_size(first) || (first->sort && !(can_angle && first->sort == ANGLE)))))
            return NULL;
        const float a = worth(first, 0), b = read_mark(&in, ',') && (second = read_sum(&in, c)) ? worth(second, 0) : 0;
        if (second && !is_alike(first, second))
            return NULL;
        float result = name == W_abs ? fabsf(a) : name == W_sign ? (a > 0) - (a < 0) : name == W_sqrt ? sqrtf(a) : name == W_exp ? expf(a)
                       : name == W_log ? second ? logf(a) / logf(b) : logf(a) : name == W_pow ? powf(a, b) : name == W_hypot ? hypotf(a, b) : name == W_sin ? sinf(a)
                       : name == W_cos ? cosf(a) : name == W_tan ? tanf(a) : name == W_asin ? asinf(a) : name == W_acos ? acosf(a) : name == W_atan ? atanf(a) : atan2f(a, b);
        while (name == W_hypot && read_mark(&in, ',') && (second = read_sum(&in, c)))
            result = hypotf(result, worth(second, 0));
        return new_sum((struct sum){ .kind = keeps && is_size(first) ? SIZE_ : JUST_NUMBER, .sort = keeps ? first->sort : turns ? ANGLE : COUNT,
                                     .number = isnan(result) ? 0 : max2(-MOST_DOTS, min2(result, MOST_DOTS)) });
    }
    case W_progress:             // how far the first one is from the second to the third
        if (!first || !read_mark(&in, ',') || !(second = read_sum(&in, c)) || !read_mark(&in, ',') || !(third = read_sum(&in, c))
            || !is_alike(first, second) || !is_alike(first, third))
            return NULL;
        const float from = worth(second, 0), way = worth(third, 0) - from;
        return a_number(COUNT, way ? max2(0, min2((worth(first, 0) - from) / way, 1)) : 0);
    default:
        return NULL;
    }
}

struct known_number known_numbers[4];
int FLEETING known_count;

static const struct sum *read_item(struct tokens *t, const struct context *c) {
    if (t->at >= t->end)
        return NULL;
    const struct token *a = t->at;
    for (int i = 0; i < known_count && a->kind == NAME; i++)
        if (known_numbers[i].name == a->name) {
            t->at++;
            return a_number(COUNT, known_numbers[i].number);
        }
    if (a->kind == FUNCTION)
        return read_function(t, c);
    if (a->kind == OPEN_ && a->name == '(') {
        struct tokens in = enter_function(t);
        const struct sum *s = read_sum(&in, c);
        return in.at >= in.end ? s : NULL;
    }
    t->at++;
    if (a->kind == NUMBER)
        return a_number(COUNT, a->number);
    if (a->kind == PERCENT)
        return new_sum((struct sum){ .kind = SIZE_, .part = a->number ? a->number / 100 : NO_PART });
    if (a->kind == SIZED) {
        const float unit = unit_of(a->name, c), angle = angle_of(a->name);
        if (unit != NOTHING)
            return new_sum((struct sum){ .kind = SIZE_, .number = a->number * unit });
        if (angle != NOTHING)
            return a_number(ANGLE, a->number * angle);
        if (a->name == W_s || a->name == W_ms)
            return a_number(TIME, a->number / (a->name == W_ms ? 1000 : 1));
        if (resolution_of(a->name) != NOTHING)
            return a_number(DENSITY, a->number * resolution_of(a->name));
    }
    if (a->kind == NAME && (a->name == W_infinity || a->name == W_pi || a->name == W_e || a->name == W__infinity))
        return a_number(COUNT, a->name == W_pi ? (float)M_PI : a->name == W_e ? (float)M_E : a->name == W_infinity ? MOST_DOTS : -MOST_DOTS);
    t->at--;
    return NULL;
}

static const struct sum *times(const struct sum *s, float number) {
    if (s->kind == JUST_NUMBER || s->kind == SIZE_)
        return new_sum((struct sum){ .kind = s->kind, .sort = s->sort, .number = s->number * number, .part = s->part && !number ? NO_PART : s->part * number });
    return new_sum((struct sum){ .kind = TIMES, .number = number, .items = { s } });
}

static const struct sum *read_product(struct tokens *t, const struct context *c) {
    const struct sum *a = read_item(t, c);
    while (a && t->at < t->end && t->at->kind == MARK && (t->at->name == '*' || t->at->name == '/')) {
        const int by = t->at++->name == '/';
        const struct sum *b = read_item(t, c);
        const int is_plain = b && !is_size(b) && !b->sort;
        if (!b || (!is_plain && (by ? !is_alike(a, b) : is_size(a) || a->sort)))
            return NULL;
        const float d = worth(b, 0), part = by ? d ? 1 / d : MOST_DOTS : d;
        a = is_plain ? times(a, part) : by ? a_number(COUNT, worth(a, 0) * part) : times(b, worth(a, 0));
    }
    return a;
}

static const struct sum *read_sum(struct tokens *t, const struct context *c) {
    static int FLEETING depth;
    if (depth > 200)
        return NULL;
    depth++;
    const struct sum *a = read_product(t, c);
    while (a && t->at < t->end && t->at->kind == MARK && (t->at->name == '+' || t->at->name == '-')) {
        const float sign = t->at++->name == '-' ? -1 : 1;
        const struct sum *b = read_product(t, c);
        const float part = b ? a->part + sign * b->part : 0;
        if (!b || !is_alike(a, b))
            a = NULL;
        else if ((a->kind == JUST_NUMBER || a->kind == SIZE_) && (b->kind == JUST_NUMBER || b->kind == SIZE_))
            a = new_sum((struct sum){ .kind = a->kind, .sort = a->sort, .number = a->number + sign * b->number, .part = (a->part || b->part) && fabsf(part) < 1e-7f ? NO_PART : part });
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
    case W_sqrt: case W_exp: case W_log: case W_pow: case W_hypot: case W_sin: case W_cos: case W_tan: case W_asin: case W_acos: case W_atan: case W_atan2:
    case W__webkit_calc: case W_progress:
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
        if (!s || (!is_size(s) && !c->plain_numbers) || ((can & ONLY_FIXED) && has_part(s))) {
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
        struct tokens in = enter_function(t);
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

static int read_sort(struct tokens *t, const struct context *c, unsigned sort, float *number) {  // from a function
    const struct token *start = t->at;
    const struct sum *s = start < t->end && is_math(start) ? read_function(t, c) : NULL;
    if (!s || s->kind != JUST_NUMBER || s->sort != sort) {
        t->at = start;
        return 0;
    }
    *number = s->number;
    return 1;
}

int read_number(struct tokens *t, const struct context *c, float *number) {
    if (t->at >= t->end || t->at->kind != NUMBER)
        return read_sort(t, c, COUNT, number);
    *number = t->at++->number;
    return 1;
}

int read_time(struct tokens *t, const struct context *c, float *seconds) {
    if (t->at >= t->end || t->at->kind != SIZED || (t->at->name != W_s && t->at->name != W_ms))
        return read_sort(t, c, TIME, seconds);
    *seconds = t->at->number / (t->at->name == W_ms ? 1000 : 1);
    t->at++;
    return 1;
}

float css_number(struct tokens t, const struct style *style, int is_resolution) {
    const struct context c = { .style = style };
    float number, by;
    if (t.at < t.end && t.at->kind == SIZED && is_resolution && resolution_of(t.at->name) != NOTHING)
        number = t.at->number * resolution_of(t.at->name), t.at++;
    else if (is_resolution ? !read_sort(&t, &c, DENSITY, &number) : !read_number(&t, &c, &number))
        return NOTHING;
    if (!is_resolution && read_mark(&t, '/')) {
        if (!read_number(&t, &c, &by))
            return NOTHING;
        number = by ? number / by : HUGE_VALF;
    }
    return t.at == t.end ? number : NOTHING;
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
    return read_sort(t, c, ANGLE, angle);
}

int read_math(struct tokens *t, const struct context *c, float whole, float *number) {
    const struct tokens start = *t;
    if (t->at >= t->end || (t->at->kind != NUMBER && t->at->kind != NAME && !is_math(t->at)))
        return 0;
    const struct sum *s = t->at->kind == FUNCTION ? read_function(t, c) : read_item(t, c);
    if (!s) {
        *t = start;
        return 0;
    }
    *number = worth(s, whole) * (s->sort == ANGLE ? 180 / (float)M_PI : 1);
    return is_size(s) ? 2 : 1;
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
    int is_across[2], is_down[2];
    for (int i = 0; i < 2; i++)
        is_across[i] = items[i].side == W_left || items[i].side == W_right, is_down[i] = items[i].side == W_top || items[i].side == W_bottom;
    const int swapped = is_down[0] || is_across[1];
    if (count > 1 && ((is_across[0] && is_across[1]) || (is_down[0] && is_down[1]) || (swapped && (!items[0].side || !items[1].side))))
        return 0;                // "left right" and "top 10px" don't say where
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

struct color_stop { struct tint tint; struct length at, middle; int has_place, has_middle; };

// Where the middle between two colors is, if the page wants to have it somewhere else: 0.5 is in the middle.
static float middle_of(const struct color_stop *stop, int is_first, int is_last) {
    float px[3] = { 0 }, part[3] = { 0, 0, 1 };
    if ((stop[0].has_place ? !length_parts(stop[0].at, &px[0], &part[0]) : !is_first) || !length_parts(stop[0].middle, &px[1], &part[1])
        || (stop[1].has_place ? !length_parts(stop[1].at, &px[2], &part[2]) : !is_last))
        return 0.5f;
    const float *at = part[0] || part[1] || part[2] ? part : px;
    if (at == part && (px[0] || px[1] || px[2]))
        return 0.5f;  // shortcut: how far that is isn't known before the box has its size, when a page mixes percentages and dots there
    return at[2] > at[0] ? (at[1] - at[0]) / (at[2] - at[0]) : 0.5f;
}

static int read_stops(struct tokens *in, const struct context *c, struct gradient *g, const struct mixing *wanted) {
    LIST(struct color_stop) stops = { 0 };
    LIST(struct gradient_stop) all = { 0 };
    int good = 1, is_old = 1;
    while (good && in->at < in->end) {
        struct tokens one = css_split(in, ',');
        struct color_stop stop = { 0 };
        int places = 0;
        const int has_color = read_tint(&one, c, &stop.tint);
        while (one.at < one.end && good && places < 2) {
            float angle;
            struct tokens before = one;
            if (g->kind == CONIC && one.at->kind != NUMBER && read_angle(&one, c, &angle)) {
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
        good &= one.at >= one.end;
        if (good && !has_color && places == 1 && stops.count && !stops.items[stops.count - 1].has_middle) {
            stops.items[stops.count - 1].middle = stop.at;
            stops.items[stops.count - 1].has_middle = 1;
            continue;
        }
        good &= has_color;
        if (!places && good)
            ADD(&stops) = stop;
        is_old &= stop.tint.is_old;
    }
    good &= stops.count && !stops.items[stops.count - 1].has_middle;
    // Drawing only knows how to go straight from one color to the next. All other ways are made of many short steps.
    const struct mixing how = wanted ? *wanted : usual_mixing(is_old);
    const int count = stops.count, steps = (wanted || !is_old) && count > 1 ? 240 / (count - 1) < 48 ? 240 / (count - 1) + 1 : 48 : 1;
    for (int i = 0; i < count && good; i++) {
        const struct color_stop *s = &stops.items[i];
        ADD(&all) = (struct gradient_stop){ color_of_tint(s->tint), s->at, s->has_place };
        const int half = s->has_middle ? steps > 8 ? steps / 2 : 4 : 0;
        const float middle = half ? middle_of(s, !i, i + 2 == count) : 0.5f, power = middle > 0 && middle < 1 ? logf(0.5f) / logf(middle) : 1;
        for (int k = 1; i + 1 < count && k < (half ? 2 * half : steps); k++) {
            const float part = !half ? (float)k / steps : k <= half ? middle * k / half : middle + (1 - middle) * (k - half) / half;
            const float weight = !half ? part : middle <= 0 ? 1 : middle >= 1 ? 0 : powf(part, power);
            ADD(&all) = (struct gradient_stop){ color_of_tint(mix_tints(s[0].tint, s[1].tint, weight, how)), k == half ? s->middle : (struct length){ 0 }, k == half };
        }
    }
    if (good) {
        g->count = all.count;
        g->stops = style_keep(all.items, all.count * sizeof *g->stops);
    }
    free(stops.items);
    free(all.items);
    return good;
}

static int read_gradient(struct tokens *t, const struct context *c, struct image *image) {
    struct gradient new, *g = memset(&new, 0, sizeof new);
    const word name = t->at->name;
    struct tokens in = enter_function(t), rest = in, first = css_split(&rest, ',');
    struct mixing how;
    int taken = 0, has_way = first.at < first.end && first.at->kind == NAME && first.at->name == W_in;
    if (has_way && !read_mixing(&first, &how))
        return 0;
    for (const struct token *a = first.at; a < first.end && !has_way; a += a->kind == FUNCTION || a->kind == OPEN_ ? a->length + 2 : 1)
        if (a->kind == NAME && a->name == W_in) {
            struct tokens way = { a, first.end };
            if (!read_mixing(&way, &how) || way.at < way.end)
                return 0;
            first.end = a;
            has_way = 1;
        }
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
    taken |= has_way;
    if (taken && first.at < first.end)
        return 0;
    if (!read_stops(taken ? &rest : &in, c, g, has_way ? &how : NULL))
        return 0;
    *image = (struct image){ .kind = FROM_GRADIENT, .gradient = style_keep(g, sizeof *g) };
    return 1;
}

int is_picture_type(const char *type, size_t length) {
    static const char *const known[] = { "image/png", "image/jpeg", "image/jpg", "image/gif", "image/svg+xml", "image/bmp", "image/apng", "image/webp" };
    for (size_t i = 0; i < sizeof known / sizeof *known; i++)
        if (length >= strlen(known[i]) && same(type, strlen(known[i]), known[i]))
            return 1;
    return 0;
}

// Several versions of a picture: the smallest one that's sharp enough, or else the sharpest one.
static int read_image_set(struct tokens in, const struct context *c, struct image *image) {
    float best = 0;
    while (in.at < in.end) {
        struct tokens one = css_split(&in, ',');
        struct image new = { 0 };
        float sharp = 1;
        int is_known = 1;
        if (one.at < one.end && one.at->kind == STRING)
            new = (struct image){ .kind = FROM_ADDRESS, .address = one.at->text, .length = one.at->length }, one.at++;
        else if (!read_image(&one, c, &new))
            return 0;
        while (one.at < one.end) {
            const struct token *a = one.at;
            if (is_function(&one, W_type)) {
                struct tokens type = enter_function(&one);
                is_known = type.at < type.end && type.at->kind == STRING && is_picture_type(type.at->text, type.at->length);
                continue;
            }
            if (a->kind != SIZED || (a->name != W_x && a->name != W_dppx && a->name != W_dpi && a->name != W_dpcm))
                return 0;
            sharp = a->number / (a->name == W_dpi ? 96 : a->name == W_dpcm ? 96 / 2.54f : 1);
            one.at++;
        }
        if (is_known && sharp > 0 && (!best || (best < 1 ? sharp > best : sharp >= 1 && sharp < best)))
            *image = new, image->sharp = best = sharp;
    }
    if (!best)
        *image = (struct image){ 0 };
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
            in = enter_function(t);
        else
            t->at++;
        if (in.at >= in.end || (in.at->kind != ADDRESS && in.at->kind != STRING))
            return 0;
        *image = (struct image){ .kind = in.at->length ? FROM_ADDRESS : NO_IMAGE, .address = in.at->text, .length = in.at->length };
        return 1;
    }
    if (is_function(t, W_image_set) || is_function(t, W__webkit_image_set))
        return read_image_set(enter_function(t), c, image);
    if (is_function(t, W_image)) {
        struct tokens in = enter_function(t);
        struct gradient_stop stop = { 0 };
        if (!read_color(&in, c, &stop.color) || in.at < in.end)
            return 0;
        stop.color = c->style ? real_color(stop.color, c->style) : stop.color;
        const struct gradient all = { .kind = LINEAR, .stops = style_keep(&stop, sizeof stop), .count = 1 };
        *image = (struct image){ .kind = FROM_GRADIENT, .gradient = style_keep(&all, sizeof all) };
        return 1;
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
