// Turns HTML into a tree. Pages are full of mistakes, and the HTML standard says exactly what comes out of each one. This
// does what it says, so that every page has the same parts here as in all other browsers.
#define _GNU_SOURCE
#include "dom.h"
#include "entities.h"
#include <stdio.h>

#define DEEPEST 500              // parts in parts. Chrome has about the same limit

// The tokenizer: cuts the text into tags and what's between them.
struct token {
    enum { START, END, LETTERS, NOTE, KIND, FINISHED } kind;
    word name;
    int closes;                  // like <br/>
    struct attribute *attributes;
    int count, room;
    char *text;
    size_t length;
    const char *public, *system; // from the start of the page, or NULL
    int broken;
};

struct input { char *at, *end; struct input *next; };
struct reader {
    struct page page;
    char *at, *end;
    struct input *behind;        // what comes after that. It's only more than one text if a script has written something
    struct input *stop;          // behind the place where the script that's running now writes, or NULL if it didn't yet
    char *ahead;                 // how far someone has looked for files that will be needed
    struct node *script;         // the one that has just come to its end
    int is_finished;
    int scripts, insides;        // whether there are any, and whether parts can bring their insides, see slots.c
    word raw;                    // everything up to the end of this tag is text
    int raw_codes;               // and has codes like &amp; in it
    struct token token;
    struct node *open[DEEPEST + 64];  // the parts that aren't closed yet
    int depth;
    struct { struct node *node; struct attribute *attributes; int count; } styled[256];  // <b>, <i> and so on, that go on
                                 // behind the end of what they're in. A NULL separates those of a table cell from the others
    int styled_count;
    int mode, mode_before;
    int templates[DEEPEST];      // the modes of the templates that aren't closed yet
    int template_count;
    struct node *head, *form, *context;
    int frames_ok, foster, skip_line;
    LIST(char) table_text;
};
static void step(struct reader *r, struct token *t);

// Characters can be written as a name or a number, like &lt; for a "<". Returns how long that is, or 0 if it isn't one.
static size_t read_code(const char *from, const char *end, int in_attribute, char to[8], int *length) {
    static const uint16_t windows[32] = {
        0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
        0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178,
    };
    const char *at = from + 1;
    if (at < end && *at == '#') {
        const int hex = ++at < end && (*at | 32) == 'x';
        uint32_t c = 0;
        at += hex;
        const char *digits = at;
        for (; at < end && (is_digit(*at) || (hex && is_letter(*at) && (*at | 32) <= 'f')); at++)
            c = c < 0x110000 ? c * (hex ? 16 : 10) + (is_digit(*at) ? *at - '0' : (*at | 32) - 'a' + 10) : c;
        if (at == digits)
            return 0;
        if (!c || c > 0x10ffff || (c >= 0xd800 && c < 0xe000))
            c = 0xfffd;
        else if (c >= 0x80 && c < 0xa0)
            c = windows[c - 0x80];
        *length = write_utf8(to, c);
        return at - from + (at < end && *at == ';');
    }
    while (at < end && (is_letter(*at) || is_digit(*at)) && at - from < 32)
        at++;
    const size_t whole = at - from - 1, closed = at < end && *at == ';';
    for (size_t size = whole; size > 1; size--) {  // without a ; only the old names work, and also at the start of a longer word
        const uint32_t *codes = entity_find(from + 1, size, closed && size == whole);
        if (!codes)
            continue;
        const char next = from + 1 + size < end ? from[1 + size] : 0;
        const int has_end = closed && size == whole;
        if (in_attribute && !has_end && (next == '=' || is_letter(next) || is_digit(next)))
            return 0;
        *length = write_utf8(to, codes[0]);
        if (codes[1])
            *length += write_utf8(to + *length, codes[1]);
        return 1 + size + has_end;
    }
    return 0;
}

// Replaces these codes. The text only gets shorter, except for a few rare names that stay as they are then.
static size_t replace_codes(char *text, size_t length, int in_attribute) {
    char *found = memchr(text, '&', length), *to = found;
    const char *from = found, *end = text + length;
    if (!found)
        return length;
    while (from < end) {
        char letters[8];
        int count = 0;
        const size_t size = *from == '&' ? read_code(from, end, in_attribute, letters, &count) : 0;
        if (size && (size_t)count <= size) {
            memcpy(to, letters, count);
            to += count;
            from += size;
        } else {
            *to++ = *from++;
        }
    }
    return to - text;
}

static char *find_text(char *at, const char *end, const char *what) {
    const size_t length = strlen(what);
    for (; at + length <= end; at++) {
        at = memchr(at, *what, end - at - length + 1);
        if (!at)
            return NULL;
        if (!memcmp(at, what, length))
            return at;
    }
    return NULL;
}

static void read_attributes(struct reader *r, struct token *t) {
    char *at = r->at;
    for (;;) {
        while (at < r->end && (is_blank(*at) || *at == '/')) {
            t->closes = *at == '/' && at + 1 < r->end && at[1] == '>';
            at++;
        }
        if (at >= r->end || *at == '>')
            break;
        char *name = at++;
        while (at < r->end && !is_blank(*at) && *at != '/' && *at != '>' && *at != '=')
            at++;
        const size_t name_length = at - name;
        while (at < r->end && is_blank(*at))
            at++;
        char *value = at;
        size_t length = 0;
        if (at < r->end && *at == '=') {
            for (at++; at < r->end && is_blank(*at);)
                at++;
            const char quote = at < r->end && (*at == '"' || *at == '\'') ? *at++ : 0;
            value = at;
            while (at < r->end && (quote ? *at != quote : !is_blank(*at) && *at != '>'))
                at++;
            length = at - value;
            at += quote && at < r->end;
        }
        const word w = word_small(name, name_length);
        int known = 0;
        for (int i = 0; i < t->count; i++)
            known |= t->attributes[i].name == w;
        if (known || t->count == 1000)
            continue;
        if (t->count == t->room) {
            struct attribute *more = pool_take(read_pool(), (t->room = t->room ? t->room * 2 : 8) * sizeof *more);
            if (t->count)
                memcpy(more, t->attributes, t->count * sizeof *more);
            t->attributes = more;
        }
        char *copy = pool_copy(read_pool(), value, length);
        length = replace_codes(copy, length, 1);
        copy[length] = 0;
        t->attributes[t->count++] = (struct attribute){ .name = w, .value = copy, .length = length };
    }
    r->at = at;
}

static void read_note(struct reader *r, struct token *t, char *start, char *end, char *next) {
    t->kind = NOTE;
    t->text = start;
    t->length = end > start ? end - start : 0;
    r->at = next;
}

// The part at the start of a page that says which HTML it is.
static void read_kind(struct reader *r, struct token *t) {
    char *at = r->at + 9, *end = memchr(at, '>', r->end - at);
    t->kind = KIND;
    t->public = t->system = NULL;
    t->broken = !end;
    end = end ? end : r->end;
    r->at = end < r->end ? end + 1 : end;
    while (at < end && is_blank(*at))
        at++;
    char *name = at;
    while (at < end && !is_blank(*at))
        at++;
    t->name = word_small(name, at - name);
    t->broken |= at == name;
    while (at < end && is_blank(*at))
        at++;
    const int is_public = end - at >= 6 && same(at, 6, "public"), is_system = end - at >= 6 && same(at, 6, "system");
    t->broken |= at < end && !is_public && !is_system;
    at += is_public || is_system ? 6 : 0;
    for (int i = is_system; i < 2 && (is_public || is_system); i++) {
        while (at < end && is_blank(*at))
            at++;
        if (at >= end || (*at != '"' && *at != '\'')) {
            t->broken |= at < end || !i || is_system;
            break;
        }
        char *start = at + 1, *close = memchr(start, *at, end - start);
        t->broken |= !close;
        close = close ? close : end;
        *(i ? &t->system : &t->public) = pool_copy(read_pool(), start, close - start);
        at = close + 1;
    }
}

// The end of a script. It isn't the first </script> if that's in a comment that has its own <script>.
static char *find_raw_end(struct reader *r) {
    const char *name = word_text(r->raw);
    const size_t length = word_length(r->raw);
    int note = 0, inner = 0;
    for (char *at = r->at; at < r->end; at++) {
        if (r->raw == W_script && !note && *at == '<' && r->end - at >= 4 && !memcmp(at, "<!--", 4)) {
            note = 1;
            at += 3;
            if (at + 1 < r->end && (at[1] == '>' || (at + 2 < r->end && at[1] == '-' && at[2] == '>')))
                note = 0;
        } else if (note && *at == '-' && r->end - at >= 3 && !memcmp(at, "-->", 3)) {
            note = inner = 0;
        }
        if (*at != '<')
            continue;
        const int closes = at + 1 < r->end && at[1] == '/';
        const char *after = at + 1 + closes + length;
        if (after > r->end || !same(at + 1 + closes, length, name))
            continue;
        if (after < r->end && !is_blank(*after) && *after != '/' && *after != '>')
            continue;
        if (!closes)
            inner |= note;
        else if (inner)
            inner = 0;
        else if (after < r->end)
            return at;
    }
    return NULL;
}

static void read_token(struct reader *r) {
    struct token *t = &r->token;
    *t = (struct token){ .attributes = NULL };
    page_steps(20);
    if (r->at >= r->end) {
        t->kind = FINISHED;
        return;
    }
    char *at = r->at, *end = r->end;
    if (r->raw) {
        char *close = r->raw == W_plaintext ? NULL : find_raw_end(r);
        close = close ? close : end;
        if (close > at) {
            t->kind = LETTERS;
            t->text = at;
            t->length = r->raw_codes ? replace_codes(at, close - at, 0) : (size_t)(close - at);
            r->at = close;
            return;
        }
        r->raw = W_NONE;
    }
    const struct node *top = r->depth ? r->open[r->depth - 1] : NULL;
    if (*at == '<' && at + 1 < end) {
        const char next = at[1], after = at + 2 < end ? at[2] : 0;
        if (is_letter(next) || (next == '/' && is_letter(after))) {
            t->kind = next == '/' ? END : START;
            char *name = at + 1 + (next == '/');
            for (at = name; at < end && !is_blank(*at) && *at != '/' && *at != '>';)
                at++;
            t->name = word_small(name, at - name);
            r->at = at;
            read_attributes(r, t);
            if (r->at >= end)
                t->kind = FINISHED;  // a tag that never ends isn't one
            r->at += r->at < end;
            return;
        }
        if (end - at >= 4 && !memcmp(at, "<!--", 4)) {
            at += 4;
            if (at < end && *at == '>') {
                read_note(r, t, at, at, at + 1);
            } else if (end - at >= 2 && at[0] == '-' && at[1] == '>') {
                read_note(r, t, at, at, at + 2);
            } else {
                char *close = find_text(at, end, "--"), *stop = end;
                int skip = 0;
                for (; close; close = find_text(close + 1, end, "--")) {
                    skip = close + 2 >= end ? 2 : close[2] == '>' ? 3 : close + 3 < end && close[2] == '!' && close[3] == '>' ? 4
                           : close + 3 == end && close[2] == '!' ? 3 : 0;
                    if (skip)
                        break;
                }
                stop = close ? close : end;
                if (!close && end > at && end[-1] == '-')
                    stop = end - 1;
                read_note(r, t, at, stop, close ? close + skip : end);
            }
            return;
        }
        if (end - at >= 9 && same(at, 9, "<!doctype")) {
            read_kind(r, t);
            return;
        }
        if (top && top->space != HTML && end - at >= 9 && !memcmp(at, "<![CDATA[", 9)) {
            char *close = find_text(at + 9, end, "]]>");
            t->kind = LETTERS;
            t->text = at + 9;
            t->length = (close ? close : end) - t->text;
            r->at = close ? close + 3 : end;
            if (!t->length)
                read_token(r);
            return;
        }
        if (next == '/' && after == '>') {
            r->at = at + 3;
            read_token(r);
            return;
        }
        if (next == '!' || next == '?' || (next == '/' && after)) {
            char *start = at + (next == '?' ? 1 : 2), *close = memchr(start, '>', end - start);
            read_note(r, t, start, close ? close : end, close ? close + 1 : end);
            return;
        }
    }
    char *next = at;
    do {
        next = memchr(next + 1, '<', end - next - 1);
    } while (next && next + 1 < end && !is_letter(next[1]) && next[1] != '/' && next[1] != '!' && next[1] != '?');
    next = next ? next : end;
    t->kind = LETTERS;
    t->text = at;
    t->length = replace_codes(at, next - at, 0);
    r->at = next;
}

// The tree. What a tag does depends on the mode, which is about where in the page we are.
enum { INITIAL, BEFORE_HTML, BEFORE_HEAD, IN_HEAD, IN_HEAD_NOSCRIPT, AFTER_HEAD, IN_BODY, IN_RAW, IN_TABLE, IN_TABLE_TEXT,
       IN_CAPTION, IN_COLUMNS, IN_TABLE_BODY, IN_ROW, IN_CELL, IN_TEMPLATE, AFTER_BODY, IN_FRAMES, AFTER_FRAMES, AFTER_AFTER_BODY,
       AFTER_AFTER_FRAMES };

#define IS(name, ...) is_one(name, (const word[]){ __VA_ARGS__, 0 })
static int is_one(word name, const word *list) {
    for (; *list; list++)
        if (*list == name)
            return 1;
    return 0;
}

static struct node *top(const struct reader *r) {
    return r->open[r->depth - 1];
}

static int is_special(const struct node *n) {
    if (n->space == MATH)
        return IS(n->name, W_mi, W_mo, W_mn, W_ms, W_mtext, W_annotation_xml);
    if (n->space == SVG)
        return IS(n->name, W_foreignobject, W_desc, W_title);
    return IS(n->name, W_address, W_applet, W_area, W_article, W_aside, W_base, W_basefont, W_bgsound, W_blockquote, W_body, W_br,
              W_button, W_caption, W_center, W_col, W_colgroup, W_dd, W_details, W_dir, W_div, W_dl, W_dt, W_embed, W_fieldset,
              W_figcaption, W_figure, W_footer, W_form, W_frame, W_frameset, W_h1, W_h2, W_h3, W_h4, W_h5, W_h6, W_head, W_header,
              W_hgroup, W_hr, W_html, W_iframe, W_img, W_input, W_keygen, W_li, W_link, W_listing, W_main, W_marquee, W_menu,
              W_meta, W_nav, W_noembed, W_noframes, W_noscript, W_object, W_ol, W_p, W_param, W_plaintext, W_pre, W_script,
              W_search, W_section, W_select, W_source, W_style, W_summary, W_table, W_tbody, W_td, W_template, W_textarea, W_tfoot,
              W_th, W_thead, W_title, W_tr, W_track, W_ul, W_wbr, W_xmp);
}

// Whether such a part is open, without leaving the table cell or whatever else it would have to stay in.
enum { ANY_SCOPE, LIST_SCOPE, BUTTON_SCOPE, TABLE_SCOPE };
static int ends_scope(const struct node *n, int kind) {
    if (kind == TABLE_SCOPE)
        return n->space == HTML && IS(n->name, W_html, W_table, W_template);
    if (n->space != HTML)
        return is_special(n);
    return IS(n->name, W_applet, W_caption, W_html, W_table, W_td, W_th, W_marquee, W_object, W_template, W_select)
           || (kind == LIST_SCOPE && IS(n->name, W_ol, W_ul)) || (kind == BUTTON_SCOPE && n->name == W_button);
}

static int in_scope(const struct reader *r, const word *names, int kind) {
    for (int i = r->depth - 1; i >= 0; i--) {
        const struct node *n = r->open[i];
        if (n->space == HTML && is_one(n->name, names))
            return 1;
        if (ends_scope(n, kind))
            return 0;
    }
    return 0;
}
#define IN_SCOPE(kind, ...) in_scope(r, (const word[]){ __VA_ARGS__, 0 }, kind)

static int is_open(const struct reader *r, word name) {
    for (int i = 0; i < r->depth; i++)
        if (r->open[i]->space == HTML && r->open[i]->name == name)
            return 1;
    return 0;
}

static void close_until(struct reader *r, const word *names) {  // and the one with that name, too
    while (r->depth > 1) {
        const struct node *n = r->open[--r->depth];
        if (n->space == HTML && is_one(n->name, names))
            return;
    }
}
#define CLOSE_UNTIL(...) close_until(r, (const word[]){ __VA_ARGS__, 0 })

static void close_implied(struct reader *r, word except) {
    while (r->depth && top(r)->space == HTML && top(r)->name != except
           && IS(top(r)->name, W_dd, W_dt, W_li, W_optgroup, W_option, W_p, W_rb, W_rp, W_rt, W_rtc))
        r->depth--;
}

static void close_all_implied(struct reader *r) {
    while (r->depth && top(r)->space == HTML
           && IS(top(r)->name, W_caption, W_colgroup, W_dd, W_dt, W_li, W_optgroup, W_option, W_p, W_rb, W_rp, W_rt, W_rtc,
                 W_tbody, W_td, W_tfoot, W_th, W_thead, W_tr))
        r->depth--;
}

static void close_p(struct reader *r) {
    if (!IN_SCOPE(BUTTON_SCOPE, W_p))
        return;
    close_implied(r, W_p);
    CLOSE_UNTIL(W_p);
}

// What's in a table but not in a cell goes in front of the table.
struct spot { struct node *parent, *before; };
static struct spot spot_in(struct reader *r, struct node *target) {
    if (r->foster && target->space == HTML && IS(target->name, W_table, W_tbody, W_tfoot, W_thead, W_tr)) {
        for (int i = r->depth - 1; i >= 0; i--) {
            struct node *n = r->open[i];
            if (n->space == HTML && n->name == W_template)
                return (struct spot){ n->kind == FRAGMENT ? n : n->first, NULL };
            if (node_is(n, W_table))
                return n->parent ? (struct spot){ n->parent, n } : (struct spot){ r->open[i - 1], NULL };
        }
        return (struct spot){ r->open[0], NULL };
    }
    if (node_is(target, W_template) && target->first)
        return (struct spot){ target->first, NULL };
    return (struct spot){ target, NULL };
}

void (*html_came)(struct node *node);

static void put_at(struct spot spot, struct node *node) {
    node_put(spot.parent, spot.before, node);
    if (html_came)
        html_came(node);
}

static void put_new(struct reader *r, struct node *node, struct node *target) {
    struct spot spot = spot_in(r, target);
    if (r->depth >= DEEPEST && spot.parent->parent && node->kind == ELEMENT)
        spot = (struct spot){ spot.parent->parent, NULL };
    put_at(spot, node);
}

static struct attribute *copy_list(const struct attribute *list, int count) {
    struct attribute *copy = pool_take(read_pool(), count * sizeof *copy + 1);
    if (count)
        memcpy(copy, list, count * sizeof *copy);
    return copy;
}

static struct node *make_element(word name, int space, struct attribute *attributes, int count) {
    struct node *n = node_new(ELEMENT);
    n->name = name;
    n->space = space;
    n->attributes = attributes;
    n->attribute_count = count;
    node_names(n);
    if (space == HTML && ((name == W_input && node_has(n, W_checked)) || (name == W_option && node_has(n, W_selected))))
        n->state |= CHECKED;
    if (space == HTML && name == W_template)
        node_put(n, NULL, node_new(FRAGMENT));
    return n;
}

static void push(struct reader *r, struct node *node) {
    if (r->depth < DEEPEST + 60)
        r->open[r->depth++] = node;
}

static struct node *add_element(struct reader *r, const struct token *t, int space) {
    struct node *n = make_element(t->name, space, t->attributes, t->count);
    n->form = field_is(n) ? r->form : NULL;
    if (n->form)
        n->form->state |= HAS_FIELDS;
    put_new(r, n, top(r));
    push(r, n);
    if (node_is(n, W_option))
        option_joins(n);
    return n;
}

static struct node *add_named(struct reader *r, word name) {
    const struct token t = { .kind = START, .name = name };
    return add_element(r, &t, HTML);
}

static void add_empty(struct reader *r, const struct token *t) {
    add_element(r, t, HTML);
    r->depth--;
}

static void add_text(struct reader *r, char *text, size_t length) {
    if (!length)
        return;
    const struct spot spot = spot_in(r, top(r));
    if (spot.parent->kind == DOCUMENT)
        return;
    struct node *last = spot.before ? spot.before->before : spot.parent->last;
    if (last && last->kind == TEXT) {
        if (last->text + last->length == text) {  // it's right behind that text already
            last->length += length;
            return;
        }
        if (last->length + length > last->room) {
            const size_t room = (last->length + length) * 2;
            char *more = heap_take(room);
            memcpy(more, last->text, last->length);
            if (last->room)
                heap_drop(last->text, last->room);
            last->text = more;
            last->room = room;
        }
        memcpy(last->text + last->length, text, length);
        last->length += length;
        return;
    }
    struct node *n = node_new(TEXT);
    n->text = text;
    n->length = length;
    put_at(spot, n);
}

static void add_note(const struct token *t, struct spot spot) {
    struct node *n = node_new(REMARK);
    n->text = pool_copy(read_pool(), t->text, t->length);
    n->length = t->length;
    put_at(spot, n);
}

static void read_raw(struct reader *r, const struct token *t, int codes) {
    add_element(r, t, HTML);
    r->raw = t->name;
    r->raw_codes = codes;
    r->mode_before = r->mode;
    r->mode = IN_RAW;
}

// <b>, <i> and others that go on in the next paragraph when a page forgets to close them.
static int same_look(const struct reader *r, int at, const struct token *t) {
    if (!r->styled[at].node || r->styled[at].node->name != t->name || r->styled[at].count != t->count)
        return 0;
    for (int i = 0; i < t->count; i++) {
        int found = 0;
        for (int j = 0; j < t->count; j++) {
            const struct attribute *a = &t->attributes[i], *b = &r->styled[at].attributes[j];
            found |= a->name == b->name && a->length == b->length && !memcmp(a->value, b->value, a->length);
        }
        if (!found)
            return 0;
    }
    return 1;
}

static void styled_remove(struct reader *r, int at) {
    memmove(&r->styled[at], &r->styled[at + 1], (--r->styled_count - at) * sizeof *r->styled);
}

static void styled_insert(struct reader *r, int at, struct node *n) {
    if (r->styled_count == sizeof r->styled / sizeof *r->styled)
        styled_remove(r, at > 0 ? (at--, 0) : 0);
    memmove(&r->styled[at + 1], &r->styled[at], (r->styled_count++ - at) * sizeof *r->styled);
    r->styled[at].node = n;
    r->styled[at].attributes = n ? copy_list(n->attributes, n->attribute_count) : NULL;  // a script may change those of the part
    r->styled[at].count = n ? n->attribute_count : 0;
}

static void add_styled(struct reader *r, const struct token *t) {
    int count = 0, first = -1;
    struct node *n = add_element(r, t, HTML);
    for (int i = r->styled_count - 1; i >= 0 && r->styled[i].node; i--)
        if (same_look(r, i, t)) {
            count++;
            first = i;
        }
    if (count >= 3)
        styled_remove(r, first);
    styled_insert(r, r->styled_count, n);
}

static void forget_styled(struct reader *r) {
    while (r->styled_count && r->styled[--r->styled_count].node)
        ;
}

static int place_in_open(const struct reader *r, const struct node *n) {
    for (int i = r->depth - 1; i >= 0; i--)
        if (r->open[i] == n)
            return i;
    return -1;
}

static int place_in_styled(const struct reader *r, const struct node *n) {
    for (int i = r->styled_count - 1; i >= 0; i--)
        if (r->styled[i].node == n)
            return i;
    return -1;
}

static void open_styled_again(struct reader *r) {
    int i = r->styled_count - 1;
    if (i < 0 || !r->styled[i].node || place_in_open(r, r->styled[i].node) >= 0)
        return;
    while (i > 0 && r->styled[i - 1].node && place_in_open(r, r->styled[i - 1].node) < 0)
        i--;
    for (; i < r->styled_count; i++) {
        const int count = r->styled[i].count;
        const struct token t = { .name = r->styled[i].node->name, .attributes = copy_list(r->styled[i].attributes, count), .count = count };
        page_steps(100);
        r->styled[i].node = add_element(r, &t, HTML);
    }
}

static void close_any(struct reader *r, word name) {
    for (int i = r->depth - 1; i > 0; i--) {
        const struct node *n = r->open[i];
        if (n->space == HTML && n->name == name) {
            close_implied(r, name);
            r->depth = i;
            return;
        }
        if (is_special(n))
            return;
    }
}

// Tags that overlap, like <b><p></b></p>. The standard calls this the adoption agency, because parts get new parents.
static void adopt(struct reader *r, word name) {
    if (node_is(top(r), name) && place_in_styled(r, top(r)) < 0) {
        r->depth--;
        return;
    }
    for (int outer = 0; outer < 8; outer++) {
        int styled = r->styled_count - 1;
        while (styled >= 0 && r->styled[styled].node && r->styled[styled].node->name != name)
            styled--;
        if (styled < 0 || !r->styled[styled].node) {
            close_any(r, name);
            return;
        }
        struct node *element = r->styled[styled].node, *block = NULL;
        const int at = place_in_open(r, element);
        if (at < 0) {
            styled_remove(r, styled);
            return;
        }
        int scope = r->depth - 1;
        while (scope > at && !ends_scope(r->open[scope], ANY_SCOPE))
            scope--;
        if (scope > at)
            return;
        int block_at = at + 1;
        for (; block_at < r->depth && !block; block_at++)
            if (is_special(r->open[block_at]))
                block = r->open[block_at];
        if (!block) {
            r->depth = at;
            styled_remove(r, styled);
            return;
        }
        block_at--;
        struct node *ancestor = r->open[at - 1], *last = block;
        int mark = styled, node_at = block_at;
        for (int inner = 1;; inner++) {
            struct node *n = r->open[--node_at];
            page_steps(20);
            if (n == element)
                break;
            int listed = place_in_styled(r, n);
            if (inner > 3 && listed >= 0) {
                styled_remove(r, listed);
                mark -= listed < mark;
                listed = -1;
            }
            if (listed < 0) {
                memmove(&r->open[node_at], &r->open[node_at + 1], (--r->depth - node_at) * sizeof *r->open);
                continue;
            }
            struct node *copy = make_element(n->name, HTML, copy_list(r->styled[listed].attributes, r->styled[listed].count), r->styled[listed].count);
            r->styled[listed].node = r->open[node_at] = copy;
            if (last == block)
                mark = listed + 1;
            node_put(copy, NULL, last);
            last = copy;
        }
        const int foster = r->foster;
        r->foster = 1;
        const struct spot spot = spot_in(r, ancestor);
        r->foster = foster;
        node_put(spot.parent, spot.before == last ? last->after : spot.before, last);
        const int listed = place_in_styled(r, element);
        struct node *copy = make_element(element->name, HTML, copy_list(r->styled[listed].attributes, r->styled[listed].count), r->styled[listed].count);
        while (block->first)
            node_put(copy, NULL, block->first);
        node_put(block, NULL, copy);
        styled_remove(r, listed);
        mark -= listed < mark;
        styled_insert(r, mark, copy);
        const int old = place_in_open(r, element);
        memmove(&r->open[old], &r->open[old + 1], (--r->depth - old) * sizeof *r->open);
        const int new = place_in_open(r, block) + 1;
        memmove(&r->open[new + 1], &r->open[new], (r->depth++ - new) * sizeof *r->open);
        r->open[new] = copy;
    }
}

static void reset_mode(struct reader *r) {
    for (int i = r->depth - 1; i >= 0; i--) {
        const int last = !i;
        const struct node *n = last && r->context ? r->context : r->open[i];
        const word name = n->space == HTML ? n->name : W_NONE;
        const int mode = (name == W_td || name == W_th) && !last ? IN_CELL : name == W_tr ? IN_ROW
                         : name == W_tbody || name == W_thead || name == W_tfoot ? IN_TABLE_BODY : name == W_caption ? IN_CAPTION
                         : name == W_colgroup ? IN_COLUMNS : name == W_table ? IN_TABLE
                         : name == W_template ? r->templates[r->template_count - 1] : name == W_head && !last ? IN_HEAD
                         : name == W_body ? IN_BODY : name == W_frameset ? IN_FRAMES
                         : name == W_html ? (r->head ? AFTER_HEAD : BEFORE_HEAD) : last ? IN_BODY : -1;
        if (mode >= 0) {
            r->mode = mode;
            return;
        }
    }
}

static void merge_attributes(struct node *n, const struct token *t) {
    for (int i = 0; i < t->count; i++)
        if (!node_has(n, t->attributes[i].name))
            node_set(n, t->attributes[i].name, t->attributes[i].value, t->attributes[i].length);
}

static size_t blanks(const struct token *t) {
    size_t count = 0;
    while (count < t->length && is_blank(t->text[count]))
        count++;
    return count;
}

// Runs the rest of a text in another mode, after the blanks at its start.
static void rest_of_text(struct reader *r, struct token *t, size_t from, int mode) {
    t->text += from;
    t->length -= from;
    r->mode = mode;
    if (t->length)
        step(r, t);
}

static void in_body(struct reader *r, struct token *t);
static void in_table(struct reader *r, struct token *t);

static void close_template(struct reader *r) {
    if (!is_open(r, W_template))
        return;
    close_all_implied(r);
    CLOSE_UNTIL(W_template);
    forget_styled(r);
    r->template_count -= r->template_count > 0;
    reset_mode(r);
}

// <template shadowrootmode="open"> isn't a part itself: what's in it is the inside of the part around it. Until that's complete,
// it takes the place of the <template>.
static int open_inside(struct reader *r, const struct token *t) {
    struct node *host = top(r);
    const char *mode = NULL;
    uint32_t ways = FROM_PAGE_ITSELF;
    for (int i = 0; i < t->count; i++) {
        mode = t->attributes[i].name == W_shadowrootmode ? t->attributes[i].value : mode;
        ways |= t->attributes[i].name == W_shadowrootdelegatesfocus ? TAKES_KEYS : 0;
    }
    if (!r->insides || !mode || (strcasecmp(mode, "open") && strcasecmp(mode, "closed")) || !can_have_inside(host) || node_shadow(host))
        return 0;
    struct node *shadow = node_new(FRAGMENT);
    shadow->name = W_template;
    slots_open(host, shadow, ways | (strcasecmp(mode, "open") ? IS_CLOSED : 0));
    push(r, shadow);
    return 1;
}

static void in_head(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == LETTERS) {
        const size_t count = blanks(t);
        add_text(r, t->text, count);
        if (count == t->length)
            return;
        r->depth--;
        rest_of_text(r, t, count, AFTER_HEAD);
        return;
    }
    if (t->kind == NOTE) {
        add_note(t, spot_in(r, top(r)));
        return;
    }
    if (t->kind == KIND)
        return;
    if (t->kind == START) {
        if (name == W_html) {
            in_body(r, t);
            return;
        }
        if (IS(name, W_base, W_basefont, W_bgsound, W_link, W_meta)) {
            add_empty(r, t);
            for (int i = 0; name == W_base && i < t->count; i++)
                if (t->attributes[i].name == W_href && !r->page.base)
                    r->page.base = t->attributes[i].value;
            return;
        }
        if (name == W_title) {
            read_raw(r, t, 1);
            return;
        }
        if (name == W_noframes || name == W_style || name == W_script || (name == W_noscript && r->scripts)) {
            read_raw(r, t, 0);
            return;
        }
        if (name == W_noscript) {
            add_element(r, t, HTML);
            r->mode = IN_HEAD_NOSCRIPT;
            return;
        }
        if (name == W_template) {
            if (!open_inside(r, t))
                add_element(r, t, HTML);
            styled_insert(r, r->styled_count, NULL);
            r->frames_ok = 0;
            r->mode = IN_TEMPLATE;
            if (r->template_count < DEEPEST)
                r->templates[r->template_count++] = IN_TEMPLATE;
            return;
        }
        if (name == W_head)
            return;
    }
    if (t->kind == END) {
        if (name == W_head) {
            r->depth--;
            r->mode = AFTER_HEAD;
            return;
        }
        if (name == W_template) {
            close_template(r);
            return;
        }
        if (!IS(name, W_body, W_html, W_br))
            return;
    }
    r->depth--;
    r->mode = AFTER_HEAD;
    step(r, t);
}

static void start_in_body(struct reader *r, struct token *t) {
    const word name = t->name;
    if (name == W_html) {
        if (!is_open(r, W_template))
            merge_attributes(r->open[0], t);
    } else if (IS(name, W_base, W_basefont, W_bgsound, W_link, W_meta, W_noframes, W_script, W_style, W_template, W_title)) {
        in_head(r, t);
    } else if (name == W_body) {
        if (r->depth > 1 && node_is(r->open[1], W_body) && !is_open(r, W_template)) {
            r->frames_ok = 0;
            merge_attributes(r->open[1], t);
        }
    } else if (name == W_frameset) {
        if (r->depth > 1 && node_is(r->open[1], W_body) && r->frames_ok) {
            node_take_out(r->open[1]);
            r->depth = 1;
            add_element(r, t, HTML);
            r->mode = IN_FRAMES;
        }
    } else if (IS(name, W_address, W_article, W_aside, W_blockquote, W_center, W_details, W_dialog, W_dir, W_div, W_dl, W_fieldset,
                  W_figcaption, W_figure, W_footer, W_header, W_hgroup, W_main, W_menu, W_nav, W_ol, W_p, W_search, W_section,
                  W_summary, W_ul)) {
        close_p(r);
        add_element(r, t, HTML);
    } else if (IS(name, W_h1, W_h2, W_h3, W_h4, W_h5, W_h6)) {
        close_p(r);
        if (top(r)->space == HTML && IS(top(r)->name, W_h1, W_h2, W_h3, W_h4, W_h5, W_h6))
            r->depth--;
        add_element(r, t, HTML);
    } else if (name == W_pre || name == W_listing) {
        close_p(r);
        add_element(r, t, HTML);
        r->skip_line = 1;
        r->frames_ok = 0;
    } else if (name == W_form) {
        if (r->form && !is_open(r, W_template))
            return;
        close_p(r);
        struct node *n = add_element(r, t, HTML);
        if (!is_open(r, W_template))
            r->form = n;
    } else if (name == W_li || name == W_dd || name == W_dt) {
        r->frames_ok = 0;
        for (int i = r->depth - 1; i > 0; i--) {
            const struct node *n = r->open[i];
            if (n->space == HTML && (name == W_li ? n->name == W_li : n->name == W_dd || n->name == W_dt)) {
                close_implied(r, n->name);
                r->depth = i;
                break;
            }
            if (is_special(n) && !(n->space == HTML && IS(n->name, W_address, W_div, W_p)))
                break;
        }
        close_p(r);
        add_element(r, t, HTML);
    } else if (name == W_plaintext) {
        close_p(r);
        add_element(r, t, HTML);
        r->raw = W_plaintext;
        r->raw_codes = 0;
    } else if (name == W_button) {
        if (IN_SCOPE(ANY_SCOPE, W_button)) {
            close_implied(r, W_NONE);
            CLOSE_UNTIL(W_button);
        }
        open_styled_again(r);
        add_element(r, t, HTML);
        r->frames_ok = 0;
    } else if (name == W_a) {
        for (int i = r->styled_count - 1; i >= 0 && r->styled[i].node; i--)
            if (r->styled[i].node->name == W_a) {
                struct node *n = r->styled[i].node;
                adopt(r, W_a);
                const int listed = place_in_styled(r, n), at = place_in_open(r, n);
                if (listed >= 0)
                    styled_remove(r, listed);
                if (at >= 0)
                    memmove(&r->open[at], &r->open[at + 1], (--r->depth - at) * sizeof *r->open);
                break;
            }
        open_styled_again(r);
        add_styled(r, t);
    } else if (IS(name, W_b, W_big, W_code, W_em, W_font, W_i, W_s, W_small, W_strike, W_strong, W_tt, W_u)) {
        open_styled_again(r);
        add_styled(r, t);
    } else if (name == W_nobr) {
        open_styled_again(r);
        if (IN_SCOPE(ANY_SCOPE, W_nobr)) {
            adopt(r, W_nobr);
            open_styled_again(r);
        }
        add_styled(r, t);
    } else if (IS(name, W_applet, W_marquee, W_object)) {
        open_styled_again(r);
        add_element(r, t, HTML);
        styled_insert(r, r->styled_count, NULL);
        r->frames_ok = 0;
    } else if (name == W_table) {
        if (r->page.age != OLD)
            close_p(r);
        add_element(r, t, HTML);
        r->frames_ok = 0;
        r->mode = IN_TABLE;
    } else if (IS(name, W_area, W_br, W_embed, W_img, W_keygen, W_wbr, W_image)) {
        t->name = name == W_image ? W_img : name;
        open_styled_again(r);
        add_empty(r, t);
        r->frames_ok = 0;
    } else if (name == W_input) {
        if (IN_SCOPE(ANY_SCOPE, W_select))
            CLOSE_UNTIL(W_select);
        open_styled_again(r);
        add_empty(r, t);
        const char *type = node_value(top(r)->last ? top(r)->last : top(r), W_type);
        if (!type || !same(type, strlen(type), "hidden"))
            r->frames_ok = 0;
    } else if (IS(name, W_param, W_source, W_track)) {
        add_empty(r, t);
    } else if (name == W_hr) {
        close_p(r);
        if (IN_SCOPE(ANY_SCOPE, W_select))
            close_implied(r, W_NONE);
        add_empty(r, t);
        r->frames_ok = 0;
    } else if (name == W_textarea) {
        read_raw(r, t, 1);
        r->skip_line = 1;
        r->frames_ok = 0;
    } else if (name == W_xmp) {
        close_p(r);
        open_styled_again(r);
        r->frames_ok = 0;
        read_raw(r, t, 0);
    } else if (name == W_iframe) {
        r->frames_ok = 0;
        read_raw(r, t, 0);
    } else if (name == W_noembed || (name == W_noscript && r->scripts)) {
        read_raw(r, t, 0);
    } else if (name == W_select) {
        if (IN_SCOPE(ANY_SCOPE, W_select)) {
            CLOSE_UNTIL(W_select);
            return;
        }
        open_styled_again(r);
        add_element(r, t, HTML);
        r->frames_ok = 0;
    } else if (name == W_optgroup || name == W_option) {
        if (IN_SCOPE(ANY_SCOPE, W_select))
            close_implied(r, name == W_option ? W_optgroup : W_NONE);
        else if (node_is(top(r), W_option))
            r->depth--;
        open_styled_again(r);
        add_element(r, t, HTML);
    } else if (name == W_rb || name == W_rtc) {
        if (IN_SCOPE(ANY_SCOPE, W_ruby))
            close_implied(r, W_NONE);
        add_element(r, t, HTML);
    } else if (name == W_rp || name == W_rt) {
        if (IN_SCOPE(ANY_SCOPE, W_ruby))
            close_implied(r, W_rtc);
        add_element(r, t, HTML);
    } else if (name == W_math || name == W_svg) {
        open_styled_again(r);
        add_element(r, t, name == W_svg ? SVG : MATH);
        if (t->closes)
            r->depth--;
    } else if (!IS(name, W_caption, W_col, W_colgroup, W_frame, W_head, W_tbody, W_td, W_tfoot, W_th, W_thead, W_tr)) {
        open_styled_again(r);
        add_element(r, t, HTML);
    }
}

static void end_in_body(struct reader *r, struct token *t) {
    const word name = t->name;
    if (name == W_template) {
        close_template(r);
    } else if (name == W_body || name == W_html) {
        if (!IN_SCOPE(ANY_SCOPE, W_body))
            return;
        r->mode = AFTER_BODY;
        if (name == W_html)
            step(r, t);
    } else if (IS(name, W_address, W_article, W_aside, W_blockquote, W_button, W_center, W_details, W_dialog, W_dir, W_div, W_dl,
                  W_fieldset, W_figcaption, W_figure, W_footer, W_header, W_hgroup, W_listing, W_main, W_menu, W_nav, W_ol, W_pre,
                  W_search, W_section, W_summary, W_ul, W_select)) {
        if (!IN_SCOPE(ANY_SCOPE, name))
            return;
        close_implied(r, W_NONE);
        CLOSE_UNTIL(name);
    } else if (name == W_form && !is_open(r, W_template)) {
        struct node *n = r->form;
        r->form = NULL;
        if (!n || place_in_open(r, n) < 0 || !IN_SCOPE(ANY_SCOPE, W_form))
            return;
        close_implied(r, W_NONE);
        const int at = place_in_open(r, n);
        if (at >= 0)
            memmove(&r->open[at], &r->open[at + 1], (--r->depth - at) * sizeof *r->open);
    } else if (name == W_form) {
        if (!IN_SCOPE(ANY_SCOPE, W_form))
            return;
        close_implied(r, W_NONE);
        CLOSE_UNTIL(W_form);
    } else if (name == W_p) {
        if (!IN_SCOPE(BUTTON_SCOPE, W_p))
            add_named(r, W_p);
        close_p(r);
    } else if (name == W_li) {
        if (!IN_SCOPE(LIST_SCOPE, W_li))
            return;
        close_implied(r, W_li);
        CLOSE_UNTIL(W_li);
    } else if (name == W_dd || name == W_dt) {
        if (!IN_SCOPE(ANY_SCOPE, name))
            return;
        close_implied(r, name);
        CLOSE_UNTIL(name);
    } else if (IS(name, W_h1, W_h2, W_h3, W_h4, W_h5, W_h6)) {
        if (!IN_SCOPE(ANY_SCOPE, W_h1, W_h2, W_h3, W_h4, W_h5, W_h6))
            return;
        close_implied(r, W_NONE);
        CLOSE_UNTIL(W_h1, W_h2, W_h3, W_h4, W_h5, W_h6);
    } else if (IS(name, W_a, W_b, W_big, W_code, W_em, W_font, W_i, W_nobr, W_s, W_small, W_strike, W_strong, W_tt, W_u)) {
        adopt(r, name);
    } else if (IS(name, W_applet, W_marquee, W_object)) {
        if (!IN_SCOPE(ANY_SCOPE, name))
            return;
        close_implied(r, W_NONE);
        CLOSE_UNTIL(name);
        forget_styled(r);
    } else if (name == W_br) {
        t->kind = START;
        t->count = 0;
        start_in_body(r, t);
    } else {
        close_any(r, name);
    }
}

static void finish(struct reader *r, struct token *t) {
    if (r->template_count && is_open(r, W_template)) {
        CLOSE_UNTIL(W_template);
        forget_styled(r);
        r->template_count--;
        reset_mode(r);
        step(r, t);
    }
}

static void in_body(struct reader *r, struct token *t) {
    switch (t->kind) {
    case LETTERS:
        open_styled_again(r);
        add_text(r, t->text, t->length);
        if (blanks(t) < t->length)
            r->frames_ok = 0;
        break;
    case NOTE:
        add_note(t, spot_in(r, top(r)));
        break;
    case START:
        start_in_body(r, t);
        break;
    case END:
        end_in_body(r, t);
        break;
    case FINISHED:
        finish(r, t);
        break;
    default:
        break;
    }
}

static void clear_to(struct reader *r, const word *names) {
    while (r->depth > 1 && !(top(r)->space == HTML && is_one(top(r)->name, names)))
        r->depth--;
}
#define CLEAR_TO(...) clear_to(r, (const word[]){ __VA_ARGS__, W_template, W_html, 0 })

static void around_table(struct reader *r, struct token *t) {
    r->foster = 1;
    in_body(r, t);
    r->foster = 0;
}

static void in_table(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == LETTERS && top(r)->space == HTML
        && IS(top(r)->name, W_table, W_tbody, W_template, W_tfoot, W_thead, W_tr)) {
        r->table_text.count = 0;
        r->mode_before = r->mode;
        r->mode = IN_TABLE_TEXT;
        step(r, t);
    } else if (t->kind == NOTE) {
        add_note(t, spot_in(r, top(r)));
    } else if (t->kind == KIND) {
        return;
    } else if (t->kind == START && name == W_caption) {
        CLEAR_TO(W_table);
        styled_insert(r, r->styled_count, NULL);
        add_element(r, t, HTML);
        r->mode = IN_CAPTION;
    } else if (t->kind == START && name == W_colgroup) {
        CLEAR_TO(W_table);
        add_element(r, t, HTML);
        r->mode = IN_COLUMNS;
    } else if (t->kind == START && name == W_col) {
        CLEAR_TO(W_table);
        add_named(r, W_colgroup);
        r->mode = IN_COLUMNS;
        step(r, t);
    } else if (t->kind == START && IS(name, W_tbody, W_tfoot, W_thead)) {
        CLEAR_TO(W_table);
        add_element(r, t, HTML);
        r->mode = IN_TABLE_BODY;
    } else if (t->kind == START && IS(name, W_td, W_th, W_tr)) {
        CLEAR_TO(W_table);
        add_named(r, W_tbody);
        r->mode = IN_TABLE_BODY;
        step(r, t);
    } else if ((t->kind == START || t->kind == END) && name == W_table) {
        if (!IN_SCOPE(TABLE_SCOPE, W_table))
            return;
        CLOSE_UNTIL(W_table);
        reset_mode(r);
        if (t->kind == START)
            step(r, t);
    } else if (t->kind == END && IS(name, W_body, W_caption, W_col, W_colgroup, W_html, W_tbody, W_td, W_tfoot, W_th, W_thead, W_tr)) {
        return;
    } else if ((t->kind == START && IS(name, W_style, W_script, W_template)) || (t->kind == END && name == W_template)) {
        in_head(r, t);
    } else if (t->kind == START && name == W_input) {
        const char *type = NULL;
        for (int i = 0; i < t->count; i++)
            type = t->attributes[i].name == W_type ? t->attributes[i].value : type;
        if (type && same(type, strlen(type), "hidden"))
            add_empty(r, t);
        else
            around_table(r, t);
    } else if (t->kind == START && name == W_form) {
        const int in_template = is_open(r, W_template);
        if (r->form && !in_template)
            return;
        struct node *n = add_element(r, t, HTML);
        r->form = in_template ? r->form : n;
        r->depth--;
    } else if (t->kind == FINISHED) {
        in_body(r, t);
    } else {
        around_table(r, t);
    }
}

static void in_table_text(struct reader *r, struct token *t) {
    if (t->kind == LETTERS) {
        for (size_t i = 0; i < t->length; i++)
            ADD(&r->table_text) = t->text[i];
        return;
    }
    struct token text = { .kind = LETTERS, .text = pool_copy(read_pool(), r->table_text.items ? r->table_text.items : "", r->table_text.count),
                          .length = r->table_text.count };
    r->mode = r->mode_before;
    if (blanks(&text) < text.length)
        around_table(r, &text);
    else
        add_text(r, text.text, text.length);
    step(r, t);
}

static void close_cell(struct reader *r) {
    close_implied(r, W_NONE);
    CLOSE_UNTIL(W_td, W_th);
    forget_styled(r);
    r->mode = IN_ROW;
}

static void in_caption(struct reader *r, struct token *t) {
    const word name = t->name;
    const int ends = (t->kind == START && IS(name, W_caption, W_col, W_colgroup, W_tbody, W_td, W_tfoot, W_th, W_thead, W_tr))
                     || (t->kind == END && (name == W_table || name == W_caption));
    if (ends) {
        if (!IN_SCOPE(TABLE_SCOPE, W_caption))
            return;
        close_implied(r, W_NONE);
        CLOSE_UNTIL(W_caption);
        forget_styled(r);
        r->mode = IN_TABLE;
        if (t->kind == START || name == W_table)
            step(r, t);
    } else if (t->kind != END || !IS(name, W_body, W_col, W_colgroup, W_html, W_tbody, W_td, W_tfoot, W_th, W_thead, W_tr)) {
        in_body(r, t);
    }
}

static void in_columns(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == LETTERS) {
        const size_t count = blanks(t);
        add_text(r, t->text, count);
        t->text += count;
        t->length -= count;
        if (!t->length)
            return;
    } else if (t->kind == NOTE) {
        add_note(t, spot_in(r, top(r)));
        return;
    } else if (t->kind == KIND) {
        return;
    } else if (t->kind == START && name == W_html) {
        in_body(r, t);
        return;
    } else if (t->kind == START && name == W_col) {
        add_empty(r, t);
        return;
    } else if (t->kind == END && name == W_colgroup) {
        if (node_is(top(r), W_colgroup)) {
            r->depth--;
            r->mode = IN_TABLE;
        }
        return;
    } else if (t->kind == END && name == W_col) {
        return;
    } else if ((t->kind == START || t->kind == END) && name == W_template) {
        in_head(r, t);
        return;
    } else if (t->kind == FINISHED) {
        in_body(r, t);
        return;
    }
    if (!node_is(top(r), W_colgroup))
        return;
    r->depth--;
    r->mode = IN_TABLE;
    step(r, t);
}

static void in_table_body(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == START && name == W_tr) {
        CLEAR_TO(W_tbody, W_tfoot, W_thead);
        add_element(r, t, HTML);
        r->mode = IN_ROW;
    } else if (t->kind == START && (name == W_th || name == W_td)) {
        CLEAR_TO(W_tbody, W_tfoot, W_thead);
        add_named(r, W_tr);
        r->mode = IN_ROW;
        step(r, t);
    } else if (t->kind == END && IS(name, W_tbody, W_tfoot, W_thead)) {
        if (!IN_SCOPE(TABLE_SCOPE, name))
            return;
        CLEAR_TO(W_tbody, W_tfoot, W_thead);
        r->depth--;
        r->mode = IN_TABLE;
    } else if ((t->kind == START && IS(name, W_caption, W_col, W_colgroup, W_tbody, W_tfoot, W_thead)) || (t->kind == END && name == W_table)) {
        if (!IN_SCOPE(TABLE_SCOPE, W_tbody, W_thead, W_tfoot))
            return;
        CLEAR_TO(W_tbody, W_tfoot, W_thead);
        r->depth--;
        r->mode = IN_TABLE;
        step(r, t);
    } else if (t->kind != END || !IS(name, W_body, W_caption, W_col, W_colgroup, W_html, W_td, W_th, W_tr)) {
        in_table(r, t);
    }
}

static void in_row(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == START && (name == W_th || name == W_td)) {
        CLEAR_TO(W_tr);
        add_element(r, t, HTML);
        r->mode = IN_CELL;
        styled_insert(r, r->styled_count, NULL);
        return;
    }
    const int again = (t->kind == START && IS(name, W_caption, W_col, W_colgroup, W_tbody, W_tfoot, W_thead, W_tr))
                      || (t->kind == END && IS(name, W_table, W_tbody, W_tfoot, W_thead));
    if (again || (t->kind == END && name == W_tr)) {
        if (!IN_SCOPE(TABLE_SCOPE, W_tr) || (t->kind == END && name != W_tr && name != W_table && !IN_SCOPE(TABLE_SCOPE, name)))
            return;
        CLEAR_TO(W_tr);
        r->depth--;
        r->mode = IN_TABLE_BODY;
        if (again)
            step(r, t);
    } else if (t->kind != END || !IS(name, W_body, W_caption, W_col, W_colgroup, W_html, W_td, W_th)) {
        in_table(r, t);
    }
}

static void in_cell(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == END && (name == W_td || name == W_th)) {
        if (!IN_SCOPE(TABLE_SCOPE, name))
            return;
        close_implied(r, W_NONE);
        CLOSE_UNTIL(name);
        forget_styled(r);
        r->mode = IN_ROW;
    } else if (t->kind == START && IS(name, W_caption, W_col, W_colgroup, W_tbody, W_td, W_tfoot, W_th, W_thead, W_tr)) {
        if (!IN_SCOPE(TABLE_SCOPE, W_td, W_th))
            return;
        close_cell(r);
        step(r, t);
    } else if (t->kind == END && IS(name, W_body, W_caption, W_col, W_colgroup, W_html)) {
        return;
    } else if (t->kind == END && IS(name, W_table, W_tbody, W_tfoot, W_thead, W_tr)) {
        if (!IN_SCOPE(TABLE_SCOPE, name))
            return;
        close_cell(r);
        step(r, t);
    } else {
        in_body(r, t);
    }
}

static void in_template(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == START && !IS(name, W_base, W_basefont, W_bgsound, W_link, W_meta, W_noframes, W_script, W_style, W_template, W_title)) {
        const int mode = IS(name, W_caption, W_colgroup, W_tbody, W_tfoot, W_thead) ? IN_TABLE : name == W_col ? IN_COLUMNS
                         : name == W_tr ? IN_TABLE_BODY : name == W_td || name == W_th ? IN_ROW : IN_BODY;
        if (r->template_count)
            r->templates[r->template_count - 1] = mode;
        r->mode = mode;
        step(r, t);
    } else if (t->kind == START || (t->kind == END && name == W_template)) {
        in_head(r, t);
    } else if (t->kind == LETTERS || t->kind == NOTE) {
        in_body(r, t);
    } else if (t->kind == FINISHED) {
        finish(r, t);
    }
}

static void in_frames(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == LETTERS) {
        for (size_t i = 0; i < t->length; i++)
            if (is_blank(t->text[i]))
                add_text(r, pool_copy(read_pool(), &t->text[i], 1), 1);
    } else if (t->kind == NOTE) {
        add_note(t, (struct spot){ top(r), NULL });
    } else if (t->kind == START && name == W_html) {
        in_body(r, t);
    } else if (t->kind == START && name == W_noframes) {
        in_head(r, t);
    } else if (r->mode == IN_FRAMES && t->kind == START && name == W_frameset) {
        add_element(r, t, HTML);
    } else if (r->mode == IN_FRAMES && t->kind == START && name == W_frame) {
        add_empty(r, t);
    } else if (r->mode == IN_FRAMES && t->kind == END && name == W_frameset) {
        if (r->depth > 1)
            r->depth--;
        if (!r->context && !node_is(top(r), W_frameset))
            r->mode = AFTER_FRAMES;
    } else if (r->mode == AFTER_FRAMES && t->kind == END && name == W_html) {
        r->mode = AFTER_AFTER_FRAMES;
    }
}

static int age_of(const struct token *t) {
    static const char *const old[] = {
        "+//silmaril//dtd html pro v0r11 19970101//", "-//as//dtd html 3.0 aswedit + extensions//", "-//ietf//dtd html",
        "-//metrius//dtd metrius presentational//", "-//microsoft//dtd internet explorer", "-//netscape comm. corp.//dtd",
        "-//o'reilly and associates//dtd html", "-//softquad", "-//spyglass//dtd html 2.0 extended//",
        "-//sq//dtd html 2.0 hotmetal + extensions//", "-//sun microsystems corp.//dtd hotjava", "-//w3c//dtd html 3",
        "-//w3c//dtd html 4.0 frameset//", "-//w3c//dtd html 4.0 transitional//", "-//w3c//dtd html experimental", "-//w3c//dtd w3 html",
        "-//w3o//dtd w3 html 3.0//", "-//webtechs//dtd mozilla html",
    };
    if (t->broken || t->name != W_html)
        return OLD;
    for (size_t i = 0; t->public && i < sizeof old / sizeof *old; i++)
        if (strlen(t->public) >= strlen(old[i]) && same(t->public, strlen(old[i]), old[i]))
            return OLD;
    if (t->public && (same(t->public, strlen(t->public), "html") || same(t->public, strlen(t->public), "-/w3c/dtd html 4.0 transitional/en")
                      || same(t->public, strlen(t->public), "-//w3o//dtd w3 html strict 3.0//en//")))
        return OLD;
    if (t->system && same(t->system, strlen(t->system), "http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd"))
        return OLD;
    static const char *const between[] = { "-//w3c//dtd html 4.01 ", "-//w3c//dtd xhtml 1.0 " };
    for (size_t i = 0; t->public && i < 2; i++) {
        const size_t length = strlen(between[i]);
        if (strlen(t->public) > length && same(t->public, length, between[i])
            && (same(t->public + length, 14, "transitional//") || same(t->public + length, 10, "frameset//")))
            return i || t->system ? HALF_OLD : OLD;
    }
    return MODERN;
}

static void before_body(struct reader *r, struct token *t) {
    struct node *document = r->page.root;
    if (t->kind == LETTERS && r->mode < IN_HEAD) {
        const size_t count = blanks(t);
        t->text += count;
        t->length -= count;
        if (!t->length)
            return;
    }
    if (t->kind == NOTE) {
        add_note(t, (struct spot){ r->mode <= BEFORE_HTML ? document : top(r), NULL });
        return;
    }
    if (r->mode == INITIAL) {
        r->mode = BEFORE_HTML;
        if (t->kind == KIND) {
            struct node *n = node_new(DOCTYPE);
            n->name = t->name;
            n->text = (char *)(t->public ? t->public : t->system ? "" : NULL);
            n->attributes = NULL;
            node_put(document, NULL, n);
            r->page.age = age_of(t);
            return;
        }
        r->page.age = OLD;
        step(r, t);
        return;
    }
    if (t->kind == KIND || (t->kind == END && !IS(t->name, W_head, W_body, W_html, W_br)))
        return;
    if (r->mode == BEFORE_HTML) {
        const int is_html = t->kind == START && t->name == W_html;
        struct node *n = make_element(W_html, HTML, is_html ? t->attributes : NULL, is_html ? t->count : 0);
        node_put(document, NULL, n);
        push(r, n);
        r->mode = BEFORE_HEAD;
        if (!is_html)
            step(r, t);
        return;
    }
    if (t->kind == START && t->name == W_html) {
        in_body(r, t);
        return;
    }
    const int is_head = t->kind == START && t->name == W_head;
    r->head = is_head ? add_element(r, t, HTML) : add_named(r, W_head);
    r->mode = IN_HEAD;
    if (!is_head)
        step(r, t);
}

static void after_head(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == LETTERS) {
        const size_t count = blanks(t);
        add_text(r, t->text, count);
        if (count < t->length) {
            add_named(r, W_body);
            rest_of_text(r, t, count, IN_BODY);
        }
        return;
    }
    if (t->kind == NOTE) {
        add_note(t, (struct spot){ top(r), NULL });
        return;
    }
    if (t->kind == KIND || (t->kind == START && name == W_head) || (t->kind == END && !IS(name, W_template, W_body, W_html, W_br)))
        return;
    if (t->kind == START && name == W_html) {
        in_body(r, t);
        return;
    }
    if (t->kind == START && (name == W_body || name == W_frameset)) {
        add_element(r, t, HTML);
        r->frames_ok = 0;
        r->mode = name == W_body ? IN_BODY : IN_FRAMES;
        return;
    }
    if (t->kind == START && IS(name, W_base, W_basefont, W_bgsound, W_link, W_meta, W_noframes, W_script, W_style, W_template, W_title)) {
        push(r, r->head);
        in_head(r, t);
        const int at = place_in_open(r, r->head);
        if (at >= 0)
            memmove(&r->open[at], &r->open[at + 1], (--r->depth - at) * sizeof *r->open);
        return;
    }
    if (t->kind == END && name == W_template) {
        in_head(r, t);
        return;
    }
    add_named(r, W_body);
    r->mode = IN_BODY;
    step(r, t);
}

static void after_body(struct reader *r, struct token *t) {
    if (t->kind == NOTE) {
        add_note(t, (struct spot){ r->mode == AFTER_BODY ? r->open[0] : r->page.root, NULL });
    } else if (t->kind == KIND || t->kind == FINISHED) {
        return;
    } else if ((t->kind == LETTERS && blanks(t) == t->length) || (t->kind == START && t->name == W_html)) {
        in_body(r, t);
    } else if (t->kind == END && t->name == W_html && r->mode == AFTER_BODY) {
        r->mode = r->context ? AFTER_BODY : AFTER_AFTER_BODY;
    } else {
        r->mode = IN_BODY;
        step(r, t);
    }
}

// SVG and MathML have their own rules, until a tag comes that can only be HTML.
static int is_foreign(const struct reader *r, const struct token *t) {
    const struct node *n = r->depth == 1 && r->context ? r->context : r->depth ? top(r) : NULL;
    if (!n || n->space == HTML || t->kind == FINISHED)
        return 0;
    const int html_inside = (n->space == SVG && IS(n->name, W_foreignobject, W_desc, W_title)) || (n->space == MATH && n->name == W_annotation_xml
        && node_value(n, W_encoding) && (same(node_value(n, W_encoding), strlen(node_value(n, W_encoding)), "text/html")
                                         || same(node_value(n, W_encoding), strlen(node_value(n, W_encoding)), "application/xhtml+xml")));
    if (html_inside && (t->kind == START || t->kind == LETTERS))
        return 0;
    if (n->space == MATH && IS(n->name, W_mi, W_mo, W_mn, W_ms, W_mtext)
        && (t->kind == LETTERS || (t->kind == START && t->name != W_mglyph && t->name != W_malignmark)))
        return 0;
    return !(n->space == MATH && n->name == W_annotation_xml && t->kind == START && t->name == W_svg);
}

static void by_mode(struct reader *r, struct token *t);

static void leave_foreign(struct reader *r) {
    while (r->depth > 1 && top(r)->space != HTML && !(top(r)->space == MATH && IS(top(r)->name, W_mi, W_mo, W_mn, W_ms, W_mtext))
           && !(top(r)->space == SVG && IS(top(r)->name, W_foreignobject, W_desc, W_title)))
        r->depth--;
}

static void in_foreign(struct reader *r, struct token *t) {
    const word name = t->name;
    if (t->kind == LETTERS) {
        add_text(r, t->text, t->length);
        if (blanks(t) < t->length)
            r->frames_ok = 0;
    } else if (t->kind == NOTE) {
        add_note(t, (struct spot){ top(r), NULL });
    } else if (t->kind == START) {
        int is_html = IS(name, W_b, W_big, W_blockquote, W_body, W_br, W_center, W_code, W_dd, W_div, W_dl, W_dt, W_em, W_embed, W_h1,
                         W_h2, W_h3, W_h4, W_h5, W_h6, W_head, W_hr, W_i, W_img, W_li, W_listing, W_menu, W_meta, W_nobr, W_ol, W_p,
                         W_pre, W_ruby, W_s, W_small, W_span, W_strong, W_strike, W_sub, W_sup, W_table, W_tt, W_u, W_ul, W_var);
        for (int i = 0; name == W_font && i < t->count; i++)
            is_html |= IS(t->attributes[i].name, W_color, W_face, W_size);
        if (is_html) {
            leave_foreign(r);
            by_mode(r, t);
            return;
        }
        const struct node *n = r->depth == 1 && r->context ? r->context : top(r);
        add_element(r, t, n->space);
        if (t->closes)
            r->depth--;
    } else if (t->kind == END) {
        if (name == W_br || name == W_p) {
            leave_foreign(r);
            by_mode(r, t);
            return;
        }
        for (int i = r->depth - 1; i > 0; i--) {
            if (r->open[i]->space == HTML) {
                by_mode(r, t);
                return;
            }
            if (r->open[i]->name == name) {
                r->depth = i;
                return;
            }
        }
    }
}

static void step(struct reader *r, struct token *t) {
    (is_foreign(r, t) ? in_foreign : by_mode)(r, t);
}

static void by_mode(struct reader *r, struct token *t) {
    switch (r->mode) {
    case INITIAL: case BEFORE_HTML: case BEFORE_HEAD:
        before_body(r, t);
        break;
    case IN_HEAD:
        in_head(r, t);
        break;
    case IN_HEAD_NOSCRIPT:
        if (t->kind == END && t->name == W_noscript) {
            r->depth--;
            r->mode = IN_HEAD;
        } else if (t->kind == NOTE || (t->kind == START && IS(t->name, W_basefont, W_bgsound, W_link, W_meta, W_noframes, W_style))
                   || (t->kind == LETTERS && blanks(t) == t->length)) {
            in_head(r, t);
        } else if (t->kind == START && t->name == W_html) {
            in_body(r, t);
        } else if (t->kind != KIND && !(t->kind == START && (t->name == W_head || t->name == W_noscript)) && !(t->kind == END && t->name != W_br)) {
            r->depth--;
            r->mode = IN_HEAD;
            step(r, t);
        }
        break;
    case AFTER_HEAD:
        after_head(r, t);
        break;
    case IN_BODY:
        in_body(r, t);
        break;
    case IN_RAW:
        if (t->kind == LETTERS) {
            add_text(r, t->text, t->length);
        } else {
            r->script = node_is(top(r), W_script) && t->kind == END ? top(r) : NULL;
            r->depth--;
            r->mode = r->mode_before;
            if (t->kind == FINISHED)
                step(r, t);
        }
        break;
    case IN_TABLE:
        in_table(r, t);
        break;
    case IN_TABLE_TEXT:
        in_table_text(r, t);
        break;
    case IN_CAPTION:
        in_caption(r, t);
        break;
    case IN_COLUMNS:
        in_columns(r, t);
        break;
    case IN_TABLE_BODY:
        in_table_body(r, t);
        break;
    case IN_ROW:
        in_row(r, t);
        break;
    case IN_CELL:
        in_cell(r, t);
        break;
    case IN_TEMPLATE:
        in_template(r, t);
        break;
    case AFTER_BODY: case AFTER_AFTER_BODY:
        after_body(r, t);
        break;
    case AFTER_AFTER_FRAMES:
        if (t->kind == NOTE)
            add_note(t, (struct spot){ r->page.root, NULL });
        else if (t->kind == START && t->name == W_noframes)
            in_head(r, t);
        else if ((t->kind == LETTERS && blanks(t) == t->length) || (t->kind == START && t->name == W_html))
            in_body(r, t);
        break;
    default:
        in_frames(r, t);
    }
}

// Whether the next piece of the text is there from its start to its end. If not, a script may still write the rest.
static int is_whole(struct reader *r) {
    const char *at = r->at, *end = r->end;
    const char next = end - at > 1 ? at[1] : 0;
    if (r->raw)
        return find_raw_end(r) != NULL;
    if (*at != '<')
        return 1;
    if (!next || (end - at < 4 && next == '!'))
        return 0;
    if (!memcmp(at, "<!-", 3))
        return find_text((char *)at + 2, end, "-->") != NULL;
    char quote = 0;
    for (at++; at < end && (quote || *at != '>'); at++)
        quote = quote ? *at == quote ? 0 : quote : *at == '"' || *at == '\'' ? *at : 0;
    return at < end;
}

static char *join(const char *a, size_t length, const char *b, size_t more) {
    char *both = pool_take(read_pool(), length + more + 1);
    memcpy(both, a, length);
    memcpy(both + length, b, more);
    return both;
}

static int has_token(struct reader *r) {
    while (r->behind && (r->at >= r->end || !is_whole(r))) {
        const struct input *next = r->behind;
        const size_t rest = r->end - r->at, more = next->end - next->at;
        if (next == r->stop)
            return 0;
        r->at = rest ? join(r->at, rest, next->at, more) : next->at;
        r->end = r->at + rest + more;
        r->behind = next->next;
    }
    return 1;
}

struct node *html_go_on(struct reader *r) {
    r->script = NULL;
    while (!r->is_finished && !r->script && has_token(r)) {
        read_token(r);
        struct token *t = &r->token;
        if (r->skip_line && t->kind == LETTERS && t->length && *t->text == '\n') {  // the first line break in <pre> doesn't count
            t->text++;
            t->length--;
        }
        r->skip_line = 0;
        r->is_finished = t->kind == FINISHED;
        if (t->kind != LETTERS || t->length)
            step(r, t);
    }
    if (r->is_finished) {
        free(r->table_text.items);
        r->table_text.items = NULL;
    }
    return r->script;
}

struct input *html_stop(struct reader *r, struct input *stop) {
    struct input *before = r->stop;
    r->stop = stop;
    return before;
}

void html_write(struct reader *r, const char *text, size_t length) {
    if (!r->stop) {
        struct input *rest = r->stop = pool_take(read_pool(), sizeof *rest);
        *rest = (struct input){ r->at, r->end, r->behind };
        r->behind = rest;
        r->at = r->end = (char *)"";
    }
    struct input *last = NULL;
    for (struct input *i = r->behind; i != r->stop; i = i->next)
        last = i;
    char **at = last ? &last->at : &r->at, **end = last ? &last->end : &r->end;
    const size_t rest = *end - *at;
    *at = join(*at, rest, text, length);
    *end = *at + rest + length;
}

struct node *html_look_ahead(struct reader *r) {
    if (r->behind || r->is_finished)
        return NULL;
    struct reader look = { .at = r->ahead > r->at && r->ahead <= r->end ? r->ahead : r->at, .end = r->end };
    struct node *found = NULL;
    while (!found && look.at < look.end && (look.at = memchr(look.at, '<', look.end - look.at))) {
        if (look.end - look.at > 3 && !memcmp(look.at, "<!--", 4)) {
            char *close = find_text(look.at + 4, look.end, "-->");
            look.at = close ? close : look.end;
            continue;
        }
        if (look.end - look.at < 2 || !is_letter(look.at[1])) {
            look.at++;
            continue;
        }
        read_token(&look);       // this only changes the text if it isn't a tag
        const word name = look.token.kind == START ? look.token.name : W_NONE;
        if (name == W_script || name == W_link)
            found = make_element(name, HTML, look.token.attributes, look.token.count);
        if (IS(name, W_script, W_style, W_textarea, W_title, W_noscript, W_template)) {
            look.raw = name;
            char *close = find_raw_end(&look);
            look.at = close ? close : look.end;
            look.raw = W_NONE;
        }
    }
    r->ahead = look.at ? look.at : r->end;
    return found;
}

void page_find_parts(struct page *page) {
    page->html = page->body = NULL;
    for (struct node *n = page->root->first; n; n = n->after)
        page->html = n->kind == ELEMENT && !page->html ? n : page->html;
    for (struct node *n = page->html ? page->html->first : NULL; n; n = n->after)
        if (!page->body && (node_is(n, W_body) || node_is(n, W_frameset)))
            page->body = n;
}

struct reader *html_start(struct node *root, char *text, size_t length, int scripts) {
    struct reader *r = pool_take(read_pool(), sizeof *r);
    r->at = text;
    r->end = text + length;
    r->scripts = scripts;
    r->insides = r->frames_ok = 1;
    r->page.root = root ? root : node_new(DOCUMENT);
    return r;
}

const struct page *html_page(struct reader *r) {
    page_find_parts(&r->page);
    return &r->page;
}

struct page html_read(char *text, size_t length, int scripts) {
    struct reader *r = html_start(NULL, text, length, scripts);
    while (html_go_on(r))
        ;
    return *html_page(r);
}

struct node *html_read_whole(const char *text, size_t length) {
    struct chunk *chunk = chunk_new(length * 8), *before = read_into(chunk);
    struct reader *r = html_start(NULL, pool_copy(&chunk->pool, text, length), length, 0);
    r->insides = 0;
    while (html_go_on(r))
        ;
    read_into(before);
    chunk_leave(chunk);
    return r->page.root;
}

struct node *html_read_part(struct node *context, const char *text, size_t length, int insides, int age) {
    static struct reader reader;  // that's more memory than most of these need for everything else
    struct reader *r = &reader;
    struct chunk *chunk = chunk_new(length * 8), *before = read_into(chunk);
    memset(r, 0, sizeof *r);
    r->at = pool_copy(&chunk->pool, text, length);
    r->end = r->at + length;
    r->scripts = 1;
    r->insides = insides;
    r->page.root = node_new(DOCUMENT);
    r->page.age = age;
    r->context = context;
    r->frames_ok = 1;
    struct node *top = make_element(W_html, HTML, NULL, 0), *result = node_new(FRAGMENT);
    node_put(r->page.root, NULL, top);
    push(r, top);
    if (context->space == HTML) {
        const word name = context->name;
        r->raw_codes = name == W_title || name == W_textarea;
        if (r->raw_codes || IS(name, W_style, W_xmp, W_iframe, W_noembed, W_noframes, W_script, W_plaintext) || name == W_noscript)
            r->raw = W_plaintext;  // nothing in it can end it
        if (name == W_template)
            r->templates[r->template_count++] = IN_TEMPLATE;
    }
    reset_mode(r);
    for (struct node *n = context; n && !r->form; n = n->parent)
        r->form = node_is(n, W_form) ? n : NULL;
    for (struct node *script; (script = html_go_on(r));)
        script->state |= HAS_RUN;  // a piece of HTML that a script puts somewhere can't bring others
    while (top->first)
        node_put(result, NULL, top->first);
    node_drop(r->page.root);
    read_into(before);
    chunk_leave(chunk);
    return result;
}

char *html_clean(const uint8_t *data, size_t size, int encoding, size_t *length) {
    char *plain = text_read(data, size, encoding, &size), *text = pool_take(read_pool(), size + 1), *to = text;
    for (size_t i = 0; plain && i < size; i++)
        if (plain[i] == '\r') {
            *to++ = '\n';
            i += i + 1 < size && plain[i + 1] == '\n';
        } else if (plain[i]) {
            *to++ = plain[i];
        }
    free(plain);
    *length = to - text;
    return text;
}

static void put_text(chars *to, const char *text, size_t length) {
    for (size_t i = 0; i < length; i++)
        ADD(to) = text[i];
}

static const char *end_of_tag(const char *at, const char *end) {  // behind its ">"
    for (char quote = 0; at < end; at++)
        if (quote)
            quote = *at == quote ? 0 : quote;
        else if (*at == '"' || *at == '\'')
            quote = *at;
        else if (*at == '>')
            return at + 1;
    return end;
}

// In XML, any part can end with "/>", what's between <![CDATA[ and ]]> has no codes, and scripts and style sheets do have some.
// shortcut: mistakes don't stop the page, and names with a prefix don't work
// How long the start of a name like svg:path is, if it stands for one of the languages that are known here.
static size_t known_start(const char *text, const char *end, const char *name) {
    size_t length = 0;
    char search[60];
    while (name + length < end && length < 20 && (is_letter(name[length]) || is_digit(name[length]) || name[length] == '-'))
        length++;
    if (name + length >= end || name[length] != ':')
        return 0;
    snprintf(search, sizeof search, "xmlns:%.*s=", (int)length, name);
    const char *said = memmem(text, end - text, search, strlen(search));
    said = said ? said + strlen(search) + 1 : end;
    return end - said > 22 && !memcmp(said, "http://www.w3.org/", 18) ? length + 1 : 0;
}

char *html_from_xml(char *text, size_t *length) {
    static const char whole[] = " area base br col embed hr img input link meta param source track wbr ";
    const char *end = text + *length;
    chars out = { 0 };
    int is_raw = 0;
    for (const char *at = text; at < end;) {
        if (end - at >= 12 && !memcmp(at, "<![CDATA[", 9)) {
            const char *stop = memmem(at, end - at, "]]>", 3);
            for (at += 9, stop = stop ? stop : end; at < stop; at++)
                if (*at == '<' && !is_raw)
                    put_text(&out, "&lt;", 4);
                else if (*at == '&' && !is_raw)
                    put_text(&out, "&amp;", 5);
                else
                    ADD(&out) = *at;
            at = stop < end ? stop + 3 : end;
        } else if (is_raw && end - at > 4 && !memcmp(at, "<!--", 4)) {
            const char *stop = memmem(at, end - at, "-->", 3);
            at = stop ? stop + 3 : end;
        } else if (is_raw && *at == '&') {
            const char *stop = memchr(at, ';', end - at < 10 ? end - at : 10);
            char code[10] = { 0 };
            memcpy(code, at, stop ? stop + 1 - at : 1);
            put_text(&out, code, replace_codes(code, strlen(code), 0));
            at += stop ? stop + 1 - at : 1;
        } else if (*at == '<' && end - at > 3 && (is_letter(at[1]) || at[1] == '/')) {
            const char *stop = end_of_tag(at, end), *name = at + 1 + (at[1] == '/');
            size_t size = 0;
            name += known_start(text, stop, name);
            char search[30];
            while (name + size < stop && !is_blank(name[size]) && name[size] != '/' && name[size] != '>')
                size++;
            snprintf(search, sizeof search, " %s%.*s ", at[1] == '/' ? "/" : "", (int)size, name);
            const int is_closed = stop - at > 3 && stop[-2] == '/';
            put_text(&out, at, 1 + (at[1] == '/'));
            put_text(&out, name, stop - name - (is_closed ? 2 : 0));
            if (is_closed && !strstr(whole, search))
                put_text(&out, "></", 3), put_text(&out, name, size);
            if (is_closed)
                ADD(&out) = '>';
            is_raw = !is_closed && (!strcmp(search, " style ") || !strcmp(search, " script "));
            at = stop;
            if (at < end && *at == '\n' && (!strcmp(search, " pre ") || !strcmp(search, " textarea ") || !strcmp(search, " listing ")))
                ADD(&out) = '\n';  // the first one in there isn't left out like in other pages
        } else {
            ADD(&out) = *at++;
        }
    }
    text = pool_copy(read_pool(), out.items, *length = out.count);
    free(out.items);
    return text;
}
