// Reads style sheets, and finds the rules for a part of the page.
#define _GNU_SOURCE
#include "css.h"

struct screen screen = { .wide = 1280, .high = 720 };
struct face *css_faces;
typeof(css_imports) css_imports;
#define PLACES 4096
static struct rules {
    struct rule *by_name[PLACES], *others;  // the ones with the same id, class or tag at the end of their selector are in one list
    struct frames *frames;
    struct custom *customs;
    struct { word name; int order; } layers[1000];
    uint32_t rule_count;
    int layer_count;
} rules;

// Letters, digits, - and _ can be in names, and everything that isn't English.
static int in_name(char c) {
    return is_letter(c) || is_digit(c) || c == '-' || c == '_' || c < 0;
}

static int starts_name(const char *at, const char *end) {
    if (at < end && *at == '-')
        at++;
    if (at < end && *at == '\\')
        return at + 1 < end && at[1] != '\n';
    return at < end && (in_name(*at) && !is_digit(*at));
}

// A \ stands in front of characters that otherwise mean something, or of a character's number.
static const char *read_escape(const char *at, const char *end, char *to, size_t *length) {
    uint32_t c = 0;
    int digits = 0;
    for (; at < end && digits < 6 && (is_digit(*at) || (is_letter(*at) && (*at | 32) <= 'f')); at++, digits++)
        c = c * 16 + (is_digit(*at) ? *at - '0' : (*at | 32) - 'a' + 10);
    if (!digits) {
        c = at < end ? read_utf8(&at, end) : 0xfffd;
    } else {
        at += at < end && is_blank(*at);
        c = !c || c > 0x10ffff ? 0xfffd : c;
    }
    *length += write_utf8(to + *length, c);
    return at;
}

struct text { const char *at; size_t length; };
static const char *read_name(const char *at, const char *end, struct text *name) {
    const char *start = at;
    while (at < end && in_name(*at))
        at++;
    *name = (struct text){ start, at - start };
    if (at >= end || *at != '\\')
        return at;
    const char *stop = at;
    while (stop < end && (in_name(*stop) || *stop == '\\'))
        stop += *stop == '\\' && stop + 1 < end ? 2 : 1;
    char *copy = pool_take(read_pool(), (stop - start) * 3 + 8);
    size_t length = 0;
    for (at = start; at < end && (in_name(*at) || (*at == '\\' && at + 1 < end && at[1] != '\n'));) {
        if (*at == '\\')
            at = read_escape(at + 1, end, copy, &length);
        else
            copy[length++] = *at++;
    }
    *name = (struct text){ copy, length };
    return at;
}

static const char *read_string(const char *at, const char *end, struct text *string) {
    const char quote = *at++, *start = at;
    int escapes = 0;
    for (; at < end && *at != quote && *at != '\n'; at++)
        if (*at == '\\' && at + 1 < end) {
            escapes = 1;
            at++;
        }
    *string = (struct text){ start, at - start };
    const char *after = at + (at < end && *at == quote);
    if (escapes) {
        char *copy = pool_take(read_pool(), (at - start) * 3 + 8);
        size_t length = 0;
        for (const char *from = start; from < at;) {
            if (*from != '\\')
                copy[length++] = *from++;
            else if (from[1] == '\n')
                from += 2;
            else
                from = read_escape(from + 1, at, copy, &length);
        }
        *string = (struct text){ copy, length };
    }
    return after;
}

static const char *read_address(const char *at, const char *end, struct text *address) {
    while (at < end && is_blank(*at))
        at++;
    const char *start = at;
    while (at < end && *at != ')')
        at += *at == '\\' && at + 1 < end ? 2 : 1;
    const char *stop = at;
    while (stop > start && is_blank(stop[-1]))
        stop--;
    *address = (struct text){ start, stop - start };
    return at + (at < end);
}

struct tokens css_tokens(const char *at, size_t length) {
    LIST(struct token) list = { 0 };
    const char *end = at + length;
    int space = 0;
    page_steps(length);
    while (at < end) {
        if (is_blank(*at)) {
            space = 1;
            at++;
            continue;
        }
        if (*at == '/' && at + 1 < end && at[1] == '*') {
            for (at += 2; at < end && !(*at == '*' && at + 1 < end && at[1] == '/');)
                at++;
            at += at + 1 < end ? 2 : 1;
            continue;
        }
        struct token *t = &ADD(&list);
        struct text text = { 0 };
        t->space = space;
        space = 0;
        const char c = *at, next = at + 1 < end ? at[1] : 0, after = at + 2 < end ? at[2] : 0;
        if (is_digit(c) || (c == '.' && is_digit(next)) || ((c == '+' || c == '-') && (is_digit(next) || (next == '.' && is_digit(after))))) {
            t->number = read_float(&at, end);
            t->kind = NUMBER;
            if (at < end && *at == '%') {
                t->kind = PERCENT;
                at++;
            } else if (starts_name(at, end)) {
                at = read_name(at, end, &text);
                t->kind = SIZED;
                t->name = word_small(text.at, text.length);
            }
        } else if (starts_name(at, end)) {
            at = read_name(at, end, &text);
            t->text = text.at;
            t->length = text.length;
            t->name = text.length > 2 && text.at[0] == '-' && text.at[1] == '-' ? word_of(text.at, text.length) : word_small(text.at, text.length);
            t->kind = NAME;
            if (at < end && *at == '(') {
                t->kind = FUNCTION;
                const char *inside = ++at;
                while (inside < end && is_blank(*inside))
                    inside++;
                if (t->name == W_url && inside < end && *inside != '"' && *inside != '\'') {
                    at = read_address(at, end, &text);
                    t->kind = ADDRESS;
                    t->text = css_address(text.at, &text.length);
                    t->length = text.length;
                }
            }
        } else if (c == '"' || c == '\'') {
            at = read_string(at, end, &text);
            t->kind = STRING;
            if (list.count > 1 && t[-1].kind == FUNCTION && t[-1].name == W_url)
                text.at = css_address(text.at, &text.length);
            t->text = text.at;
            t->length = text.length;
        } else if (c == '#' && (in_name(next) || next == '\\')) {
            at = read_name(at + 1, end, &text);
            t->kind = HASH;
            t->text = text.at;
            t->length = text.length;
        } else if (c == '@' && starts_name(at + 1, end)) {
            at = read_name(at + 1, end, &text);
            t->kind = AT;
            t->name = word_small(text.at, text.length);
        } else {
            t->kind = c == '(' || c == '[' || c == '{' ? OPEN_ : c == ')' || c == ']' || c == '}' ? CLOSE : MARK;
            t->name = (uint8_t)c;
            at++;
            if (c == '<' && end - at >= 3 && !memcmp(at, "!--", 3)) {  // old pages hide their styles in a comment
                at += 3;
                list.count--;
            } else if (c == '-' && end - at >= 2 && at[0] == '-' && at[1] == '>') {
                at += 2;
                list.count--;
            }
        }
    }
    struct token *copy = pool_take(read_pool(), (list.count + 1) * sizeof *copy);
    if (list.count)
        memcpy(copy, list.items, list.count * sizeof *copy);
    struct tokens tokens = { copy, copy + list.count };
    free(list.items);
    css_match(&tokens);
    return tokens;
}

// Counts how many tokens are in each bracket. One that never closes goes on until the end.
void css_match(struct tokens *tokens) {
    struct token *start = (struct token *)tokens->at, *end = (struct token *)tokens->end;
    LIST(struct token *) open = { 0 };
    for (struct token *t = start; t < end; t++) {
        if (t->kind == FUNCTION || t->kind == OPEN_) {
            ADD(&open) = t;
        } else if (t->kind == CLOSE) {
            size_t i = open.count;
            while (i) {
                const struct token *o = open.items[--i];
                const char closes = o->kind == FUNCTION || o->name == '(' ? ')' : o->name == '[' ? ']' : '}';
                if (closes == (char)t->name)
                    break;
                if (o->kind == OPEN_ && o->name == '{')  // only a } ends a rule
                    i = 0;
            }
            if (open.count && i < open.count) {
                const struct token *o = open.items[i];
                const char closes = o->kind == FUNCTION || o->name == '(' ? ')' : o->name == '[' ? ']' : '}';
                if (closes != (char)t->name)
                    continue;
                for (; open.count > i; open.count--)
                    open.items[open.count - 1]->length = t - open.items[open.count - 1] - 1;
            }
        }
    }
    for (size_t i = 0; i < open.count; i++)
        open.items[i]->length = end - open.items[i] - 1;
    free(open.items);
}

// The token after this one, or after all that's in it.
static const struct token *after(const struct token *t, const struct token *end) {
    const struct token *next = t + 1;
    if (t->kind == FUNCTION || t->kind == OPEN_)
        next += t->length + 1;
    return next < end ? next : end;
}

static struct tokens inside(const struct token *t, const struct token *end) {
    const struct token *stop = t + 1 + t->length;
    return (struct tokens){ t + 1 < end ? t + 1 : end, stop < end ? stop : end };
}

static int is_mark(const struct token *t, const struct token *end, char mark) {
    return t < end && t->kind == MARK && t->name == (uint8_t)mark;
}

struct tokens css_split(struct tokens *rest, char mark) {
    struct tokens part = { rest->at, rest->at };
    while (part.end < rest->end && !is_mark(part.end, rest->end, mark))
        part.end = after(part.end, rest->end);
    rest->at = part.end < rest->end ? part.end + 1 : rest->end;
    return part;
}

// Selectors, like nav > a.active:hover
static int read_nth(struct tokens *t, struct test *test) {
    test->step = 0;
    test->offset = 0;
    if (t->at >= t->end)
        return 0;
    if (t->at->kind == NAME && (t->at->name == W_even || t->at->name == W_odd)) {
        test->step = 2;
        test->offset = t->at++->name == W_odd;
        return 1;
    }
    if (t->at->kind == NUMBER) {
        test->offset = t->at++->number;
        return 1;
    }
    int minus_first = is_mark(t->at, t->end, '+');
    t->at += minus_first;
    if (t->at >= t->end || (t->at->kind != SIZED && t->at->kind != NAME))
        return 0;
    // 2n, n, -n, and also 2n-1 and n-1, where the unit has the rest in it
    const char *unit = word_text(t->at->name);
    int sign = 1;
    if (t->at->kind == NAME && *unit == '-') {
        sign = -1;
        unit++;
    }
    if (*unit != 'n')
        return 0;
    test->step = t->at->kind == SIZED ? (int)t->at->number : sign;
    t->at++;
    if (unit[1] == '-' && is_digit(unit[2])) {
        test->offset = -atoi(unit + 2);
        return 1;
    }
    if (unit[1] == '-' && t->at < t->end && t->at->kind == NUMBER) {
        test->offset = -t->at++->number;
        return 1;
    }
    if (unit[1])
        return 0;
    if (t->at < t->end && t->at->kind == NUMBER) {
        test->offset = t->at++->number;
    } else if (is_mark(t->at, t->end, '+') || is_mark(t->at, t->end, '-')) {
        sign = t->at++->name == '-' ? -1 : 1;
        if (t->at >= t->end || t->at->kind != NUMBER)
            return 0;
        test->offset = sign * (int)t->at++->number;
    }
    return 1;
}

struct reading {
    struct selector **parents;   // the selectors around a rule that's in another one. & stands for them
    int parent_count;
    int inner;                   // in :is() and so on, where one that makes no sense doesn't break the others
    int relative;                // in :has(), where it can start with >
};
static struct selector **read_selectors(struct tokens t, int *count, const struct reading *how);

static uint32_t heaviest(struct selector *const *list, int count) {
    uint32_t most = 0;
    for (int i = 0; i < count; i++)
        most = list[i]->weight > most ? list[i]->weight : most;
    return most;
}

static word plain_element(word name) {  // some names have another one, too
    switch (name) {
    case W_before: case W_after: case W_marker: case W_placeholder: case W_first_letter: case W_selection: case W_first_line:
    case W_backdrop:
        return name;
    case W__webkit_input_placeholder: case W__moz_placeholder: case W__ms_input_placeholder:
        return W_placeholder;
    case W__webkit_details_marker:
        return W_marker;
    default:
        return W_none;  // one that this browser doesn't have
    }
}

static int read_state(struct tokens *t, struct test *test, struct selector *selector, const struct reading *how) {
    const struct token *name = t->at;
    const int element = is_mark(name, t->end, ':');
    name += element;
    if (name >= t->end || (name->kind != NAME && name->kind != FUNCTION))
        return 0;
    t->at = after(name, t->end);
    if (element || (name->kind == NAME && (name->name == W_before || name->name == W_after || name->name == W_first_letter || name->name == W_first_line))) {
        selector->pseudo = plain_element(name->name);
        selector->weight++;
        test->kind = selector->pseudo == W_none ? NEVER : ANY_TAG;
        return 1;
    }
    test->name = name->name;
    test->kind = STATE;
    if (name->kind == NAME) {
        static const word known[] = { W_active, W_any_link, W_autofill, W_checked, W_default, W_defined, W_disabled, W_empty, W_enabled, W_first_child,
            W_first_of_type, W_focus, W_focus_visible, W_focus_within, W_hover, W_in_range, W_indeterminate, W_invalid, W_last_child,
            W_last_of_type, W_link, W_modal, W_only_child, W_only_of_type, W_open, W_optional, W_placeholder_shown, W_popover_open, W_read_only,
            W_read_write, W_required, W_root, W_scope, W_target, W_valid, W_visited, W__webkit_autofill, W__internal_old, W_host, 0 };
        for (const word *k = known; *k; k++)
            if (*k == name->name) {
                selector->weight += 1 << 10;
                return 1;
            }
        return 0;
    }
    struct tokens in = inside(name, t->end);
    switch (name->name) {
    case W_not: case W_is: case W_where: case W_matches: case W__webkit_any: case W__moz_any: case W_has: {
        struct reading inner = { how->parents, how->parent_count, name->name != W_not && name->name != W_has, name->name == W_has };
        test->kind = LIST_;
        test->list = read_selectors(in, &test->count, &inner);
        if (!test->list)
            return 0;
        if (name->name != W_where)
            selector->weight += heaviest(test->list, test->count);
        if (name->name != W_not && name->name != W_has)
            test->name = W_is;
        return 1;
    }
    case W_nth_child: case W_nth_last_child: case W_nth_of_type: case W_nth_last_of_type:
        test->kind = NTH;
        selector->weight += 1 << 10;
        if (!read_nth(&in, test))
            return 0;
        if (in.at < in.end && in.at->kind == NAME && in.at->name == W_of) {
            in.at++;
            const struct reading inner = { how->parents, how->parent_count, 0, 0 };
            test->list = read_selectors(in, &test->count, &inner);
            selector->weight += test->list ? heaviest(test->list, test->count) : 0;
            return test->list != NULL;
        }
        return in.at >= in.end;
    case W_lang: case W_dir:
        selector->weight += 1 << 10;
        test->value = in.at < in.end ? in.at->text : NULL;
        test->length = in.at < in.end && (in.at->kind == NAME || in.at->kind == STRING) ? in.at->length : 0;
        return test->length > 0;
    case W_host:
        test->kind = NEVER;
        return 1;
    default:
        return 0;
    }
}

static int read_attribute(const struct token *t, const struct token *end, struct test *test) {
    struct tokens in = inside(t, end);
    if (in.at < in.end && (is_mark(in.at, in.end, '*') || is_mark(in.at + 1, in.end, '|')) && !is_mark(in.at + 2, in.end, '='))
        in.at += is_mark(in.at, in.end, '*') ? 2 : 0;
    if (in.at >= in.end || in.at->kind != NAME)
        return 0;
    test->kind = ATTRIBUTE;
    test->name = in.at->name;
    if (test->name >= WORD_COUNT)
        test->name = word_small(in.at->text, in.at->length);
    if (++in.at >= in.end)
        return 1;
    test->how = in.at->kind == MARK ? in.at->name : 0;
    if (test->how != '=' && !is_mark(++in.at, in.end, '='))
        return 0;
    if (++in.at >= in.end || (in.at->kind != STRING && in.at->kind != NAME))
        return 0;
    test->value = in.at->text;
    test->length = in.at->length;
    static const word any_case[] = { W_type, W_align, W_valign, W_dir, W_lang, W_rel, W_media, W_method, W_checked, W_disabled, 0 };
    for (const word *a = any_case; *a; a++)
        test->any_case |= *a == test->name;
    if (++in.at < in.end && in.at->kind == NAME)
        test->any_case = in.at->length == 1 && (*in.at->text | 32) == 'i';
    return 1;
}

static int read_compound(struct tokens *t, struct compound *c, struct selector *selector, const struct reading *how) {
    LIST(struct test) tests = { 0 };
    int good = 1, first = 1;
    for (; good && t->at < t->end && (first || !t->at->space); first = 0) {
        const struct token *at = t->at;
        struct test test = { 0 };
        if (!first && (is_mark(at, t->end, '>') || is_mark(at, t->end, '+') || is_mark(at, t->end, '~')))
            break;
        if (at->kind == NAME || is_mark(at, t->end, '*')) {
            if (!first)
                break;
            if (is_mark(at + 1, t->end, '|') && !is_mark(at + 2, t->end, '|')) {  // the namespace doesn't matter here
                t->at += 2;
                at = t->at;
                if (at >= t->end || (at->kind != NAME && !is_mark(at, t->end, '*')))
                    good = 0;
            }
            if (good && at->kind == NAME) {
                test.kind = TAG;
                test.name = at->name;
                selector->weight++;
            }
            t->at++;
        } else if (at->kind == HASH) {
            test.kind = ID;
            test.name = word_of(at->text, at->length);
            selector->weight += 1 << 20;
            t->at++;
        } else if (is_mark(at, t->end, '.')) {
            good = at + 1 < t->end && at[1].kind == NAME;
            test.kind = CLASS;
            test.name = good ? word_of(at[1].text, at[1].length) : 0;
            selector->weight += 1 << 10;
            t->at += 2;
        } else if (is_mark(at, t->end, ':')) {
            t->at++;
            good = read_state(t, &test, selector, how);
        } else if (at->kind == OPEN_ && at->name == '[') {
            good = read_attribute(at, t->end, &test);
            selector->weight += 1 << 10;
            t->at = after(at, t->end);
        } else if (is_mark(at, t->end, '&')) {
            test.kind = how->parent_count ? LIST_ : STATE;
            test.name = how->parent_count ? W_is : W_scope;
            test.list = how->parents;
            test.count = how->parent_count;
            selector->weight += how->parent_count ? heaviest(how->parents, how->parent_count) : 0;
            t->at++;
        } else {
            good = 0;
        }
        if (good)
            ADD(&tests) = test;
    }
    c->count = tests.count;
    c->tests = pool_take(read_pool(), tests.count * sizeof *c->tests + 1);
    if (tests.count)
        memcpy(c->tests, tests.items, tests.count * sizeof *c->tests);
    free(tests.items);
    return good && c->count;
}

static uint32_t name_hash(int kind, word name) {
    return (name * 2654435761u ^ kind * 40503u) | 1;
}

static struct selector *read_selector(struct tokens t, const struct reading *how) {
    struct selector *selector = pool_take(read_pool(), sizeof *selector);
    LIST(struct compound) list = { 0 };
    int good = t.at < t.end, joint = 0, uses_parent = 0;
    for (const struct token *a = t.at; a < t.end; a++)
        uses_parent |= is_mark(a, t.end, '&');
    if (how->relative || (how->parent_count && !uses_parent && !how->inner)) {  // it's in the part that it belongs to
        struct test *test = pool_take(read_pool(), sizeof *test);
        *test = how->relative ? (struct test){ .kind = STATE, .name = W_scope }
                              : (struct test){ .kind = LIST_, .name = W_is, .list = how->parents, .count = how->parent_count };
        ADD(&list) = (struct compound){ 0, 1, test };
        if (!how->relative)
            selector->weight += heaviest(how->parents, how->parent_count);
        joint = ' ';
    }
    while (good && t.at < t.end) {
        if (is_mark(t.at, t.end, '>') || is_mark(t.at, t.end, '+') || is_mark(t.at, t.end, '~')) {
            good = list.count && (joint == ' ' || !joint) && t.at + 1 < t.end;
            joint = t.at++->name;
        } else if (list.count && !joint) {
            joint = ' ';
        }
        struct compound c = { .joint = joint };
        good = good && t.at < t.end && !selector->pseudo && read_compound(&t, &c, selector, how);
        if (good)
            ADD(&list) = c;
        joint = 0;
    }
    if (good && list.count) {
        selector->count = list.count;
        selector->compounds = pool_take(read_pool(), list.count * sizeof *selector->compounds);
        for (size_t i = 0; i < list.count; i++)
            selector->compounds[i] = list.items[list.count - 1 - i];
        int around = 0, up = 0;
        for (int i = 0; i + 1 < selector->count; i++) {
            up = selector->compounds[i].joint == ' ' || selector->compounds[i].joint == '>';
            const struct compound *c = &selector->compounds[i + 1];
            for (int j = 0; up && j < c->count && around < 4; j++)
                if (c->tests[j].kind == CLASS || c->tests[j].kind == ID || c->tests[j].kind == TAG)
                    selector->around[around++] = name_hash(c->tests[j].kind, c->tests[j].name);
        }
    }
    free(list.items);
    return good && selector->count ? selector : NULL;
}

static struct selector **read_selectors(struct tokens t, int *count, const struct reading *how) {
    static int FLEETING depth;
    LIST(struct selector *) list = { 0 };
    int good = depth < 20;
    depth++;
    while (good && t.at < t.end) {
        struct selector *s = read_selector(css_split(&t, ','), how);
        if (s)
            ADD(&list) = s;
        else if (!how->inner)
            good = 0;
    }
    depth--;
    struct selector **result = NULL;
    if (good && (list.count || how->inner)) {
        result = pool_take(read_pool(), list.count * sizeof *result + 1);
        if (list.count)
            memcpy(result, list.items, list.count * sizeof *result);
    }
    *count = list.count;
    free(list.items);
    return result;
}

struct selector **css_selectors(struct tokens tokens, int *count) {
    return read_selectors(tokens, count, &(struct reading){ 0 });
}

// Questions about the window, like (min-width: 600px).
static float pixels(const struct token *t) {
    if (t->kind == NUMBER)
        return t->number;
    if (t->kind != SIZED)
        return NOTHING;
    switch (t->name) {
    case W_em: case W_rem:
        return t->number * 16;
    case W_ex: case W_ch:
        return t->number * 8;
    case W_cm:
        return t->number * 96 / 2.54f;
    case W_mm:
        return t->number * 96 / 25.4f;
    case W_in: case W_dppx: case W_x:
        return t->number * (t->name == W_in ? 96 : 1);
    case W_pt:
        return t->number * 96 / 72;
    case W_pc:
        return t->number * 16;
    case W_dpi:
        return t->number / 96;
    case W_dpcm:
        return t->number * 2.54f / 96;
    case W_vw:
        return t->number * screen.wide / 100;
    case W_vh:
        return t->number * screen.high / 100;
    default:
        return t->number;
    }
}

static float value_in(struct tokens t) {
    if (t.at >= t.end)
        return NOTHING;
    if (t.end - t.at >= 3 && is_mark(t.at + 1, t.end, '/') && t.at[2].number)
        return t.at->number / t.at[2].number;
    if (t.at->kind == FUNCTION && t.at->name == W_calc) {  // shortcut: only plus and minus, use style.c's calc() when a page needs more
        float sum = 0, sign = 1;
        struct tokens in = inside(t.at, t.end);
        for (; in.at < in.end; in.at++) {
            if (in.at->kind == MARK)
                sign = in.at->name == '-' ? -1 : 1;
            else
                sum += sign * pixels(in.at);
        }
        return sum;
    }
    return pixels(t.at);
}

static float feature(word name) {
    switch (name) {
    case W_width: case W_device_width:
        return screen.wide;
    case W_height: case W_device_height:
        return screen.high;
    case W_aspect_ratio:
        return screen.wide / screen.high;
    case W_resolution: case W__webkit_min_device_pixel_ratio:
        return 1;
    case W_color:
        return 8;
    case W_monochrome: case W_grid:
        return 0;
    default:
        return NOTHING;
    }
}

static int is_feature(word name, word value) {
    switch (name) {
    case W_orientation:
        return value == (screen.wide >= screen.high ? W_landscape : W_portrait);
    case W_prefers_color_scheme:
        return value == (screen.dark ? W_dark : W_light);
    case W_prefers_reduced_motion:  // nothing moves here, and pages that know that show everything at once
        return value == W_reduce;
    case W_prefers_contrast: case W_prefers_reduced_transparency: case W_prefers_reduced_data:
        return value == W_no_preference;
    case W_hover: case W_any_hover:
        return value == W_hover;
    case W_pointer: case W_any_pointer:
        return value == W_fine;
    case W_scripting:
        return value == (screen.no_scripts ? W_none : W_enabled);
    case W_forced_colors: case W_inverted_colors:
        return value == W_none;
    case W_update:
        return value == W_fast;
    case W_display_mode:
        return value == W_browser;
    case W_color_gamut:
        return value == W_srgb;
    case W_dynamic_range:
        return value == W_standard;
    case W_overflow_block: case W_overflow_inline:
        return value == W_scroll;
    default:
        return 0;
    }
}

static int is_true_alone(word name) {
    const float number = feature(name);
    return number != NOTHING ? number != 0
           : name == W_hover || name == W_any_hover || name == W_pointer || name == W_any_pointer || name == W_prefers_reduced_motion
             || name == W_update || name == W_prefers_color_scheme || name == W_overflow_block || name == W_overflow_inline;
}

static int compare(float a, const struct token *mark, const struct token *end, float b, int *used) {
    const int equal = is_mark(mark + 1, end, '=');
    *used = 1 + equal;
    if (a == NOTHING || b == NOTHING)
        return 0;
    return mark->name == '<' ? (equal ? a <= b : a < b) : mark->name == '>' ? (equal ? a >= b : a > b) : a == b;
}

static int media_feature(struct tokens t) {
    if (t.at >= t.end)
        return 0;
    const struct token *first = t.at;
    if (first->kind == NAME && first + 1 == t.end)
        return is_true_alone(first->name);
    if (first->kind == NAME && is_mark(first + 1, t.end, ':')) {
        const struct tokens value = { first + 2, t.end };
        const char *name = word_text(first->name);
        const int least = !strncmp(name, "min-", 4), most = !strncmp(name, "max-", 4);
        if (first->name == W__webkit_min_device_pixel_ratio || first->name == W_min__moz_device_pixel_ratio)
            return value_in(value) <= 1;
        if (first->name == W__webkit_max_device_pixel_ratio)
            return value_in(value) >= 1;
        const float is = feature(least || most ? word_of(name + 4, strlen(name) - 4) : first->name), number = value_in(value);
        if (is == NOTHING)
            return value.at < value.end && value.at->kind == NAME && is_feature(first->name, value.at->name);
        return number != NOTHING && (least ? is >= number : most ? is <= number : is == number);
    }
    // 400px <= width <= 700px
    int good = 1, used = 0;
    float left = NOTHING;
    struct tokens piece = t;
    while (piece.at < t.end) {
        const struct token *end = piece.at;
        while (end < t.end && !(end->kind == MARK && (end->name == '<' || end->name == '>' || end->name == '=')))
            end = after(end, t.end);
        const struct tokens value = { piece.at, end };
        const float right = value.at < value.end && value.at->kind == NAME ? feature(value.at->name) : value_in(value);
        if (piece.at != t.at)
            good &= compare(left, piece.at - used, t.end, right, &used);
        left = right;
        if (end >= t.end)
            break;
        used = 1 + is_mark(end + 1, t.end, '=');
        piece.at = end + used;
    }
    return good;
}

typedef int question(struct tokens);
static int condition(struct tokens t, question *ask) {  // with and, or and not
    int result = -1, no = 0, either = 0;
    for (; t.at < t.end; t.at = after(t.at, t.end)) {
        int is;
        if (t.at->kind == NAME && t.at->name == W_not) {
            no = 1;
            continue;
        } else if (t.at->kind == NAME && t.at->name == W_and) {
            continue;
        } else if (t.at->kind == NAME && t.at->name == W_or) {
            either = 1;
            continue;
        } else if (t.at->kind == NAME) {
            if (t.at->name == W_only)
                continue;
            is = t.at->name == W_all || t.at->name == W_screen;
        } else if (t.at->kind == OPEN_ && t.at->name == '(') {
            const struct tokens in = inside(t.at, t.end);
            const int nested = in.at < in.end && ((in.at->kind == OPEN_ && in.at->name == '(') || in.at->kind == FUNCTION
                                                  || (in.at->kind == NAME && in.at->name == W_not));
            is = nested && !(ask == media_feature && in.at->kind == FUNCTION) ? condition(in, ask) : ask(in);
        } else if (t.at->kind == FUNCTION && t.at->name == W_selector) {
            int count;
            is = css_selectors(inside(t.at, t.end), &count) != NULL;
        } else {
            is = 0;
        }
        is ^= no;
        no = 0;
        result = result < 0 ? is : either ? result | is : result & is;
    }
    return result != 0;
}

int css_media(struct tokens t) {
    if (t.at >= t.end)
        return 1;
    while (t.at < t.end) {
        const struct tokens one = css_split(&t, ',');
        // "not" at the start stands for all that follows it
        const int no = one.end - one.at > 1 && one.at->kind == NAME && one.at->name == W_not && one.at[1].kind == NAME;
        if (condition((struct tokens){ one.at + no, one.end }, media_feature) ^ no)
            return 1;
    }
    return 0;
}

// Layers count in the order in which they came up first, and those without one count more. Inside of another layer, their
// names have a dot.
static int layer_of(word outer, const struct token *name, const struct token *end, word *full) {
    char text[256];
    size_t length = 0;
    static int without_name;
    if (outer) {
        length = word_length(outer) < 200 ? word_length(outer) : 200;
        memcpy(text, word_text(outer), length);
        text[length++] = '.';
    }
    if (name >= end)
        text[length++] = '0' + ++without_name % 10, text[length++] = ' ', text[length++] = '0' + without_name / 10 % 10;
    for (; name < end; name++) {
        const char *part = name->kind == NAME ? name->text : ".";
        const size_t size = name->kind == NAME ? name->length : 1;
        if (length + size < sizeof text) {
            memcpy(text + length, part, size);
            length += size;
        }
    }
    *full = word_of(text, length);
    for (int i = 0; i < rules.layer_count; i++)
        if (rules.layers[i].name == *full)
            return i;
    if (rules.layer_count == sizeof rules.layers / sizeof *rules.layers)
        return rules.layer_count - 1;
    rules.layers[rules.layer_count].name = *full;
    return rules.layer_count++;
}

struct place {                   // what's around a rule
    int origin;
    int layer;                   // or -1
    word layer_name;
    struct selector **parents;
    int parent_count;
};

static uint64_t order_of(const struct place *place, uint32_t weight) {
    const uint64_t layer = place->layer < 0 ? 1023 : place->layer;
    return (uint64_t)place->origin << 62 | layer << 52 | (uint64_t)(weight & 0x3fffffff) << 22 | (rules.rule_count++ & 0x3fffff);
}

static void add_rule(struct selector *selector, const struct body *body, const struct place *place) {
    struct rule *rule = pool_take(read_pool(), sizeof *rule), **list = &rules.others;
    const struct compound *last = &selector->compounds[0];
    const struct test *best = NULL;
    for (int i = 0; i < last->count; i++) {
        const struct test *t = &last->tests[i];
        if (t->kind == NEVER)
            return;
        if ((t->kind == ID || t->kind == CLASS || t->kind == TAG) && (!best || (t->kind == ID && best->kind != ID) || best->kind == TAG))
            best = t;
    }
    if (best)
        list = &rules.by_name[name_hash(best->kind, best->name) >> 8 & (PLACES - 1)];
    *rule = (struct rule){ selector, body, order_of(place, selector->weight), *list };
    *list = rule;
}

static struct declaration *read_declaration(struct tokens t) {
    const struct token *name = t.at;
    if (name >= t.end || name->kind != NAME || !is_mark(name + 1, t.end, ':'))
        return NULL;
    struct declaration *d = pool_take(read_pool(), sizeof *d);
    d->property = name->name;
    d->value = (struct tokens){ name + 2, t.end };
    for (const struct token *a = d->value.at; a < d->value.end; a++) {
        d->has_var |= a->kind == FUNCTION && a->name == W_var;
        if (is_mark(a, t.end, '!') && a + 2 == t.end && a[1].kind == NAME && same(a[1].text, a[1].length, "important")) {
            d->important = 1;
            d->value.end = a;
        }
    }
    return d;
}

static void read_rules(struct tokens t, const struct place *place, void *list);
typedef LIST(struct declaration) declarations;

static struct body *keep_body(declarations *list) {
    struct body *body = pool_take(read_pool(), sizeof *body);
    body->items = pool_take(read_pool(), list->count * sizeof *body->items + 1);
    body->count = list->count;
    for (size_t i = 0; i < list->count; i++) {
        const struct declaration *d = &list->items[i];
        body->items[i] = *d;
        body->important += d->important;
        body->custom += d->property >= WORD_COUNT && word_text(d->property)[0] == '-' && word_text(d->property)[1] == '-';
    }
    list->count = 0;
    return body;
}

const struct body *css_body(const char *text, size_t length) {
    declarations list = { 0 };
    struct tokens t = css_tokens(text, length);
    while (t.at < t.end) {
        const struct declaration *d = read_declaration(css_split(&t, ';'));
        if (d)
            ADD(&list) = *d;
    }
    const struct body *body = keep_body(&list);
    free(list.items);
    return body;
}

static void read_font(struct tokens t) {
    struct face *face = pool_take(read_pool(), sizeof *face);
    face->weight = 400;
    while (t.at < t.end) {
        const struct declaration *d = read_declaration(css_split(&t, ';'));
        if (!d || d->value.at >= d->value.end)
            continue;
        const struct token *v = d->value.at;
        if (d->property == W_font_family)
            face->family = v->kind == STRING || v->kind == NAME ? word_small(v->text, v->length) : 0;
        if (d->property == W_font_weight)
            face->weight = v->kind == NUMBER ? v->number : v->name == W_bold ? 700 : 400;
        if (d->property == W_font_style)
            face->italic = v->name == W_italic || v->name == W_oblique;
        for (const struct token *a = v; d->property == W_src && a < d->value.end && !face->address; a++) {
            const struct token *address = a->kind == FUNCTION && a->name == W_url ? a + 1 : a->kind == ADDRESS ? a : NULL;
            if (address && address->length > 5) {
                face->address = address->text;
                face->length = address->length;
            }
        }
    }
    face->next = css_faces;
    css_faces = face;
}

static void read_frames(struct tokens prelude, struct tokens t) {
    struct frames *f = pool_take(read_pool(), sizeof *f);
    f->name = prelude.at < prelude.end ? prelude.at->kind == STRING ? word_small(prelude.at->text, prelude.at->length) : prelude.at->name : 0;
    while (t.at < t.end) {
        const struct token *open = t.at;
        int last = 0;
        for (; open < t.end && !(open->kind == OPEN_ && open->name == '{'); open = after(open, t.end))
            last |= (open->kind == NAME && open->name == W_to) || (open->kind == PERCENT && open->number == 100);
        if (open >= t.end)
            break;
        struct tokens in = inside(open, t.end);
        declarations list = { 0 };
        while (last && in.at < in.end) {
            const struct declaration *d = read_declaration(css_split(&in, ';'));
            if (d)
                ADD(&list) = *d;
        }
        if (last)
            f->last = keep_body(&list);
        free(list.items);
        t.at = after(open, t.end);
    }
    f->next = rules.frames;
    rules.frames = f;
}

const struct frames *css_frames(word name) {
    const struct frames *f = rules.frames;
    while (f && f->name != name)
        f = f->next;
    return f;
}

const struct custom *css_custom(word name) {
    const struct custom *c = rules.customs;
    while (c && c->name != name)
        c = c->next;
    return c;
}

static void read_property(struct tokens prelude, struct tokens t) {
    while (prelude.at < prelude.end && t.at < t.end) {
        const struct declaration *d = read_declaration(css_split(&t, ';'));
        if (!d || d->property != W_initial_value)
            continue;
        struct custom *c = pool_take(read_pool(), sizeof *c);
        *c = (struct custom){ prelude.at->name, d->value, rules.customs };
        rules.customs = c;
    }
}

static void read_import(struct tokens t) {
    if (t.at >= t.end)
        return;
    const struct token *address = t.at->kind == FUNCTION ? t.at + 1 : t.at;
    t.at = after(t.at, t.end);
    while (t.at < t.end && ((t.at->kind == NAME && t.at->name == W_layer) || (t.at->kind == FUNCTION && (t.at->name == W_layer || t.at->name == W_supports))))
        t.at = after(t.at, t.end);
    if (css_media(t))
        ADD(&css_imports) = (struct tokens){ address, address + 1 };
}

static int supports(struct tokens t) {
    return css_can(t);
}

int css_supports(struct tokens t) { return condition(t, supports); }

static void at_rule(word name, struct tokens prelude, struct tokens body, int has_body, const struct place *place, void *list) {
    struct place inner = *place;
    switch (name) {
    case W_media:
        if (css_media(prelude))
            read_rules(body, place, list);
        break;
    case W_supports:
        if (condition(prelude, supports))
            read_rules(body, place, list);
        break;
    case W_layer:
        if (has_body) {
            inner.layer = layer_of(place->layer_name, prelude.at, prelude.end, &inner.layer_name);
            read_rules(body, &inner, list);
        }
        while (!has_body && prelude.at < prelude.end) {
            const struct tokens one = css_split(&prelude, ',');
            layer_of(place->layer_name, one.at, one.end, &inner.layer_name);
        }
        break;
    case W_font_face:
        read_font(body);
        break;
    case W_keyframes: case W__webkit_keyframes:
        read_frames(prelude, body);
        break;
    case W_property:
        read_property(prelude, body);
        break;
    default:  // the others aren't for this browser
        break;
    }
}

// Inside of a rule, `body` takes the declarations. They can be between other rules there.
static void read_rules(struct tokens t, const struct place *place, void *list) {
    declarations *body = list;
    static int FLEETING depth;
    if (depth > 30)
        return;
    depth++;
    while (t.at < t.end) {
        const struct token *start = t.at, *at = start;
        if (is_mark(start, t.end, ';') || start->kind == CLOSE) {
            t.at++;
            continue;
        }
        // Up to the { of a rule, or to the ; after a declaration.
        while (at < t.end && !(at->kind == OPEN_ && at->name == '{') && !is_mark(at, t.end, ';'))
            at = after(at, t.end);
        const int has_body = at < t.end && at->kind == OPEN_;
        const struct tokens prelude = { start, at }, in = has_body ? inside(at, t.end) : (struct tokens){ at, at };
        t.at = at < t.end ? after(at, t.end) : t.end;
        if (start->kind == AT) {
            at_rule(start->name, (struct tokens){ start + 1, at }, in, has_body, place, list);
            continue;
        }
        const int custom = start->kind == NAME && is_mark(start + 1, at, ':') && start->length > 2 && start->text[0] == '-' && start->text[1] == '-';
        if (!has_body || custom) {
            if (custom && has_body) {  // --name: { ... } is a value, too
                t.at = start;
                const struct declaration *d = read_declaration(css_split(&t, ';'));
                if (d && body)
                    ADD(body) = *d;
                continue;
            }
            const struct declaration *d = body ? read_declaration(prelude) : NULL;
            if (d)
                ADD(body) = *d;
            continue;
        }
        struct place inner = *place;
        const struct reading how = { place->parents, place->parent_count, 0, 0 };
        inner.parents = read_selectors(prelude, &inner.parent_count, &how);
        if (!inner.parents)
            continue;
        declarations own = { 0 };
        read_rules(in, &inner, &own);
        const struct body *kept = keep_body(&own);
        for (int i = 0; kept->count && i < inner.parent_count; i++)
            add_rule(inner.parents[i], kept, place);
        free(own.items);
    }
    // Declarations in @media that's inside of a rule belong to that rule.
    depth--;
}

void css_start(void) {
    memset(&rules, 0, sizeof rules);
    css_faces = NULL;
    css_imports.count = 0;
}

void css_aside(int is_drawing) {
    static struct rules kept;
    static struct face *faces;
    if (is_drawing) {
        kept = rules, faces = css_faces;
        css_start();
    } else {
        rules = kept, css_faces = faces;
    }
}

// They can only be at the start. Most style sheets don't have any.
void css_look_for_imports(const char *text, size_t length) {
    css_imports.count = 0;
    if (!memmem(text, length, "@import", 7))
        return;
    struct tokens t = css_tokens(text, length);
    while (t.at < t.end && t.at->kind == AT) {
        const word name = t.at->name;
        struct tokens one = css_split(&t, ';');
        one.at++;
        if (name == W_import)
            read_import(one);
        else if (name != W_layer && name != word_of("charset", 7))
            return;
    }
}

void css_add(const char *text, size_t length, int origin) {
    const struct place place = { .origin = origin, .layer = -1 };
    read_rules(css_tokens(text, length), &place, NULL);
}

// Which rules are for a part. The names of everything around it are in here, so that most rules are a quick no.
static uint16_t FLEETING around[4096];

static void count_names(const struct node *n, int by) {
    around[name_hash(TAG, n->name) >> 12 & 4095] += by;
    if (n->id)
        around[name_hash(ID, n->id) >> 12 & 4095] += by;
    for (int i = 0; i < n->class_count; i++)
        around[name_hash(CLASS, n->classes[i]) >> 12 & 4095] += by;
}

void css_enter(const struct node *node) {
    count_names(node, 1);
}

void css_leave(const struct node *node) {
    count_names(node, -1);
}

static int has_class(const struct node *n, word name) {
    for (int i = 0; i < n->class_count; i++)
        if (n->classes[i] == name)
            return 1;
    return 0;
}

static int has_text(const char *value, size_t length, const struct test *t) {
    const size_t size = t->length;
    int (*differ)(const char *, const char *, size_t) = t->any_case ? strncasecmp : strncmp;
    switch (t->how) {
    case '=':
        return length == size && !differ(value, t->value, size);
    case '^':
        return size && length >= size && !differ(value, t->value, size);
    case '$':
        return size && length >= size && !differ(value + length - size, t->value, size);
    case '*':
        for (size_t i = 0; size && i + size <= length; i++)
            if (!differ(value + i, t->value, size))
                return 1;
        return 0;
    case '|':
        return length >= size && !differ(value, t->value, size) && (length == size || value[size] == '-');
    case '~':
        for (size_t i = 0; size && i + size <= length; i++)
            if ((!i || is_blank(value[i - 1])) && !differ(value + i, t->value, size) && (i + size == length || is_blank(value[i + size])))
                return 1;
        return 0;
    default:
        return 1;
    }
}

static struct node *element_before(const struct node *n) {
    do
        n = n->before;
    while (n && n->kind != ELEMENT);
    return (struct node *)n;
}

static struct node *element_after(const struct node *n) {
    do
        n = n->after;
    while (n && n->kind != ELEMENT);
    return (struct node *)n;
}

static int in_list(const struct test *t, struct node *n) {
    for (int i = 0; i < t->count; i++)
        if (css_matches(t->list[i], n))
            return 1;
    return 0;
}

static int is_nth(const struct test *t, struct node *n) {
    const int backwards = t->name == W_nth_last_child || t->name == W_nth_last_of_type;
    const int of_type = t->name == W_nth_of_type || t->name == W_nth_last_of_type;
    int place = 1;
    if (t->list && !in_list(t, n))
        return 0;
    for (struct node *o = backwards ? element_after(n) : element_before(n); o; o = backwards ? element_after(o) : element_before(o))
        place += of_type ? o->name == n->name && o->space == n->space : t->list ? in_list(t, o) : 1;
    page_steps(place / 8);
    const int left = place - t->offset;
    return t->step ? left % t->step == 0 && left / t->step >= 0 : left == 0;
}

static int is_only(const struct node *n, word name) {
    const int first = name != W_last_child && name != W_last_of_type, last = name != W_first_child && name != W_first_of_type;
    const int of_type = name == W_first_of_type || name == W_last_of_type || name == W_only_of_type;
    for (int side = 0; side < 2; side++)
        for (const struct node *o = (side ? last : first) ? side ? element_after(n) : element_before(n) : NULL; o;
             o = side ? element_after(o) : element_before(o))
            if (!of_type || (o->name == n->name && o->space == n->space))
                return 0;
    return 1;
}

static int has_language(const struct node *n, const struct test *t) {
    for (; n; n = n->parent) {
        const char *value = n->kind == ELEMENT ? node_value(n, W_lang) : NULL;
        const struct test range = { .how = '|', .any_case = 1, .value = t->value, .length = t->length };
        if (value)
            return has_text(value, strlen(value), &range);
    }
    return 0;
}

static int is_empty_input(struct node *n) {
    n->state = (n->state & ~IS_EMPTY) | TEXT_MATTERS | (field_is_empty(n) ? IS_EMPTY : 0);
    return n->state & IS_EMPTY;
}

static int can_hint(const struct node *n) {
    return (node_is(n, W_input) || node_is(n, W_textarea)) && node_has(n, W_placeholder);
}

static int has_state(const struct test *t, struct node *n) {
    const int is_control = field_is(n), is_off = is_control && field_is_off(n);
    const int can_type = (node_is(n, W_input) || node_is(n, W_textarea)) && !node_has(n, W_readonly) && !is_off;
    switch (t->name) {
    case W_hover:
        n->state |= HOVER_MATTERS;
        return n->state & HOVERED;
    case W_link: case W_any_link:
        return n->space == HTML && (n->name == W_a || n->name == W_area) && node_has(n, W_href) && (t->name == W_any_link || !(n->state & VISITED));
    case W_visited:
        return n->state & VISITED;
    case W_root:
        return n->parent && n->parent->kind == DOCUMENT;
    case W_scope:
        return n->parent && n->parent->kind == DOCUMENT;
    case W__internal_old:        // only the style sheet of the browser uses this
        return page_age == OLD;
    case W_first_child: case W_last_child: case W_only_child: case W_first_of_type: case W_last_of_type: case W_only_of_type:
        return is_only(n, t->name);
    case W_empty:
        for (const struct node *c = n->first; c; c = c->after)
            if (c->kind == ELEMENT || (c->kind == TEXT && c->length))
                return 0;
        return 1;
    case W_checked:
        return n->state & CHECKED;
    case W_modal: case W_popover_open:
        return n->state & IS_ABOVE && (t->name == W_modal) == node_is(n, W_dialog);
    case W_defined:
        return n->space != HTML || n->state & IS_CUSTOM || !strchr(word_text(n->name), '-');
    case W_disabled:
        return is_off;
    case W_enabled:
        return is_control && !is_off;
    case W_read_write:
        return can_type;
    case W_read_only:
        return !can_type;
    case W_required:
        return is_control && node_has(n, W_required);
    case W_optional:
        return is_control && !node_has(n, W_required);
    case W_valid:
        return is_control && !(node_has(n, W_required) && is_empty_input(n));
    case W_invalid:
        return is_control && node_has(n, W_required) && is_empty_input(n);
    case W_placeholder_shown:
        return can_hint(n) && is_empty_input(n);
    case W_open:
        return node_has(n, W_open);
    case W_focus: case W_focus_visible:
        n->state |= FOCUS_MATTERS;
        return n->state & (t->name == W_focus ? FOCUSED : FOCUS_SEEN);
    case W_focus_within:
        n->state |= FOCUS_IN_MATTERS;
        return n->state & FOCUS_IN;
    case W_lang:
        return has_language(n, t);
    case W_dir:
        for (const struct node *p = n; p; p = p->parent)
            if (p->kind == ELEMENT && node_value(p, W_dir))
                return same(node_value(p, W_dir), strlen(node_value(p, W_dir)), t->length == 3 && (*t->value | 32) == 'r' ? "rtl" : "ltr");
        return (*t->value | 32) == 'l';
    default:
        return 0;
    }
}

// :has(...) looks the other way: whether something in this part, or after it, matches.
struct node *css_scope;
static int has_match(const struct test *t, struct node *n) {
    struct node *before = css_scope;
    int found = 0;
    css_scope = n;
    for (int i = 0; !found && i < t->count; i++) {
        const struct selector *s = t->list[i];
        const int beside = s->count > 1 && (s->compounds[s->count - 2].joint == '+' || s->compounds[s->count - 2].joint == '~');
        const struct node *top = beside ? n->parent : n;
        for (struct node *o = beside ? n->after : n->first; o && !found; o = node_next(o, top)) {
            page_steps(1);
            found = o->kind == ELEMENT && css_matches(s, o);
        }
    }
    css_scope = before;
    return found;
}

static int passes(const struct test *t, struct node *n) {
    switch (t->kind) {
    case ANY_TAG:
        return 1;
    case TAG:
        return n->name == t->name;
    case ID:
        return n->id == t->name;
    case CLASS:
        return has_class(n, t->name);
    case ATTRIBUTE:
        for (int i = 0; i < n->attribute_count; i++)
            if (n->attributes[i].name == t->name)
                return has_text(n->attributes[i].value, n->attributes[i].length, t);
        return 0;
    case STATE:
        return t->name == W_scope && css_scope ? n == css_scope : has_state(t, n);
    case NTH:
        return is_nth(t, n);
    case LIST_:
        return t->name == W_has ? has_match(t, n) : in_list(t, n) != (t->name == W_not);
    default:
        return 0;
    }
}

static int matches_from(const struct selector *s, int at, struct node *n) {
    const struct compound *c = &s->compounds[at];
    for (int i = 0; i < c->count; i++)
        if (!passes(&c->tests[i], n))
            return 0;
    if (at + 1 == s->count)
        return 1;
    page_steps(1);
    switch (c->joint) {
    case '>':
        return n->parent && n->parent->kind == ELEMENT && matches_from(s, at + 1, n->parent);
    case '+':
        n = element_before(n);
        return n && matches_from(s, at + 1, n);
    case '~':
        while ((n = element_before(n)))
            if (matches_from(s, at + 1, n))
                return 1;
        return 0;
    default:
        while ((n = n->parent) && n->kind == ELEMENT)
            if (matches_from(s, at + 1, n))
                return 1;
        return 0;
    }
}

int css_matches(const struct selector *selector, struct node *node) {
    return matches_from(selector, 0, node);
}

static LIST(struct match) found;

static void look_in(const struct rule *rule, struct node *n, word pseudo) {
    for (; rule; rule = rule->next) {
        const struct selector *s = rule->selector;
        if (s->pseudo != pseudo)
            continue;
        int possible = 1;
        for (int i = 0; i < 4 && s->around[i]; i++)
            possible &= around[s->around[i] >> 12 & 4095] != 0;
        if (possible && css_matches(s, n))
            ADD(&found).rule = rule;
    }
}

static int weaker(const void *a, const void *b) {
    const uint64_t x = ((const struct match *)a)->rule->order, y = ((const struct match *)b)->rule->order;
    return x < y ? -1 : x > y;
}

size_t css_find(struct node *n, word pseudo, struct match **matches) {
    uint32_t seen[64];
    int count = 0;
    found.count = 0;
    look_in(rules.others, n, pseudo);
    for (int i = -2; i < n->class_count; i++) {
        const word name = i == -2 ? n->name : i == -1 ? n->id : n->classes[i];
        const uint32_t place = name_hash(i == -2 ? TAG : i == -1 ? ID : CLASS, name) >> 8 & (PLACES - 1);
        int known = !name;
        for (int j = 0; j < count; j++)
            known |= seen[j] == place;
        if (known)
            continue;
        if (count < 64)
            seen[count++] = place;
        look_in(rules.by_name[place], n, pseudo);
    }
    if (found.count > 1)
        qsort(found.items, found.count, sizeof *found.items, weaker);
    *matches = found.items;
    return found.count;
}
