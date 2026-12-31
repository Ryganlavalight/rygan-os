// Reads style sheets, and finds the rules for a part of the page.
#define _GNU_SOURCE
#include "css.h"
#include <stdio.h>

struct screen screen = { .wide = 1280, .high = 720 };
typeof(css_imports) css_imports;
word css_target;
int css_asks_for_target;

struct rule {
    const struct asks *asks;     // NULL if it always counts
    const struct selector *selector;
    const struct body *body;
    int layer;                   // which one of its sheet, or -1
    struct rule *next;
};
struct sheet {
    struct sheet *next;          // with the same hash
    struct chunk *memory;        // everything is in there, even this
    int users;                   // how many scopes have it
    const char *text, *base;     // what it was read from, and the address that its links go by
    size_t length;
    struct screen screen;        // what it was read for
    struct rule *rules, **last;
    struct frames *frames;
    struct custom *customs;
    struct face *faces, **last_face;
    LIST(word) layers;           // in the order in which they came up
};
static struct sheet *sheets[256];
static struct sheet *reads;      // the one that's being read

// How strong a rule is in there: its layer, its weight and its place, so that comparing this is enough.
struct entry { const struct rule *rule; uint64_t order; struct entry *next; };
struct scope {
    struct scope *next;
    struct chunk *memory;
    int users;
    struct sheet **sheets;
    int count;
    struct entry **by_name, *others;  // the ones with the same id, class or tag at the end of their selector are in one list
    struct entry *hosts, *slotted, *parts;  // those for the part that has this inside, for what its slots show, and for insides of what's in here
    uint32_t places;             // how many such lists there are, a power of 2
    struct frames *frames;
    struct custom *customs;
    const struct face **faces;
    int face_count;
};
static struct scope *scopes, *browser_rules, *page_rules;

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
    if (at < end && *at == '\n') {
        *string = (struct text){ 0 };
        return at;
    }
    const char *after = at + (at < end);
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
            t->kind = text.at ? STRING : MARK;
            t->name = text.at ? 0 : '\n';
            if (list.count > 1 && t[-1].kind == FUNCTION && t[-1].name == W_url)
                text.at = css_address(text.at, &text.length);
            t->text = text.at;
            t->length = text.length;
        } else if (c == '#' && (in_name(next) || next == '\\')) {
            t->name = starts_name(at + 1, end);  // 1 if it can be an id, and not only a color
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
    int is_single;               // it's only about one part, like in :host(a.b)
    struct selector **parents;   // the selectors around a rule that's in another one. & stands for them
    int parent_count;
    int is_inside;               // of other brackets, where it can't be about ::before and the like
    int forgives;                // in :is() and so on, where one that makes no sense doesn't break the others
    int relative;                // in :has(), where it can start with >
};
static struct selector **read_selectors(struct tokens t, int *count, const struct reading *how);

static uint32_t heaviest(struct selector *const *list, int count) {
    uint32_t most = 0;
    for (int i = 0; i < count; i++)
        most = list[i]->weight > most ? list[i]->weight : most;
    return most;
}

// What web browsers know. If there's anything else in the selectors of a rule, the whole rule doesn't count.
static const char known_states[] = "active active-view-transition any-link autofill buffering checked corner-present current default defined disabled double-button empty enabled end "
    "first-child first-of-type focus focus-visible focus-within fullscreen future horizontal host hover in-range increment indeterminate invalid last-child last-of-type link modal "
    "muted no-button only-child only-of-type open optional out-of-range past paused picture-in-picture placeholder-shown playing popover-open read-only read-write required root scope "
    "seeking single-button stalled start target target-current user-invalid user-valid valid vertical visited volume-locked window-inactive xr-overlay -webkit-any-link -webkit-autofill "
    "-webkit-drag -webkit-full-page-media -webkit-full-screen -webkit-full-screen-ancestor -internal-old";
static const char tree_states[] = "root empty first-child last-child only-child first-of-type last-of-type only-of-type scope host nth-child nth-last-child nth-of-type nth-last-of-type has";
static const char known_elements[] = "backdrop checkmark column cue details-content file-selector-button grammar-error picker-icon scroll-marker scroll-marker-group search-text "
    "spelling-error target-text view-transition";
static const char known_functions[] = "cue highlight picker scroll-button view-transition-group view-transition-image-pair view-transition-new view-transition-old";

static word plain_element(const struct token *t) {  // W_NONE if nobody knows it, and W_none if only this browser doesn't
    const char *name = word_text(t->name);
    switch (t->kind == NAME ? t->name : W_NONE) {
    case W_before: case W_after: case W_marker: case W_placeholder: case W_first_letter: case W_selection: case W_first_line: case W_backdrop:
    case W__webkit_scrollbar:
        return t->name;
    case W__webkit_input_placeholder:
        return W_placeholder;
    case W__webkit_details_marker:
        return W_marker;
    default:
        return t->kind == NAME ? !strncmp(name, "-webkit-", 8) || is_listed(known_elements, name) ? W_none : W_NONE : is_listed(known_functions, name) ? W_none : W_NONE;
    }
}

// Behind ::before and the like, there's hardly anything a page can still ask for.
static int can_follow(const struct selector *s, const struct token *t, const struct token *end) {
    if (!s->pseudo && !s->across)
        return 1;
    if (!is_mark(t, end, ':'))
        return 0;
    const int is_element = is_mark(t + 1, end, ':');
    const struct token *name = t + 1 + is_element;
    if (name >= end || (name->kind != NAME && name->kind != FUNCTION) || is_listed(tree_states, word_text(name->name)))
        return 0;
    return is_element || name->name == W_before || name->name == W_after ? !s->pseudo || ((s->pseudo == W_before || s->pseudo == W_after) && name->name == W_marker)
           : s->pseudo ? s->pseudo == W_none || s->pseudo == W__webkit_scrollbar : s->across == PART;
}

static int read_one(struct tokens in, struct test *test, struct selector *selector) {  // what's in :host() or ::slotted()
    test->list = read_selectors(in, &test->count, &(struct reading){ .is_single = 1, .is_inside = 1 });
    selector->weight += test->list ? test->list[0]->weight : 0;
    return test->list && test->count == 1;
}

static int read_parts(struct tokens in, struct test *test, struct selector *selector) {
    word *names = pool_take(read_pool(), (in.end - in.at) * sizeof *names + 1);
    test->kind = selector->across = PART;
    test->names = names;
    selector->weight++;
    for (; in.at < in.end && in.at->kind == NAME; in.at++)
        names[test->count++] = word_of(in.at->text, in.at->length);
    return test->count && in.at >= in.end;
}

static int read_state(struct tokens *t, struct test *test, struct selector *selector, const struct reading *how) {
    const struct token *name = t->at;
    const int element = is_mark(name, t->end, ':');
    name += element;
    if (name >= t->end || (name->kind != NAME && name->kind != FUNCTION))
        return 0;
    t->at = after(name, t->end);
    if (element && name->kind == FUNCTION && !selector->across && name->name == W_slotted) {
        test->kind = selector->across = SLOTTED;
        selector->weight++;
        return read_one(inside(name, t->end), test, selector);
    }
    if (element && name->kind == FUNCTION && !selector->across && name->name == W_part)
        return read_parts(inside(name, t->end), test, selector);
    if (element || (name->kind == NAME && (name->name == W_before || name->name == W_after || name->name == W_first_letter || name->name == W_first_line))) {
        test->kind = selector->pseudo || plain_element(name) == W_none ? NEVER : ALWAYS;
        selector->pseudo = plain_element(name);
        selector->weight++;
        return selector->pseudo != W_NONE;
    }
    test->name = name->name;
    test->kind = name->kind == NAME && name->name == W_host ? HOST : STATE;
    if (name->kind == NAME) {
        selector->weight += 1 << 10;
        css_asks_for_target |= name->name == W_target;
        return is_listed(known_states, word_text(name->name));
    }
    struct tokens in = inside(name, t->end);
    switch (name->name) {
    case W_not: case W_is: case W_where: case W__webkit_any: case W_has: {
        struct reading inner = { .parents = how->parents, .parent_count = how->parent_count, .is_inside = 1,
                                 .forgives = name->name != W_not && name->name != W_has, .relative = name->name == W_has };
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
        if (in.at < in.end && in.at->kind == NAME && in.at->name == W_of && (name->name == W_nth_child || name->name == W_nth_last_child)) {
            in.at++;
            const struct reading inner = { .parents = how->parents, .parent_count = how->parent_count, .is_inside = 1 };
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
    case W_state:                // shortcut: nothing ever has one, until ElementInternals.states can tell them
        test->kind = NEVER;
        selector->weight += 1 << 10;
        return in.at < in.end && in.at->kind == NAME;
    case W_host: case W_host_context:
        test->kind = HOST;
        selector->weight += 1 << 10;
        return read_one(in, test, selector);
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
    if (test->how != '=' && !(test->how && strchr("~|^$*", test->how) && is_mark(++in.at, in.end, '=')))
        return 0;
    if (++in.at >= in.end || (in.at->kind != STRING && in.at->kind != NAME))
        return 0;
    test->value = in.at->text;
    test->length = in.at->length;
    static const word any_case[] = { W_type, W_align, W_valign, W_dir, W_lang, W_rel, W_media, W_method, W_checked, W_disabled, 0 };
    for (const word *a = any_case; *a; a++)
        test->any_case |= *a == test->name;
    if (++in.at >= in.end)
        return 1;
    test->any_case = 1;
    return in.at->kind == NAME && in.at->length == 1 && (*in.at->text | 32) == 'i' && in.at + 1 >= in.end;
}

static int read_compound(struct tokens *t, struct compound *c, struct selector *selector, const struct reading *how) {
    LIST(struct test) tests = { 0 };
    int good = 1, first = 1;
    for (; good && t->at < t->end && (first || !t->at->space); first = 0) {
        const struct token *at = t->at;
        struct test test = { 0 };
        if (!first && (is_mark(at, t->end, '>') || is_mark(at, t->end, '+') || is_mark(at, t->end, '~')))
            break;
        if (!can_follow(selector, at, t->end)) {
            good = 0;
            break;
        }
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
            good = at->name;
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
    if (how->relative || (how->parent_count && !uses_parent && !how->forgives)) {  // it's in the part that it belongs to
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
        good = good && t.at < t.end && !selector->pseudo && !selector->across && !(how->is_single && list.count) && read_compound(&t, &c, selector, how);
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
    return good && selector->count && !(how->is_inside && (selector->pseudo || selector->across)) ? selector : NULL;
}

static struct selector **read_selectors(struct tokens t, int *count, const struct reading *how) {
    static int FLEETING depth;
    LIST(struct selector *) list = { 0 };
    int good = depth < 20 && (how->forgives || !(t.at < t.end && is_mark(t.end - 1, t.end, ',')));
    depth++;
    while (good && t.at < t.end) {
        struct selector *s = read_selector(css_split(&t, ','), how);
        if (s)
            ADD(&list) = s;
        else if (!how->forgives)
            good = 0;
    }
    depth--;
    struct selector **result = NULL;
    if (good && (list.count || how->forgives)) {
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
static const struct room *asked;     // the part that a @container is about, or NULL for questions about the window
static int asks_nonsense;            // for something that no part has. Then none of its rules count

static float pixels(const struct token *t) {
    if (t->kind == NUMBER)
        return t->number;
    if (t->kind != SIZED)
        return NOTHING;
    switch (t->name) {
    case W_em: case W_rem:
        return t->number * (!asked ? 16 : t->name == W_em ? asked->font_size : root_font_size);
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
    if (asked)
        return name == W_width || name == W_inline_size ? asked->wide : name == W_height || name == W_block_size ? asked->high
               : name == W_aspect_ratio ? asked->wide / max2(asked->high, 0.01f) : NOTHING;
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
    if (asked)
        return name == W_orientation && value == (asked->wide > asked->high ? W_landscape : W_portrait);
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
    return number != NOTHING ? number != 0 : asked ? name == W_orientation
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
        asks_nonsense |= is == NOTHING && first->name != W_orientation;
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
        } else if (t.at->kind == FUNCTION && t.at->name == W_style && asked) {
            is = style_says(asked->style, inside(t.at, t.end));
        } else {
            is = 0;
            asks_nonsense |= t.at->kind != FUNCTION || t.at->name != W_scroll_state;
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

int css_is_true(const struct asks *a, const struct room *room) {
    asked = room;
    asks_nonsense = 0;
    const int is = condition(a->tokens, media_feature);
    asked = NULL;
    return is && !asks_nonsense;
}

static const struct asks *read_asks(struct tokens t, const struct asks *around) {
    static const word wide[] = { W_width, W_inline_size, W_min_width, W_max_width, W_min_inline_size, W_max_inline_size, 0 };
    static const word high[] = { W_height, W_block_size, W_min_height, W_max_height, W_min_block_size, W_max_block_size, W_aspect_ratio, W_min_aspect_ratio,
                                 W_max_aspect_ratio, W_orientation, 0 };
    struct asks *a = pool_take(read_pool(), sizeof *a);
    a->around = around;
    if (t.at < t.end && t.at->kind == NAME && t.at->name != W_not) {
        a->name = word_of(t.at->text, t.at->length);  // these can have big letters
        t.at++;
    }
    a->tokens = t;
    for (const struct token *i = t.at; i < t.end; i++)
        for (int k = 0; k < 10 && i->kind == NAME; k++) {
            a->is_wide |= k < 6 && wide[k] == i->name;
            a->is_high |= high[k] == i->name;
        }
    return a;
}

// Inside of another layer, their names have a dot.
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
        length += sprintf(text + length, " %d", ++without_name);
    for (; name < end; name++) {
        const char *part = name->kind == NAME ? name->text : ".";
        const size_t size = name->kind == NAME ? name->length : 1;
        if (length + size < sizeof text) {
            memcpy(text + length, part, size);
            length += size;
        }
    }
    *full = word_of(text, length);
    for (size_t i = 0; i < reads->layers.count; i++)
        if (reads->layers.items[i] == *full)
            return i;
    ADD(&reads->layers) = *full;
    return reads->layers.count - 1;
}

struct place {                   // what's around a rule
    const struct asks *asks;
    int layer;                   // or -1
    word layer_name;
    struct selector **parents;
    int parent_count;
};

static void add_rule(struct selector *selector, const struct body *body, const struct place *place) {
    for (int i = 0; i < selector->compounds->count; i++)
        if (selector->compounds->tests[i].kind == NEVER)
            return;
    struct rule *rule = pool_take(read_pool(), sizeof *rule);
    *rule = (struct rule){ place->asks, selector, body, place->layer, NULL };
    *reads->last = rule;
    reads->last = &rule->next;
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
        if (is_mark(a, t.end, '\n'))  // a text that doesn't end
            return NULL;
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

static void add_declarations(declarations *list, const struct place *place) {  // those that a rule has up to here
    if (!list || !list->count)
        return;
    const struct body *body = keep_body(list);
    for (int i = 0; i < place->parent_count; i++)
        add_rule(place->parents[i], body, place);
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

static void read_frames(struct tokens prelude, struct tokens t) {
    struct frames *f = pool_take(read_pool(), sizeof *f);
    f->name = prelude.at < prelude.end ? word_of(prelude.at->text, prelude.at->length) : 0;  // these can have big letters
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
    f->next = reads->frames;
    reads->frames = f;
}

static void read_property(struct tokens prelude, struct tokens t) {
    while (prelude.at < prelude.end && t.at < t.end) {
        const struct declaration *d = read_declaration(css_split(&t, ';'));
        if (!d || d->property != W_initial_value)
            continue;
        struct custom *c = pool_take(read_pool(), sizeof *c);
        *c = (struct custom){ prelude.at->name, d->value, reads->customs };
        reads->customs = c;
    }
}

word css_family(struct tokens t) {  // names with blanks don't need quotes
    char name[200];
    size_t length = 0;
    for (const struct token *a = t.at; a < t.end; a++) {
        if ((a->kind != STRING || t.end - t.at > 1) && a->kind != NAME)
            return 0;
        if (length && length < sizeof name)
            name[length++] = ' ';
        const size_t size = a->length < sizeof name - length ? a->length : sizeof name - length;
        memcpy(name + length, a->text, size);
        length += size;
    }
    return word_small(name, length);
}

// "U+0-7F, U+26??". Tokens can't tell what that was, so this reads the text itself.
static void read_ranges(const char *at, struct face *f) {
    LIST(uint32_t) list = { 0 };
    while (small(*at) == 'u' && at[1] == '+') {
        uint32_t from = 0, to = 0;
        for (at += 2; is_digit(*at) || (small(*at) >= 'a' && small(*at) <= 'f') || *at == '?'; at++) {
            const uint32_t digit = is_digit(*at) ? *at - '0' : *at == '?' ? 0 : small(*at) - 'a' + 10;
            from = from << 4 | digit, to = to << 4 | (*at == '?' ? 15 : digit);
        }
        if (*at == '-')
            for (to = 0, at++; is_digit(*at) || (small(*at) >= 'a' && small(*at) <= 'f'); at++)
                to = to << 4 | (is_digit(*at) ? *at - '0' : small(*at) - 'a' + 10);
        ADD(&list) = from;
        ADD(&list) = to;
        while (is_blank(*at) || *at == ',')
            at++;
    }
    f->range_count = list.count / 2;
    f->ranges = pool_take(read_pool(), list.count * sizeof *list.items + 1);
    if (list.count)
        memcpy((void *)f->ranges, list.items, list.count * sizeof *list.items);
    free(list.items);
}

static float weight_of(const struct token *t) { return t->kind == NUMBER ? t->number : t->name == W_bold ? 700 : 400; }

static void read_face(struct tokens t) {
    struct face *f = pool_take(read_pool(), sizeof *f);
    *f = (struct face){ .all = t, .weight = { 400, 400 }, .is_open = 1, .scale = 1, .up = NOTHING, .down = NOTHING, .gap = NOTHING };
    while (t.at < t.end) {
        const struct declaration *d = read_declaration(css_split(&t, ';'));
        if (!d || d->value.at >= d->value.end)
            continue;
        const struct token *v = d->value.at;
        const float part = v->kind == PERCENT && v->number >= 0 ? v->number / 100 : NOTHING;
        switch (d->property) {
        case W_font_family:
            f->family = css_family(d->value);
            break;
        case W_src:
            f->sources = d->value;
            break;
        case W_font_weight:
            f->weight[0] = min2(weight_of(v), weight_of(d->value.end - 1));
            f->weight[1] = max2(weight_of(v), weight_of(d->value.end - 1));
            f->is_open = 0;
            break;
        case W_font_style:
            f->italic = v->name == W_italic || v->name == W_oblique;
            break;
        case W_font_display:
            f->hides = v->name == W_block;
            break;
        case W_unicode_range:
            if (v->kind == NAME)
                read_ranges(v->text, f);
            break;
        case W_size_adjust:
            f->scale = part > 0 ? part : f->scale;
            break;
        case W_ascent_override:
            f->up = part;
            break;
        case W_descent_override:
            f->down = part;
            break;
        case W_line_gap_override:
            f->gap = part;
            break;
        }
    }
    if (!f->family || !f->sources.at)
        return;
    *reads->last_face = f;
    reads->last_face = &f->next;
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
    case W_container:
        inner.asks = read_asks(prelude, place->asks);
        read_rules(body, &inner, list);
        add_declarations(list, &inner);
        break;
    case W_layer:
        if (has_body) {
            inner.layer = layer_of(place->layer_name, prelude.at, prelude.end, &inner.layer_name);
            read_rules(body, &inner, list);
            add_declarations(list, &inner);
        }
        while (!has_body && prelude.at < prelude.end) {
            const struct tokens one = css_split(&prelude, ',');
            layer_of(place->layer_name, one.at, one.end, &inner.layer_name);
        }
        break;
    case W_keyframes: case W__webkit_keyframes:
        read_frames(prelude, body);
        break;
    case W_property:
        read_property(prelude, body);
        break;
    case W_font_face:
        read_face(body);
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
            add_declarations(body, place);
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
        add_declarations(body, place);
        struct place inner = *place;
        const struct reading how = { .parents = place->parents, .parent_count = place->parent_count };
        inner.parents = read_selectors(prelude, &inner.parent_count, &how);
        if (!inner.parents)
            continue;
        declarations own = { 0 };
        read_rules(in, &inner, &own);  // declarations in @media that's inside of a rule belong to that rule
        add_declarations(&own, &inner);
        free(own.items);
    }
    depth--;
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

static uint64_t hash_of(const char *text, size_t length) {
    uint64_t hash = length, part;
    for (; length >= sizeof part; text += sizeof part, length -= sizeof part) {
        memcpy(&part, text, sizeof part);
        hash = (hash ^ part) * 0x9e3779b97f4a7c15, hash ^= hash >> 32;
    }
    for (; length; text++, length--)
        hash = (hash ^ (uint8_t)*text) * 0x9e3779b97f4a7c15, hash ^= hash >> 32;
    return hash;
}

struct sheet *css_sheet(const char *text, size_t length, const char *base, int stays) {
    struct sheet **place = &sheets[hash_of(text, length) % (sizeof sheets / sizeof *sheets)];
    for (struct sheet *s = *place; s; s = s->next)
        if (s->length == length && !memcmp(&s->screen, &screen, sizeof screen) && !strcmp(s->base, base) && (s->text == text || !memcmp(s->text, text, length)))
            return s;
    struct chunk *memory = chunk_new(length * 4 + 4096), *before = read_into(memory);
    struct sheet *s = pool_take(&memory->pool, sizeof *s), *outer = reads;
    *s = (struct sheet){ .next = *place, .memory = memory, .text = stays ? text : pool_copy(&memory->pool, text, length), .length = length,
                         .base = pool_copy(&memory->pool, base, strlen(base)), .screen = screen, .last = &s->rules, .last_face = &s->faces };
    *place = reads = s;
    read_rules(css_tokens(s->text, length), &(struct place){ .layer = -1 }, NULL);
    reads = outer;
    read_into(before);
    return s;
}

static void sheet_leave(struct sheet *s) {
    if (--s->users)
        return;
    struct sheet **at = &sheets[hash_of(s->text, s->length) % (sizeof sheets / sizeof *sheets)];
    while (*at != s)
        at = &(*at)->next;
    *at = s->next;
    free(s->layers.items);
    chunk_leave(s->memory);      // it stays until nothing looks like that any more
}

// The first layer in which this one is, or that it is itself.
static int first_layer(const word *all, const char *name, size_t length) {
    for (int i = 0;; i++)
        if (!strncmp(word_text(all[i]), name, length) && (!word_text(all[i])[length] || word_text(all[i])[length] == '.'))
            return i;
}

// Layers count in the order in which they came up first. What's in another one counts less than the rest of that.
static int is_weaker_layer(const word *all, word a, word b) {
    const char *x = word_text(a), *y = word_text(b);
    size_t part = 0, i = 0;
    for (; x[i] && x[i] == y[i]; i++)
        part = x[i] == '.' ? i + 1 : part;
    if ((!x[i] && y[i] == '.') || (!y[i] && x[i] == '.'))
        return x[i] == '.';
    return first_layer(all, x, part + strcspn(x + part, ".")) < first_layer(all, y, part + strcspn(y + part, "."));
}

static uint32_t name_place(const struct scope *s, int kind, word name) { return name_hash(kind, name) >> 8 & (s->places - 1); }

static struct entry **list_for(struct scope *s, const struct selector *selector) {
    const struct test *best = NULL;
    for (int i = 0; i < selector->compounds->count; i++) {
        const struct test *t = &selector->compounds->tests[i];
        if ((t->kind == ID || t->kind == CLASS || t->kind == TAG) && (!best || (t->kind == ID && best->kind != ID) || best->kind == TAG))
            best = t;
    }
    return best ? &s->by_name[name_place(s, best->kind, best->name)] : &s->others;
}

static int asks_for_host(const struct compound *c);

static int lists_host(const struct test *t) {
    for (int i = 0; i < t->count; i++)
        if (asks_for_host(t->list[i]->compounds))
            return 1;
    return 0;
}

static int asks_for_host(const struct compound *c) {  // the part that has the inside can only be found by asking for it
    for (int i = 0; i < c->count; i++)
        if (c->tests[i].kind == HOST || (c->tests[i].kind == LIST_ && c->tests[i].name != W_has && lists_host(&c->tests[i])))
            return 1;
    return 0;
}

static void add_entry(struct scope *s, struct entry **list, const struct rule *rule, uint64_t order) {
    struct entry *e = pool_take(&s->memory->pool, sizeof *e);
    *e = (struct entry){ rule, order, *list };
    *list = e;
}

#define NO_LAYER 1023
static void add_rules(struct scope *s, const struct sheet *sheet, const word *layers, size_t layer_count, uint32_t *number) {
    LIST(int) places = { 0 };
    for (size_t i = 0; i < sheet->layers.count; i++) {
        int place = 0;
        for (size_t j = 0; j < layer_count; j++)
            place += layers[j] != sheet->layers.items[i] && is_weaker_layer(layers, layers[j], sheet->layers.items[i]);
        ADD(&places) = place < NO_LAYER ? place : NO_LAYER - 1;
    }
    for (const struct rule *r = sheet->rules; r; r = r->next) {
        const struct selector *selector = r->selector;
        const uint64_t layer = r->layer < 0 ? NO_LAYER : places.items[r->layer];
        const uint64_t order = layer << 51 | (uint64_t)(selector->weight & 0x3fffffff) << 21 | (++*number & 0x1fffff);
        add_entry(s, selector->across == SLOTTED ? &s->slotted : selector->across == PART ? &s->parts : list_for(s, selector), r, order);
        if (!selector->across && asks_for_host(selector->compounds))
            add_entry(s, &s->hosts, r, order);
    }
    free(places.items);
    // The last ones with a name count, so those of this sheet come before all others.
    struct frames *other_frames = s->frames, **last_frames = &s->frames;
    for (const struct frames *f = sheet->frames; f; f = f->next, last_frames = &(*last_frames)->next)
        *(*last_frames = pool_take(&s->memory->pool, sizeof *f)) = *f;
    *last_frames = other_frames;
    struct custom *other_customs = s->customs, **last_customs = &s->customs;
    for (const struct custom *c = sheet->customs; c; c = c->next, last_customs = &(*last_customs)->next)
        *(*last_customs = pool_take(&s->memory->pool, sizeof *c)) = *c;
    *last_customs = other_customs;
    for (const struct face *f = sheet->faces; f; f = f->next)
        s->faces[s->face_count++] = f;
}

struct scope *css_scope_of(struct sheet *const *list, int count) {
    for (struct scope *s = scopes; s; s = s->next)
        if (s->count == count && (!count || !memcmp(s->sheets, list, count * sizeof *list))) {
            s->users++;
            return s;
        }
    int rule_count = 0, face_count = 0;
    LIST(word) layers = { 0 };
    for (int i = 0; i < count; i++) {
        for (const struct rule *r = list[i]->rules; r; r = r->next)
            rule_count++;
        for (const struct face *f = list[i]->faces; f; f = f->next)
            face_count++;
        for (size_t j = 0; j < list[i]->layers.count; j++) {
            size_t known = 0;
            while (known < layers.count && layers.items[known] != list[i]->layers.items[j])
                known++;
            if (known == layers.count)
                ADD(&layers) = list[i]->layers.items[j];
        }
    }
    struct chunk *memory = chunk_new(rule_count * 32 + 1024);
    struct scope *s = pool_take(&memory->pool, sizeof *s);
    *s = (struct scope){ .next = scopes, .memory = memory, .users = 1, .count = count, .places = 16 };
    while (s->places < (uint32_t)rule_count / 2)
        s->places *= 2;
    s->sheets = pool_take(&memory->pool, count * sizeof *list + 1);
    s->by_name = pool_take(&memory->pool, s->places * sizeof *s->by_name);
    s->faces = pool_take(&memory->pool, face_count * sizeof *s->faces + 1);
    uint32_t number = 0;
    for (int i = 0; i < count; i++) {
        s->sheets[i] = list[i];
        list[i]->users++;
        add_rules(s, list[i], layers.items, layers.count, &number);
    }
    free(layers.items);
    return scopes = s;
}

void css_scope_leave(struct scope *s) {
    if (!s || --s->users)
        return;
    struct scope **at = &scopes;
    while (*at != s)
        at = &(*at)->next;
    *at = s->next;
    for (int i = 0; i < s->count; i++)
        sheet_leave(s->sheets[i]);
    chunk_leave(s->memory);
}

void css_use(struct scope *browser, struct scope *page) {
    css_scope_leave(browser_rules);
    css_scope_leave(page_rules);
    browser_rules = browser, page_rules = page;
}

void css_aside(struct scope *drawing) {
    static struct scope *browser, *page;
    if (drawing) {
        browser = browser_rules, page = page_rules;
        browser_rules = NULL, page_rules = drawing;
    } else {
        browser_rules = browser, page_rules = page;
    }
}

void css_forget(void) {
    for (size_t i = 0; i < sizeof sheets / sizeof *sheets; i++)
        for (struct sheet *s = sheets[i]; s; s = s->next)
            free(s->layers.items);
    memset(sheets, 0, sizeof sheets);
    scopes = browser_rules = page_rules = NULL;
    css_asks_for_target = 0;
    reads = NULL;
}

const struct custom *css_custom(word name) {
    const struct custom *c = page_rules ? page_rules->customs : NULL;
    while (c && c->name != name)
        c = c->next;
    return c;
}

const struct face *const *css_faces(const struct scope *rules, int *count) {
    rules = rules ? rules : page_rules;
    *count = rules ? rules->face_count : 0;
    return rules ? rules->faces : NULL;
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
    case W_link: case W_any_link: case W__webkit_any_link:
        return n->space == HTML && (n->name == W_a || n->name == W_area) && node_has(n, W_href) && (t->name != W_link || !(n->state & VISITED));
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
    case W_target:
        return n->id && n->id == css_target;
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
        return is_control && !(n->state & IS_WRONG) && !(node_has(n, W_required) && is_empty_input(n));
    case W_invalid:
        return is_control && (n->state & IS_WRONG || (node_has(n, W_required) && is_empty_input(n)));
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
struct node *css_scope, *css_host;
static int has_match(const struct test *t, struct node *n) {
    struct node *before = css_scope, *inside = n == css_host ? node_shadow(n) : NULL;
    int found = 0;
    css_scope = n;
    for (int i = 0; !found && i < t->count; i++) {
        const struct selector *s = t->list[i];
        const int beside = s->count > 1 && (s->compounds[s->count - 2].joint == '+' || s->compounds[s->count - 2].joint == '~');
        const struct node *top = inside ? inside : beside ? n->parent : n;
        for (struct node *o = beside && !inside ? n->after : node_next_seen(top, top); o && !found; o = node_next_seen(o, top)) {
            page_steps(1);
            found = o->kind == ELEMENT && css_matches(s, o);
        }
    }
    css_scope = before;
    return found;
}

// :host(...) and :host-context(...). What's in there is about how the part looks from outside.
static int is_host(const struct test *t, struct node *n) {
    struct node *before = css_host;
    int is = n == css_host;
    css_host = NULL;
    if (is && t->count)
        for (is = 0; n && !is; n = t->name == W_host_context ? n->parent : NULL)
            is = n->kind == ELEMENT && in_list(t, n);
    css_host = before;
    return is;
}

static LIST(word) part_names;    // of the part that css_find() is at, the way they are seen from where the rule is

static int has_parts(const struct test *t) {
    for (int i = 0; i < t->count; i++) {
        size_t known = 0;
        while (known < part_names.count && part_names.items[known] != t->names[i])
            known++;
        if (known == part_names.count)
            return 0;
    }
    return 1;
}

static int passes(const struct test *t, struct node *n) {
    // For the rules of its inside, a part is nothing but :host, and what's in there.
    if (n == css_host && t->kind != HOST && t->kind != ALWAYS && !(t->kind == STATE && t->name == W_scope) && !(t->kind == LIST_ && (t->name != W_not || lists_host(t))))
        return 0;
    switch (t->kind) {
    case ANY_TAG: case ALWAYS:
        return 1;
    case HOST:
        return is_host(t, n);
    case SLOTTED:
        return in_list(t, n);
    case PART:
        return has_parts(t);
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

static struct node *element_around(const struct node *n) {  // from the inside of a part, that's the part itself
    struct node *up = n == css_host ? NULL : n->parent;
    return !up || up->kind == ELEMENT ? up : up->state & IS_SHADOW && up->parent == css_host ? css_host : NULL;
}

static int matches_from(const struct selector *s, int at, struct node *n);

static int matches_around(const struct selector *s, int at, struct node *n) {  // what's to the left of it
    if (at + 1 == s->count)
        return 1;
    page_steps(1);
    switch (s->compounds[at].joint) {
    case '>':
        n = element_around(n);
        return n && matches_from(s, at + 1, n);
    case '+':
        n = element_before(n);
        return n && matches_from(s, at + 1, n);
    case '~':
        while ((n = element_before(n)))
            if (matches_from(s, at + 1, n))
                return 1;
        return 0;
    default:
        while ((n = element_around(n)))
            if (matches_from(s, at + 1, n))
                return 1;
        return 0;
    }
}

static int matches_from(const struct selector *s, int at, struct node *n) {
    const struct compound *c = &s->compounds[at];
    if (n == css_host && n != css_scope && !asks_for_host(c))
        return 0;
    for (int i = 0; i < c->count; i++)
        if (!passes(&c->tests[i], n))
            return 0;
    return matches_around(s, at, n);
}

int css_matches(const struct selector *selector, struct node *node) {
    return !selector->across && matches_from(selector, 0, node);
}

// For ::slotted() and ::part(). What's in front of that is about the slot, or about the part whose inside it is.
static int matches_across(const struct selector *s, struct node *n, struct node *other) {
    const struct compound *c = s->compounds;
    struct node *host = css_host;
    int i = 0, fits = 1;
    for (; fits && c->tests[i].kind != s->across; i++)
        fits = passes(&c->tests[i], other);
    if (!fits || (other == host && !i))
        return 0;
    css_host = NULL;
    for (; fits && i < c->count; i++)
        fits = passes(&c->tests[i], n);
    css_host = host;
    return fits && matches_around(s, 0, other);
}

static LIST(struct match) found;

static void look_in(const struct entry *e, struct node *n, struct node *other, word pseudo, uint64_t rank) {
    for (; e; e = e->next) {
        const struct selector *s = e->rule->selector;
        if (s->pseudo != pseudo)
            continue;
        int possible = 1;
        for (int i = 0; i < 4 && s->around[i]; i++)
            possible &= around[s->around[i] >> 12 & 4095] != 0;
        if (possible && (other ? matches_across(s, n, other) : css_matches(s, n)) && (!e->rule->asks || css_fits(e->rule->asks, n, pseudo)))
            ADD(&found) = (struct match){ e->rule->body, rank << 61 | e->order };
    }
}

static void look_for(const struct scope *s, struct node *n, word pseudo, uint64_t rank) {
    uint32_t seen[64];
    int count = 0;
    if (!s)
        return;
    look_in(s->others, n, NULL, pseudo, rank);
    for (int i = -2; i < n->class_count; i++) {
        const word name = i == -2 ? n->name : i == -1 ? n->id : n->classes[i];
        const uint32_t place = name_place(s, i == -2 ? TAG : i == -1 ? ID : CLASS, name);
        int known = !name;
        for (int j = 0; j < count; j++)
            known |= seen[j] == place;
        if (known)
            continue;
        if (count < 64)
            seen[count++] = place;
        look_in(s->by_name[place], n, NULL, pseudo, rank);
    }
}

static int weaker(const void *a, const void *b) {
    const uint64_t x = ((const struct match *)a)->order, y = ((const struct match *)b)->order;
    return x < y ? -1 : x > y;
}

// Rules in an inside are weaker than those around it. shortcut: that's also so for important ones, where it should be the other
// way around. It only shows when both sides are important.
enum { BY_BROWSER, BY_ITS_INSIDE, BY_DEEPER_SLOT, BY_SLOT, BY_ITS_TREE, BY_TREE_AROUND, BY_OUTER_TREE };

static const struct scope no_rules;
static struct node *inside_of(const struct node *n) {  // the one that it's in, or NULL
    struct node *root = page_insides ? node_root(n) : NULL;
    return root && root->state & IS_SHADOW ? root : NULL;
}

static const struct scope *rules_around(const struct node *n) {  // and css_host is right for them
    const struct node *inside = inside_of(n);
    const struct scope *rules = inside ? inside->rules : page_rules;
    css_host = inside ? inside->parent : NULL;
    return rules ? rules : &no_rules;
}

// exportparts="a, b: c" gives names on to what's around the part that has this inside.
static void pass_on_names(const char *text) {
    typeof(part_names) names = { 0 };
    while (text && *text) {
        const size_t length = strcspn(text, ",");
        const char *end = text + length, *colon = memchr(text, ':', length), *inner = text;
        while (inner < end && is_blank(*inner))
            inner++;
        const char *outer = colon ? colon + 1 : inner;
        while (outer < end && is_blank(*outer))
            outer++;
        const word name = word_of(inner, strcspn(inner, " \t\n\r\f,:"));
        for (size_t i = 0; i < part_names.count; i++)
            if (part_names.items[i] == name)
                ADD(&names) = word_of(outer, strcspn(outer, " \t\n\r\f,:"));
        text = *end ? end + 1 : end;
    }
    free(part_names.items);
    part_names = names;
}

static void look_for_parts(struct node *n, const struct node *inside, const char *names, word pseudo) {  // rules with ::part()
    part_names.count = 0;
    for (size_t length; *(names += strspn(names, " \t\n\r\f")); names += length)
        ADD(&part_names) = word_of(names, length = strcspn(names, " \t\n\r\f"));
    css_host = inside->parent;
    look_in(inside->rules ? inside->rules->parts : NULL, n, inside->parent, pseudo, BY_ITS_TREE);
    for (uint64_t rank = BY_TREE_AROUND; inside && part_names.count; rank = BY_OUTER_TREE) {
        struct node *host = inside->parent;
        look_in(rules_around(host)->parts, n, host, pseudo, rank);
        inside = inside_of(host);
        pass_on_names(node_value(host, W_exportparts));
    }
}

static void look_in_insides(struct node *n, word pseudo) {  // everything that's not in its own tree
    const struct node *own = node_shadow(n), *inside = inside_of(n);
    const char *names = inside ? node_value(n, W_part) : NULL;
    if (own && own->rules) {
        css_host = n;
        look_in(own->rules->hosts, n, NULL, pseudo, BY_ITS_INSIDE);
    }
    uint64_t rank = BY_SLOT;
    for (struct node *slot = n; (slot = slot_of(slot)); rank = BY_DEEPER_SLOT)
        look_in(rules_around(slot)->slotted, n, slot, pseudo, rank);
    if (names)
        look_for_parts(n, inside, names, pseudo);
    css_host = NULL;
}

const struct frames *css_frames(const struct node *n, word name) {
    const struct node *own = node_shadow(n), *slot = slot_of(n), *inside = inside_of(n);
    const struct scope *places[] = { rules_around(n), own ? own->rules : NULL, slot ? rules_around(slot) : NULL, inside ? rules_around(inside->parent) : NULL };
    const struct frames *f = NULL;
    css_host = NULL;
    for (int i = 0; i < 4 && !f; i++)
        for (f = places[i] ? places[i]->frames : NULL; f && f->name != name; f = f->next)
            ;
    return f;
}

size_t css_find(struct node *n, word pseudo, struct match **matches) {
    found.count = 0;
    look_for(browser_rules, n, pseudo, BY_BROWSER);
    look_for(rules_around(n), n, pseudo, BY_ITS_TREE);
    css_host = NULL;
    if (page_insides)
        look_in_insides(n, pseudo);
    if (found.count > 1)
        qsort(found.items, found.count, sizeof *found.items, weaker);
    *matches = found.items;
    return found.count;
}
