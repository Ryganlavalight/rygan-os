// Makes the boxes for a page. Most parts of it get one. Text between two blocks, cells without a table and so on get
// boxes around them that aren't on the page itself.
#include "picture.h"
#include <stdio.h>

struct open { struct box *box; struct open *around; };
struct builder {
    struct box *block;           // the box that everything goes into
    struct box *lines;           // in it, the one for text and what's next to it, or NULL if the last thing was a block
    struct box *inner;           // in that one, the innermost inline box that's still open
    struct open *open;           // all inline boxes that are open. After a block, they go on in a new box
    struct builder *between;     // a box around what doesn't fit into this one directly, like a cell without a row
};

static struct box *new_box(int kind, struct node *node, const struct style *style) {
    struct box *b = pool_take(&layout_pool, sizeof *b);
    b->kind = kind;
    b->node = node;
    b->style = style;
    b->is_anonymous = !node;
    if (node && !node->box)
        node->box = b;
    b->base = b->last_base = b->natural_w = b->natural_h = b->least = b->most = NOTHING;
    return b;
}

static struct { const struct style *around, *made; word display; } made[256];  // many of them are the same

static struct box *anonymous(int kind, const struct style *around, word display) {
    const size_t i = ((uintptr_t)around / 16 + display) % 256;
    if (made[i].around != around || made[i].display != display) {
        made[i].made = style_anonymous(around, display);
        made[i].around = around, made[i].display = display;
    }
    return new_box(kind, NULL, made[i].made);
}

static void append(struct box *parent, struct box *b) {
    b->parent = parent;
    b->before = parent->last;
    if (parent->last)
        parent->last->next = b;
    else
        parent->first = b;
    parent->last = b;
}

int is_out(const struct box *b) {
    return b->kind != TEXT_BOX && (b->style->position == W_absolute || b->style->position == W_fixed);
}

int is_loose(const struct box *b) {
    return is_out(b) || (b->kind != TEXT_BOX && b->style->floats != W_none);
}

static int holds_items(const struct box *b) {
    return b->kind == FLEX_BOX || b->kind == GRID_BOX;
}

// Inline boxes that are open go on in the new box for lines.
static void reopen(struct builder *b, struct open *open) {
    if (!open)
        return;
    reopen(b, open->around);
    struct box *again = new_box(INLINE_BOX, open->box->node, open->box->style);
    again->part = open->box->part;
    again->cut_left = 1;
    again->within = open->box->within ? open->box->within : open->box;
    open->box->cut_right = 1;
    open->box = open->box->goes_on = again;
    append(b->inner, again);
    b->inner = again;
}

static struct box *line_place(struct builder *b) {
    if (!b->lines) {
        b->lines = b->inner = anonymous(FLOW_BOX, b->block->style, W_block);
        b->lines->has_lines = 1;
        b->lines->own_flow = holds_items(b->block);
        append(b->block, b->lines);
        reopen(b, b->open);
    }
    return b->inner;
}

static void put_block(struct builder *b, struct box *box) {
    b->lines = NULL;
    box->within = b->open ? b->open->box : NULL;
    append(b->block, box);
}

// The items of a flex box or a grid can ask for another order.
static void put_in_order(struct box *all) {
    for (struct box *c = all->first, *next; c; c = next) {
        struct box *at = c->before;
        for (next = c->next; at && at->style->order > c->style->order; at = at->before)
            page_steps(1);
        if (at == c->before)
            continue;
        c->before->next = next;
        *(next ? &next->before : &all->last) = c->before;
        c->before = at;
        c->next = at ? at->next : all->first;
        c->next->before = c;
        *(at ? &at->next : &all->first) = c;
    }
}

// A box with nothing but lines doesn't need another one around them.
static void finish(struct builder *b) {
    if (b->between)
        finish(b->between);
    struct box *all = b->block, *only = all->first;
    if (holds_items(all))
        put_in_order(all);
    if (all->has_lines || !only || only != all->last || !only->has_lines || !only->is_anonymous || holds_items(all)
        || (all->kind != FLOW_BOX && all->kind != CELL_BOX && all->kind != CAPTION_BOX))
        return;
    all->has_lines = 1;
    all->first = only->first;
    all->last = only->last;
    for (struct box *c = all->first; c; c = c->next)
        c->parent = all;
}

// Only some things can be in a table, a row and so on. What can't gets boxes around it.
static int fits_in(int around, int kind) {
    switch (around) {
    case TABLE_BOX:
        return kind == ROWS_BOX || kind == ROW_BOX || kind == CAPTION_BOX || kind == COLUMNS_BOX || kind == COLUMN_BOX;
    case ROWS_BOX:
        return kind == ROW_BOX;
    case ROW_BOX:
        return kind == CELL_BOX;
    case COLUMNS_BOX:
        return kind == COLUMN_BOX;
    default:
        return kind < ROWS_BOX;
    }
}

static struct builder *place_for(struct builder *b, int kind) {
    const int around = b->block->kind;
    if (fits_in(around, kind)) {
        if (b->between)
            finish(b->between);
        b->between = NULL;
        return b;
    }
    const int missing = around == TABLE_BOX || around == ROWS_BOX ? ROW_BOX : around == ROW_BOX ? CELL_BOX : TABLE_BOX;
    if (!b->between || b->between->block->kind != missing) {
        struct box *box = anonymous(missing, b->block->style, missing == ROW_BOX ? W_table_row : missing == CELL_BOX ? W_table_cell
                                                              : b->open ? W_inline_table : W_table);
        box->own_flow = 1;
        box->on_line = missing == TABLE_BOX && b->open;
        if (box->on_line)
            append(line_place(b), box);
        else
            put_block(b, box);
        b->between = pool_take(&layout_pool, sizeof *b->between);
        b->between->block = box;
    }
    return place_for(b->between, kind);
}

// Counters. A new one is seen by everything that comes after it in the same part of the page.
struct counter { word name; int value, step; const struct node *scope; struct counter *older; };
static struct counter *counters, *outside;  // the second: those that can't be counted up here, because of "contain: style"
static int quote_depth;

static struct counter *find_counter(word name) {
    struct counter *c = counters;
    while (c && c->name != name)
        c = c->older;
    return c;
}

static struct counter *set_counter(word name, int value, const struct node *scope) {
    struct counter *c = find_counter(name);
    if (!c || c->scope != scope) {
        c = pool_take(&layout_pool, sizeof *c);
        *c = (struct counter){ name, value, 1, scope, counters };
        counters = c;
    }
    c->value = value;
    return c;
}

static struct counter *any_counter(word name, const struct node *scope) {
    struct counter *c = find_counter(name), *mine = counters;
    while (mine != outside && mine != c)
        mine = mine->older;
    if (c && mine == c && c != outside)
        return c;
    const int step = c ? c->step : 1;
    c = set_counter(name, 0, scope);
    c->step = step;
    return c;
}

static void count(const struct node *n, const struct style *s, const struct node *scope, int part) {
    if (!part && n->space == HTML && (n->name == W_ol || n->name == W_ul || n->name == W_menu || n->name == W_dir)) {
        const char *start = node_value(n, W_start);
        const int back = n->name == W_ol && node_has(n, W_reversed);
        int first = 1;
        if (back) {
            first = 0;
            for (const struct node *i = n->first; i; i = i->after)
                first += node_is(i, W_li);
        }
        first = start && n->name == W_ol ? atoi(start) : first;
        set_counter(W_list_item, first - (back ? -1 : 1), scope)->step = back ? -1 : 1;
    }
    for (int i = 0; i < s->reset_count; i++)
        set_counter(s->counter_reset[i].name, s->counter_reset[i].number, scope);
    int is_counted = 0;
    for (int i = 0; i < s->increment_count; i++) {
        any_counter(s->counter_increment[i].name, scope)->value += s->counter_increment[i].number;
        is_counted |= s->counter_increment[i].name == W_list_item;
    }
    if (s->display == W_list_item && !is_counted) {
        struct counter *c = any_counter(W_list_item, scope);
        c->value += c->step;
    }
    if (!part && node_is(n, W_li) && node_value(n, W_value))  // it counts like a "counter-set"
        any_counter(W_list_item, scope)->value = atoi(node_value(n, W_value));
    for (int i = 0; i < s->set_count; i++)
        any_counter(s->counter_set[i].name, scope)->value = s->counter_set[i].number;
}

typedef LIST(char) letters;
static void add_letters(letters *to, const char *text, size_t length) {
    for (size_t i = 0; i < length; i++)
        ADD(to) = text[i];
}

static void add_letters_of_number(letters *to, int number, word type) {
    static const struct { word name; const char *sign; } signs[] = { { W_disc, "\xe2\x80\xa2" }, { W_circle, "\xe2\x97\xa6" }, { W_square, "\xe2\x96\xaa" },
                                                                    { W_disclosure_open, "\xe2\x96\xbe" }, { W_disclosure_closed, "\xe2\x96\xb8" } };
    char text[64];
    int length = 0;
    for (size_t i = 0; i < sizeof signs / sizeof *signs; i++)
        if (type == signs[i].name) {
            add_letters(to, signs[i].sign, 3);
            return;
        }
    if ((type == W_armenian || type == W_upper_armenian || type == W_lower_armenian) && number > 0 && number < 10000) {
        for (int place = 3, unit = 1000; place >= 0; place--, unit /= 10)
            if (number / unit % 10)
                add_letters(to, text, write_utf8(text, (type == W_lower_armenian ? 0x560 : 0x530) + place * 9 + number / unit % 10));
        return;
    }
    if ((type == W_lower_alpha || type == W_lower_latin || type == W_upper_alpha || type == W_upper_latin || type == W_lower_greek) && number > 0) {
        const int greek = type == W_lower_greek, count = greek ? 24 : 26;
        uint32_t digits[16];
        for (int n = number; n > 0 && length < 16; n = (n - 1) / count)
            digits[length++] = (n - 1) % count;
        while (length--) {
            const uint32_t d = digits[length];
            const int size = write_utf8(text, greek ? 0x3b1 + d + (d > 16) : (type == W_upper_alpha || type == W_upper_latin ? 'A' : 'a') + d);
            add_letters(to, text, size);
        }
        return;
    }
    if ((type == W_lower_roman || type == W_upper_roman) && number > 0 && number < 4000) {
        static const struct { int value; const char *text; } parts[] = { { 1000, "m" }, { 900, "cm" }, { 500, "d" }, { 400, "cd" }, { 100, "c" }, { 90, "xc" },
            { 50, "l" }, { 40, "xl" }, { 10, "x" }, { 9, "ix" }, { 5, "v" }, { 4, "iv" }, { 1, "i" } };
        for (size_t i = 0; i < sizeof parts / sizeof *parts; i++)
            for (; number >= parts[i].value; number -= parts[i].value)
                for (const char *c = parts[i].text; *c; c++)
                    ADD(to) = type == W_upper_roman ? *c - 32 : *c;
        return;
    }
    length = snprintf(text, sizeof text, type == W_decimal_leading_zero ? "%02d" : "%d", number);
    add_letters(to, text, length);
}

static void add_counter(letters *to, struct tokens in, int all) {
    struct tokens name = css_split(&in, ','), join = all ? css_split(&in, ',') : in, type = in;
    if (name.at >= name.end || name.at->kind != NAME)
        return;
    const word own = word_of(name.at->text, name.at->length), style = type.at < type.end && type.at->kind == NAME ? type.at->name : W_decimal;
    if (style == W_none)
        return;
    const struct counter *found[64];
    int count = 0;
    for (const struct counter *c = counters; c && count < 64; c = c->older)
        if (c->name == own)
            found[count++] = c;
    if (!count)
        add_letters_of_number(to, 0, style);
    for (int i = all ? count - 1 : 0; i >= 0 && i < count; i--) {
        add_letters_of_number(to, found[i]->value, style);
        if (i && all && join.at < join.end && join.at->kind == STRING)
            add_letters(to, join.at->text, join.at->length);
    }
}

static void add_quote(letters *to, const struct style *s, int open, int is_shown) {
    static const char *const usual[] = { "\xe2\x80\x9c", "\xe2\x80\x9d", "\xe2\x80\x98", "\xe2\x80\x99" };
    if (!open && !quote_depth)       // nothing is open
        return;
    quote_depth -= !open;
    if (s->quote_count >= 0 && is_shown) {
        const int pairs = s->quote_count ? s->quote_count / 2 : 2, pair = quote_depth < pairs ? quote_depth : pairs - 1;
        if (s->quote_count && pairs)
            add_letters(to, s->quotes[pair * 2 + !open].text, s->quotes[pair * 2 + !open].length);
        else if (!s->quote_count)
            add_letters(to, usual[pair * 2 + !open], 3);
    }
    quote_depth += open;
}

// Text on the page.
static struct first { const struct style *style; struct node *node; } first_letter;  // still to come

static struct box *text_box(const char *text, size_t length, const struct style *style, struct node *node, int part) {
    struct box *t = new_box(TEXT_BOX, node, style);
    t->text = text;
    t->length = length;
    t->part = part;
    t->on_line = 1;
    return t;
}

static int is_all_blank(const char *text, size_t length, const struct style *s) {
    const int keeps_lines = s->white_space != W_collapse, keeps = keeps_lines && s->white_space != W_preserve_breaks;
    for (size_t i = 0; i < length; i++)
        if (!is_blank(text[i]) || keeps || (keeps_lines && text[i] == '\n'))
            return 0;
    return 1;
}

// The kinds of marks that belong to a first letter: all in front of it, and those that don't open anything behind it.
enum { NO_MARK, OPENS, OTHER_MARK };
typedef struct { int len, size; uint32_t *points; void *mem; void *(*again)(void *, void *, size_t); } range;  // like CharRange in QuickJS
void cr_init(range *r, void *mem, void *(*again)(void *, void *, size_t));
int unicode_general_category(range *r, const char *name);
static void *more_room(void *mem, void *old, size_t size) { return (void)mem, realloc(old, size); }

static int mark_kind(uint32_t c) {
    static const char *const kinds[] = { "Ps", "Pd", "Pe", "Pi", "Pf", "Po", "Pc" };
    static range ranges[7];
    if (c < 128 && (is_letter(c) || is_digit(c) || c <= ' '))
        return NO_MARK;
    for (int i = 0; i < 7; i++) {
        if (!ranges[i].points) {
            cr_init(&ranges[i], NULL, more_room);
            unicode_general_category(&ranges[i], kinds[i]);
        }
        for (int k = 0; k + 1 < ranges[i].len && ranges[i].points[k] <= c; k += 2)
            if (c < ranges[i].points[k + 1])
                return i < 2 ? OPENS : OTHER_MARK;
    }
    return NO_MARK;
}

static const struct style *style_kept_blanks(const struct style *around) {
    struct style *s = style_anonymous(around, W_inline);
    s->white_space = W_preserve;
    s->text_wrap = W_nowrap;
    return s;
}

static size_t first_letter_end(const char *text, size_t length, size_t *start) {
    const char *at = text, *end = text + length;
    while (at < end && is_blank(*at))
        at++;
    *start = at - text;
    for (const char *next = at; at < end; at = next) {
        const uint32_t c = read_utf8(&next, end);
        if (!mark_kind(c) && !(c < 128 ? is_blank(c) : c == 0xa0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200a)))
            break;
    }
    if (at == end)                   // nothing but marks
        return *start;
    read_utf8(&at, end);
    for (const char *next = at; at < end; at = next) {  // and what belongs to it
        const uint32_t c = read_utf8(&next, end);
        if (!(c >= 0x300 && c < 0x370) && mark_kind(c) != OTHER_MARK)
            break;
    }
    return at - text;
}

static void add_text(struct builder *b, const char *text, size_t length, const struct style *style, struct node *node, int part) {
    const int is_part = b->block->kind == TABLE_BOX || (b->block->kind >= ROWS_BOX && b->block->kind != CELL_BOX && b->block->kind != CAPTION_BOX);
    if (!length)
        return;
    size_t blanks = 0;
    while (blanks < length && is_blank(text[blanks]))
        blanks++;
    if (is_all_blank(text, length, style) || ((is_part || holds_items(b->block)) && blanks == length)) {
        const struct builder *in = b;
        while (in->between)
            in = in->between;
        if (is_part || in != b || !in->lines)
            return;
    }
    struct builder *at = place_for(b, TEXT_BOX);
    struct box *place = line_place(at);
    if (style->display == W_contents) {  // its letters can be bigger than those around it
        struct box *own = anonymous(INLINE_BOX, style, W_inline);
        own->on_line = 1;
        append(place, own);
        place = own;
    }
    if (first_letter.style && !is_all_blank(text, length, style)) {  // like a big one at the start of a story
        const struct style *s = first_letter.style;
        size_t start, end = first_letter_end(text, length, &start);
        first_letter.style = NULL;
        if (end > start) {
            struct box *big = new_box(s->floats != W_none ? FLOW_BOX : INLINE_BOX, first_letter.node, s);
            big->part = 4;
            big->on_line = 1;
            big->own_flow = big->has_lines = big->kind == FLOW_BOX;
            append(place, big);
            append(big, text_box(text + start, end - start, s, node, part));
            text += end;
            length -= end;
        }
    }
    if (length)
        append(place, text_box(text, length, style, node, part));
}

static struct box *image_box(struct node *n, const struct style *s, struct file *image, int part) {
    struct box *b = new_box(REPLACED_BOX, n, s);
    b->part = part;
    b->image = image;
    b->on_line = 1;
    float w = 0, h = 0, ratio = 0;
    if (image && picture_size(image, &w, &h, &ratio)) {
        if (!w && !h && !ratio)
            w = 300, h = 150;
        b->natural_w = w ? w : NOTHING;
        b->natural_h = h ? h : NOTHING;
        b->ratio = ratio;
    } else if (!part && node_is(n, W_canvas)) {
        b->natural_w = number_in(n, W_width, 300);
        b->natural_h = number_in(n, W_height, 150);
        b->ratio = b->natural_w / b->natural_h;
    } else if (part || (n->name != W_video && n->name != W_iframe && n->name != W_object && n->name != W_embed)) {  // these have the usual size
        b->natural_w = b->natural_h = 0;
    }
    if ((s->apart | s->contain) & APART_WIDTH)  // its size has nothing to do with the picture
        b->natural_w = length_of(s->empty_width, 0) == NOTHING ? 0 : length_of(s->empty_width, 0), b->ratio = 0;
    if ((s->apart | s->contain) & APART_HEIGHT)
        b->natural_h = length_of(s->empty_height, 0) == NOTHING ? 0 : length_of(s->empty_height, 0), b->ratio = 0;
    return b;
}

static void add_made_text(struct builder *b, letters *text, const struct style *s, struct node *n, int part) {
    if (text->count)
        add_text(b, pool_copy(&layout_pool, text->items, text->count), text->count, s, n, part);
    text->count = 0;
}

// What "content" says for ::before and ::after.
static void add_content(struct builder *b, struct node *n, const struct style *s, int part) {
    struct tokens t = s->content;
    letters text = { 0 };
    for (; t.at < t.end; t.at += t.at->kind == FUNCTION ? t.at->length + 2 : 1) {
        const struct token *a = t.at;
        const struct tokens in = { a + 1, a->kind == FUNCTION && a + 1 + a->length < t.end ? a + 1 + a->length : t.end };
        struct image image = { 0 };
        struct tokens copy = t;
        if (a->kind == MARK && a->name == '/')  // what comes now is for people who listen to the page
            break;
        if (a->kind == STRING)
            add_letters(&text, a->text, a->length);
        else if (a->kind == NAME && (a->name == W_open_quote || a->name == W_close_quote || a->name == W_no_open_quote || a->name == W_no_close_quote))
            add_quote(&text, s, a->name == W_open_quote || a->name == W_no_open_quote, a->name == W_open_quote || a->name == W_close_quote);
        else if (a->kind == FUNCTION && (a->name == W_counter || a->name == W_counters))
            add_counter(&text, in, a->name == W_counters);
        else if (a->kind == FUNCTION && a->name == W_attr && in.at < in.end) {
            const char *value = node_value(n, in.at->name);
            css_shows(in.at->name);
            add_letters(&text, value ? value : "", value ? strlen(value) : 0);
        } else if ((a->kind == ADDRESS || a->kind == FUNCTION) && read_image(&copy, &(struct context){ s, s, 0 }, &image) && image.kind == FROM_ADDRESS) {
            add_made_text(b, &text, s, n, part);
            first_letter.style = NULL;
            append(line_place(place_for(b, REPLACED_BOX)), image_box(n, style_anonymous(s, W_inline), page_file(image.address, image.length, PICTURES), part));
        }
    }
    add_made_text(b, &text, s, n, part);
    free(text.items);
}

// The mark in front of an item of a list.
static struct marker *make_marker(const struct style *item, const struct style *s) {
    struct marker *m = pool_take(&layout_pool, sizeof *m);
    const struct counter *c = find_counter(W_list_item);
    const word type = item->list_type;
    struct file *picture = item->list_image.kind == FROM_ADDRESS ? page_file(item->list_image.address, item->list_image.length, PICTURES) : NULL;
    letters text = { 0 };
    float ratio;
    m->style = s;
    m->kind = MARK_TEXT;
    if (s->has_content) {
        if (s->has_content < 0)
            return NULL;
        for (const struct token *a = s->content.at; a < s->content.end; a += a->kind == FUNCTION ? a->length + 2 : 1) {
            if (a->kind == STRING)
                add_letters(&text, a->text, a->length);
            else if (a->kind == FUNCTION && (a->name == W_counter || a->name == W_counters))
                add_counter(&text, (struct tokens){ a + 1, a + 1 + a->length }, a->name == W_counters);
        }
    } else if (picture && picture_size(picture, &m->w, &m->h, &ratio)) {
        m->image = picture;
        m->kind = MARK_IMAGE;
        picture_fill_in(&m->w, &m->h, ratio, item->font_size, item->font_size);
        return m;
    } else if (item->list_mark) {
        add_letters(&text, item->list_mark, item->list_mark_length);
    } else if (type == W_none) {
        return NULL;
    } else if (type == W_disc || type == W_circle || type == W_square || type == W_disclosure_open || type == W_disclosure_closed) {
        m->kind = type == W_disc ? DISC : type == W_circle ? CIRCLE : type == W_square ? SQUARE : type == W_disclosure_open ? OPENED : CLOSED;
        return m;
    } else {
        add_letters_of_number(&text, c ? c->value : 1, type);
        add_letters(&text, ". ", 2);
    }
    m->text = pool_copy(&layout_pool, text.items ? text.items : "", text.count);
    m->length = text.count;
    free(text.items);
    return m;
}

static void add_marker(struct builder *b, struct node *n, const struct style *item, const struct style *s) {
    if (!s) {
        struct style *usual = style_anonymous(item, W_inline);
        usual->text_transform = W_none;
        s = usual;
    }
    struct marker *m = make_marker(item, s);
    if (!m)
        return;
    if (item->list_position == W_outside && item->display == W_list_item) {
        b->block->marker = m;
        return;
    }
    if (m->kind == MARK_TEXT) {
        struct box *mark = new_box(INLINE_BOX, n, s);
        mark->part = 3;
        mark->on_line = 1;
        append(line_place(b), mark);
        append(mark, text_box(m->text, m->length, style_kept_blanks(s), n, 3));
        return;
    }
    struct style *shape = style_anonymous(item, W_inline);
    struct box *mark = m->kind == MARK_IMAGE ? image_box(n, shape, m->image, 3) : new_box(REPLACED_BOX, n, shape);
    if (m->kind != MARK_IMAGE) {
        const float up = letters_up(item);
        const int is_arrow = m->kind == OPENED || m->kind == CLOSED;
        mark->marker = m;
        mark->natural_w = mark->natural_h = is_arrow ? item->font_size * 0.66f : floorf((floorf(up * 2 / 3) + 1) / 2);
        shape->margin[LEFT] = (struct length){ .px = is_arrow ? 0 : -1 };
        shape->margin[RIGHT] = (struct length){ .px = item->font_size * (is_arrow ? 0.4f : 1) };
        shape->vertical_align = W_length;
        shape->vertical = (struct length){ .px = is_arrow ? 0 : up - floorf(3 * (up - floorf(up * 2 / 3)) / 2) - mark->natural_h };
    }
    mark->part = 3;
    mark->on_line = 1;
    append(line_place(b), mark);
}

// Instead of a picture that isn't there: a small symbol, and the text that says what's on it.
static struct box *missing_picture(struct node *n) {
    const char *alt = node_value(n, W_alt);
    struct style *s = pool_take(&layout_pool, sizeof *s), *left = style_anonymous(n->style, W_block);
    *s = *n->style;
    if (s->display == W_inline) {
        s->display = W_inline_block;
        if (s->width.kind == AUTO || s->height.kind == AUTO || (alt && *alt && page_age != OLD))  // it was only meant for the picture
            s->width = s->height = (struct length){ .kind = AUTO };
        else
            s->overflow_x = s->overflow_y = W_hidden;
        s->ratio = 0;
    }
    struct box *b = new_box(FLOW_BOX, n, s);
    b->has_lines = 1;
    if (alt ? !*alt : !node_value(n, W_src))
        return b;
    left->floats = W_left;
    struct box *symbol = new_box(REPLACED_BOX, NULL, left);
    symbol->natural_w = symbol->natural_h = 16;
    symbol->is_missing = 1;
    append(b, symbol);
    if (alt)
        append(b, text_box(alt, strlen(alt), s, n, 0));
    return b;
}

static void add_node(struct builder *b, struct node *n);
static void add_box(struct builder *b, struct node *n, const struct style *s, int part);

// The part around it that has a box.
static struct node *boxed_parent(struct node *n) {
    do
        n = shown_parent(n);
    while (n && n->style && n->style->display == W_contents);
    return n;
}

static void add_inside(struct builder *b, struct node *n) {
    struct counter *before = counters, *before_outside = outside;
    static int FLEETING depth;
    const int quotes = quote_depth, is_apart = n->style && n->style->apart & APART_NUMBERS;
    const int is_closed = node_is(n, W_details) && !node_has(n, W_open);
    if (depth > 500)
        return;
    depth++;
    if (is_apart)
        outside = counters;
    if (n->style && n->style->display == W_list_item)
        add_marker(b, n, n->style, n->marker_style);
    if (n->before_style)
        add_box(b, n, n->before_style, 1);
    for (struct node *c = shown_first(n); c; c = shown_after(c))
        if (!is_closed || c->kind == ELEMENT)  // the style sheet only knows how to hide these
            add_node(b, c);
    if (n->after_style)
        add_box(b, n, n->after_style, 2);
    if (is_closed) {             // there's an empty box instead of what's hidden, so the last margin stays inside
        struct box *rest = new_box(FLOW_BOX, NULL, style_anonymous(n->style, W_block));
        rest->own_flow = rest->is_anonymous = 1;
        put_block(place_for(b, FLOW_BOX), rest);
    }
    depth--;
    if (!n->style || n->style->display != W_contents)
        counters = before;
    outside = before_outside;
    quote_depth = is_apart ? quotes : quote_depth;
}

// An inline part that's faded, moved and so on as a whole can't be taken apart when there are blocks in it.
static int must_stay_whole(const struct node *n) {
    const struct style *s = n->style;
    if (s->opacity >= 1 && !s->filter_count && !(s->position == W_relative && s->has_z))
        return 0;
    for (const struct node *c = shown_first(n); c; c = shown_next(c, n))
        if (c->kind == ELEMENT && c->style && (c->style->display == W_block || c->style->display == W_flex || c->style->display == W_grid
                                               || c->style->display == W_table) && c->style->floats == W_none && c->style->position != W_absolute)
            return 1;
    return 0;
}

static int kind_of(const struct style *s) {
    switch (s->display) {
    case W_inline: case W_ruby:
        return INLINE_BOX;
    case W_flex: case W_inline_flex:
        return FLEX_BOX;
    case W__webkit_box: case W__webkit_inline_box:  // the old way to say flex. Upright, it's mostly used to cut off text after some lines
        return s->box_orient == W_vertical || s->box_orient == W_block_axis ? FLOW_BOX : FLEX_BOX;
    case W_grid: case W_inline_grid:
        return GRID_BOX;
    case W_table: case W_inline_table:
        return TABLE_BOX;
    case W_table_row_group: case W_table_header_group: case W_table_footer_group:
        return ROWS_BOX;
    case W_table_row:
        return ROW_BOX;
    case W_table_cell:
        return CELL_BOX;
    case W_table_caption:
        return CAPTION_BOX;
    case W_table_column_group:
        return COLUMNS_BOX;
    case W_table_column:
        return COLUMN_BOX;
    default:
        return FLOW_BOX;
    }
}

static int is_on_line(const struct style *s) {
    return s->display == W_inline || s->display == W_inline_block || s->display == W_inline_flex || s->display == W_inline_grid
           || s->display == W_inline_table || s->display == W__webkit_inline_box || s->display == W_ruby;
}

static int has_own_flow(const struct box *b, int is_item) {
    const struct style *s = b->style;
    return b->kind != FLOW_BOX || is_item || is_on_line(s) || is_loose(b) || s->display == W_flow_root || s->display == W__webkit_box
           || is_scroller(b) || s->apart & OWN_FLOW || s->align_content != W_normal || s->columns || s->column_span == W_all || s->column_width.kind != AUTO
           || (b->node && !b->part && (node_is(b->node, W_button) || node_is(b->node, W_fieldset) || (b->node->parent && b->node->parent->kind == DOCUMENT)));
}

// The title of a fieldset sits on its border. It's never one of the boxes in it.
static int is_title(const struct builder *b, const struct box *box) {
    const struct box *around = b->block;
    return node_is(box->node, W_legend) && !box->part && !is_loose(box) && !b->open && around->node == boxed_parent(box->node) && !around->part
           && node_is(around->node, W_fieldset) && !around->legend;
}

static void put(struct builder *b, struct box *box) {
    if (is_title(b, box))
        b->block->legend = box, box->parent = b->block, box->own_flow = 1;
    else if (is_loose(box) && !holds_items(b->block)) {
        struct box *place = b->lines ? b->inner : is_out(box) && box->style->was_inline ? line_place(b) : b->block;  // it stays where it would be in a line
        box->within = b->open && place == b->block ? b->open->box : NULL;
        append(place, box);
    } else if (box->on_line)
        append(line_place(b), box);
    else
        put_block(b, box);
    for (struct box *in = box->parent; is_out(box) && in && !in->has_out; in = in->parent)
        in->has_out = 1;
}

// "content" can put a picture in the place of a part.
static struct file *picture_instead(const struct style *s) {
    struct image image = { 0 };
    struct tokens t = s->content;
    if (s->has_content <= 0 || !read_image(&t, &(struct context){ s, s, 0 }, &image) || image.kind != FROM_ADDRESS)
        return NULL;
    struct file *f = page_file(image.address, image.length, PICTURES);
    return f && f->state != MISSING ? f : NULL;
}

static void add_box(struct builder *b, struct node *n, const struct style *s, int part) {
    if (part && (s->has_content <= 0 || s->display == W_none))
        return;
    if (s->display != W_contents)
        count(n, s, part ? n : boxed_parent(n), part);
    if (s->display == W_contents) {
        if (part)
            add_content(b, n, s, part);
        else if (!is_picture(n) && field_kind(n) == NO_FIELD)
            add_inside(b, n);
        return;
    }
    struct box *box = part ? NULL : field_box(n);
    struct file *picture = box || part ? NULL : picture_instead(s);
    if (picture)
        box = image_box(n, s, picture, 0);
    if (!box && !part && is_picture(n))
        box = image_box(n, s, n->space == SVG ? NULL : picture_file(n), 0);
    else if (!box && !part && node_is(n, W_img))
        box = missing_picture(n);
    if (box && box->kind == REPLACED_BOX && !part && n->space == SVG)
        svg_size(n, &box->natural_w, &box->natural_h, &box->ratio);
    const int is_made = box != NULL, with_parts = !part && !is_made && is_check(n);
    const int never_inline = !part && (node_is(n, W_button) || node_is(n, W_fieldset) || with_parts);  // these always stay in one piece
    if (with_parts && s->appearance != W_none && (s->width.kind == AUTO || s->height.kind == AUTO)) {
        struct style *own = pool_take(&layout_pool, sizeof *own);
        *own = *s;
        own->width = s->width.kind == AUTO ? (struct length){ .px = CHECK_SIZE } : s->width;
        own->height = s->height.kind == AUTO ? (struct length){ .px = CHECK_SIZE } : s->height;
        s = own;
    }
    const int is_like_cell = kind_of(s) >= ROWS_BOX && (is_made || never_inline);  // these can't be a part of a table
    if (!box)
        box = new_box(never_inline && (s->display == W_inline || is_like_cell) ? FLOW_BOX : kind_of(s), n, s);
    box->part = part;
    box->stays_whole = box->kind == INLINE_BOX && !part && must_stay_whole(n);
    box->kind = box->stays_whole ? FLOW_BOX : box->kind;
    b = place_for(b, box->kind);
    const int keeps_lines = !holds_items(b->block) || b->block->style->display == W__webkit_box || b->block->style->display == W__webkit_inline_box;
    box->on_line = (is_on_line(s) || is_like_cell) && !box->stays_whole && !is_loose(box) && keeps_lines;  // the old way to say flex does
    box->own_flow = has_own_flow(box, holds_items(b->block)) && !box->stays_whole;
    const struct first before = first_letter;
    if (box->kind != INLINE_BOX && (box->on_line || is_loose(box) || box->kind != FLOW_BOX))  // the first letter of what's around it isn't in there
        first_letter.style = NULL;
    put(b, box);
    if (box->kind == INLINE_BOX) {
        struct open open = { box, b->open };
        b->open = &open;
        b->inner = box;
        if (part)
            add_content(b, n, s, part);
        else
            add_inside(b, n);
        line_place(b);           // it also goes on behind the last block in it
        b->open = open.around;
        b->inner = open.box->parent;
        return;
    }
    first_letter = is_loose(box) ? before : first_letter;
    if (is_made || (s->content_visibility == W_hidden && s->apart))
        return;
    box->centers = box->kind == FLOW_BOX && !part && node_is(n, W_button);
    struct builder in = { .block = box };
    if (is_loose(box))
        first_letter.style = NULL;
    if (!part && n->letter_style && (box->kind == FLOW_BOX || box->kind == CELL_BOX || box->kind == CAPTION_BOX))
        first_letter.style = n->letter_style, first_letter.node = n;
    if (part && s->display == W_list_item)
        add_marker(&in, n, s, NULL);
    if (part)
        add_content(&in, n, s, part);
    else
        add_inside(&in, n);
    finish(&in);
    first_letter = is_loose(box) ? before : first_letter;
}

static void add_node(struct builder *b, struct node *n) {
    if (b->block->kind == COLUMN_BOX || (b->block->kind == COLUMNS_BOX && !(n->kind == ELEMENT && n->style && kind_of(n->style) == COLUMN_BOX)))
        return;                  // a column only says how wide it is
    if (n->kind == TEXT) {
        const struct node *around = shown_parent(n);
        if (around && around->style)
            add_text(b, n->text, n->length, around->style, n, 0);
        return;
    }
    if (n->kind != ELEMENT || !n->style || n->style->display == W_none)
        return;
    if ((node_is(n, W_br) || node_is(n, W_wbr)) && n->style->display != W_contents) {
        struct builder *at = place_for(b, TEXT_BOX);
        struct box *end = new_box(n->name == W_br ? BREAK_BOX : CHANCE_BOX, n, n->style);
        end->on_line = 1;
        first_letter.style = n->name == W_br ? NULL : first_letter.style;
        append(line_place(at), end);
        return;
    }
    add_box(b, n, n->style, 0);
}

struct box *boxes_make(struct node *root) {
    counters = outside = NULL;
    quote_depth = 0;
    for (struct node *n = now.page.root; n; n = node_next(n, NULL))
        n->box = NULL;
    first_letter.style = NULL;
    memset(made, 0, sizeof made);
    struct box *all = anonymous(FLOW_BOX, root->style, W_block);
    all->own_flow = 1;
    struct builder b = { .block = all };
    add_node(&b, root);
    finish(&b);
    return all;
}
