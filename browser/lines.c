// Puts text, and everything that stands in it, into lines.
#include "picture.h"

enum { WORD, BLANKS, TAB, NEW_LINE, STARTS, ENDS, WHOLE, SIDE, AWAY };
struct bit {                     // the smallest thing that a line is made of
    uint8_t kind;                // STARTS and ENDS are the sides of an inline box, WHOLE is a box, SIDE is a float
    uint8_t can_end;             // a line can end behind it. 2 is with a hyphen
    uint8_t drops;               // it's blank, and disappears at the start and the end of a line
    uint8_t is_apart;            // the next letter has another font, so it doesn't get closer
    struct box *box;
    uint32_t start, length;      // its letters
    float w;
    float up, down;              // how far those reach that aren't in the usual font
};

// Letters.
static int is_blank_letter(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int is_invisible(uint32_t c) {
    return c < 32 || c == 0xad || (c >= 0x200b && c <= 0x200f) || (c >= 0x202a && c <= 0x202e) || (c >= 0x2060 && c <= 0x2064) || c == 0xfeff
           || (c >= 0xfe00 && c <= 0xfe0f) || (c >= 0x7f && c < 0xa0) || (c >= 0xe0000 && c <= 0xe0fff);
}

static int is_in(uint32_t c, const char *list) {
    return c < 127 && c && strchr(list, (int)c);
}

// A letter as a big or a small one. That can be more than one, like "SS" for the German sharp s. Returns how many. QuickJS knows them all.
enum { TO_BIG, TO_SMALL };
int lre_case_conv(uint32_t *letters, uint32_t letter, int way);

uint32_t letter_upper(uint32_t c) {
    uint32_t letters[3];
    return c - 'a' < 26 ? c - 32 : c < 128 || lre_case_conv(letters, c, TO_BIG) != 1 ? c : letters[0];
}

struct letter letter_of(const struct style *s, uint32_t c) {
    float size = s->font_size;
    if (s->small_caps && s->fake_caps != W_none && (letter_upper(c) != c || s->small_caps == W_all_small_caps)) {
        c = letter_upper(c);
        size *= 0.7f;
    }
    size = letter_size(size);
    if (c > 0xa0 && is_invisible(c))
        return (struct letter){ s->fonts->first, -1, size, 0, 0 };
    const struct sign *sign = font_sign(s->fonts, c);
    return (struct letter){ sign->font, sign->glyph, size, sign->advance * floorf(size * 64) / 64, sign->shift * size };
}

// Some characters are only an emoji if the one behind them says so. A digit needs two of those, and is a key then.
static uint32_t look_ahead(uint32_t c, const char *at, const char *end) {
    const int is_key = c < 0x80;
    if (at == end || (uint8_t)*at < 0xe2 || (is_key && !is_in(c, "#*0123456789")))
        return 0;
    uint32_t next = read_utf8(&at, end);
    if (is_key && next == 0xfe0f && at < end)
        next = read_utf8(&at, end);
    return next == 0x20e3 || (!is_key && is_added(next) && next != 0xfe0e) ? AS_EMOJI : next == 0xfe0e ? AS_TEXT : 0;
}

static struct letter read_letter(const struct style *s, const char **at, const char *end, uint32_t *character) {
    *character = read_utf8(at, end);
    const uint32_t as = look_ahead(*character, *at, end);
    return letter_of(s, as | (s->text_transform == W_uppercase ? letter_upper(*character) : *character));  // for fields
}

static int join_emoji(const struct letters *l, struct letter *first, int *glyphs, int most) {
    const char *at = l->at;
    int count = 1, joined = 0;
    while (most && count < MOST_JOINED && at < l->end && (glyphs[count] = font_glyph(first->font, read_utf8(&at, l->end))))
        count++;
    if (count > 1 && (joined = font_join(first->font, glyphs, count, 0)))
        first->glyph = glyphs[0];
    at = l->at;
    for (int i = 0; i < joined; i++)
        read_utf8(&at, l->end);
    while (at < l->end && read_utf8(&at, l->end) == 0xfe0f)
        joined++;
    return joined;
}

// Some letters become one glyph together, like "fi", or like the name of an icon. Returns how many more of them are in it.
static int join(const struct letters *l, struct letter *first) {
    const int is_spaced = l->style->letter_spacing != 0 || l->style->fonts->no_joins, most = font_joins(first->font, first->glyph, is_spaced);
    const char *at = l->at;
    int glyphs[MOST_JOINED], count = 0;
    glyphs[count++] = first->glyph;
    if (first->font->emoji_sign)
        return join_emoji(l, first, glyphs, most);
    while (count < most && at < l->end) {
        uint32_t character;
        const struct letter next = read_letter(l->style, &at, l->end, &character);
        if (next.font != first->font || next.size != first->size)
            break;
        glyphs[count++] = next.glyph;
    }
    const int joined = count > 1 ? font_join(first->font, glyphs, count, is_spaced) : 0;
    if (joined) {
        first->glyph = glyphs[0];
        first->advance = font_advance(first->font, first->glyph) * floorf(first->size * 64) / 64;
    }
    return joined;
}

int next_letter(struct letters *l) {
    if (l->at >= l->end)
        return 0;
    const struct style *s = l->style;
    if (l->joined) {
        l->character = read_utf8(&l->at, l->end);
        l->joined--;
        l->x += l->wide;
        l->wide = l->now.font->emoji_sign ? 0 : l->wide;  // nothing can come between the parts of an emoji
        l->now.glyph = -1;
        return 1;
    }
    struct letter now = read_letter(s, &l->at, l->end, &l->character);
    const float extra = s->letter_spacing + (l->character == ' ' || l->character == 0xa0 ? s->word_spacing + l->stretch : 0);
    l->joined = join(l, &now);
    l->x += l->wide;
    if (l->now.font == now.font && l->now.size == now.size && !s->fonts->no_kerning)
        l->x += font_kern(now.font, l->glyph, now.glyph) * now.size;
    l->wide = (now.advance + extra) / (now.font->emoji_sign ? 1 : l->joined + 1);
    l->now = now;
    l->glyph = now.glyph;
    return 1;
}

float text_width(const struct style *s, const char *text, size_t length) {
    struct letters l = { .at = text, .end = text + length, .style = s };
    while (next_letter(&l))
        ;
    return l.x + l.wide;
}

// Where a line can end inside a word. This is what other browsers do, measured letter by letter.
static const struct { uint32_t from, to; } wide_signs[] = {  // most emojis
    { 0x231a, 0x231b }, { 0x23f0, 0x23f3 }, { 0x2600, 0x2603 }, { 0x2614, 0x2615 }, { 0x2618, 0x2618 },
    { 0x261a, 0x261f }, { 0x2639, 0x263b }, { 0x2668, 0x2668 }, { 0x267f, 0x267f }, { 0x26bd, 0x26c8 },
    { 0x26cd, 0x26cd }, { 0x26cf, 0x26d1 }, { 0x26d3, 0x26d4 }, { 0x26d8, 0x26d9 }, { 0x26dc, 0x26dc },
    { 0x26df, 0x26e1 }, { 0x26ea, 0x26ea }, { 0x26f1, 0x26f5 }, { 0x26f7, 0x26fa }, { 0x26fd, 0x2704 },
    { 0x2708, 0x270d }, { 0x2764, 0x2764 }, { 0x1f000, 0x1f0ff }, { 0x1f1ae, 0x1f39b }, { 0x1f39e, 0x1f3b4 },
    { 0x1f3b7, 0x1f3bb }, { 0x1f3bd, 0x1f49f }, { 0x1f4a1, 0x1f4a1 }, { 0x1f4a3, 0x1f4a3 }, { 0x1f4a5, 0x1f4ae },
    { 0x1f4b0, 0x1f4b0 }, { 0x1f4b3, 0x1f4ff }, { 0x1f507, 0x1f516 }, { 0x1f525, 0x1f531 }, { 0x1f54a, 0x1f5d3 },
    { 0x1f5dc, 0x1f5f3 }, { 0x1f5fa, 0x1f64f }, { 0x1f680, 0x1f6ff }, { 0x1f774, 0x1f776 }, { 0x1f77b, 0x1f77f },
    { 0x1f7d5, 0x1f7ff }, { 0x1f90c, 0x1f9ff }, { 0x1fa58, 0x1faff },
};

static int is_wide(uint32_t c) {  // Chinese, Japanese and Korean, too
    for (size_t i = 0; c >= 0x231a && i < sizeof wide_signs / sizeof *wide_signs && c >= wide_signs[i].from; i++)
        if (c <= wide_signs[i].to)
            return 1;
    return (c >= 0x2e80 && c <= 0x9fff && !(c >= 0x3000 && c <= 0x3002) && !(c >= 0x3008 && c <= 0x3011)) || (c >= 0xac00 && c <= 0xd7af)
           || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xff10 && c <= 0xff5a && !(c >= 0xff1a && c <= 0xff20) && c != 0xff3b && c != 0xff3d)
           || (c >= 0xff66 && c <= 0xff9f) || (c >= 0x20000 && c <= 0x3ffff);
}

static int is_closing(uint32_t c) {
    return is_in(c, "!),.:;?]}/%") || c == 0x2019 || c == 0x201d || c == 0xbb || (c >= 0x3001 && c <= 0x3002) || c == 0x2026 || c == 0x2013 || c == 0x2010
           || (c >= 0x3008 && c <= 0x3011 && c % 2) || c == 0xff01 || c == 0xff09 || c == 0xff0c || c == 0xff0e || c == 0xff1a || c == 0xff1b
           || c == 0xff1f || c == 0xff3d || c == 0xff5d || c == 0x30fc || c == 0xb0 || c == 0xa2 || c == 0x2032;
}

static int is_opening(uint32_t c) {
    return is_in(c, "([{$") || c == 0x2018 || c == 0x201c || c == 0xab || (c >= 0x3008 && c <= 0x3011 && c % 2 == 0) || c == 0xff08 || c == 0xff3b
           || c == 0xff5b || c == 0x20ac || c == 0xa3 || c == 0x2212 || c == 0x2116;
}

static int is_word_letter(uint32_t c) {
    return (c | 32) - 'a' < 26 || c - '0' < 10 || c >= 0xc0;
}

static int breaks_between(uint32_t a, uint32_t b, uint32_t before_a) {
    if (is_added(b) || a == 0x200d)
        return 0;
    if (a < 127 && b < 127) {
        if (a == '-')
            return !is_in(b, "!$),./:;?]}") && (!(b >= '0' && b <= '9') || is_word_letter(before_a));
        if (a == '?')
            return !is_in(b, "!\"'),./:;?]}");
        return is_in(b, "([{<") && is_in(a, "!\"#%&)*+,.:;=>\\]|}~");
    }
    if (a == 0xa0 || b == 0xa0 || a == 0x202f || b == 0x202f || a == 0x2007 || b == 0x2007 || a == 0x2011)
        return 0;
    if (a == 0x2014 || b == 0x2014)
        return a != b && !is_opening(a) && !is_closing(b) && b != '-';
    if (is_closing(b) || is_opening(a))
        return 0;
    if ((a >= 0x2000 && a <= 0x200a) || a == 0x2026 || a == 0x3000)
        return 1;
    if (a == 0x2013 || a == 0x2010)
        return is_word_letter(b) && (!is_blank_letter(before_a) || (b >= '0' && b <= '9'));
    return (is_wide(a) && b != '-' && b != '"' && b != '\'') || (is_wide(b) && a != '"' && a != '\'' && a != '/');
}

// "word-break: break-all" cuts words everywhere, but keeps signs at their words. "line-break: anywhere" doesn't.
static int cuts_words(const struct style *s) {
    return s->word_break == W_break_all || s->line_break == W_anywhere;
}

static int can_tear(const struct style *s, uint32_t a, uint32_t b) {
    if (is_added(b) || a == 0x200d)
        return 0;
    return s->line_break == W_anywhere || (!is_closing(b) && !is_opening(a) && !is_in(a, "\"'") && !is_in(b, "\"'-") && a != 0xa0 && b != 0xa0);
}

// First, everything in the box is cut into bits.
struct collector {
    struct lines *l;
    int after_blank;             // the next blanks are too many
    int starts_word;             // for "text-transform: capitalize"
    uint32_t last, before_last;  // letters
    int may_break;               // between the last letter and the next one, even if that one is in a part without line breaks
    int flag_letters;            // how many are right before. Two of them make up a flag
    const struct style *tears;   // of the last text, if its words can be cut everywhere
    size_t solid;                // the number of the last bit that isn't the side of a box, plus 1
};

static size_t add_bit(struct collector *c, int kind, struct box *box) {
    struct { struct bit *items; size_t count, room; } list = { c->l->bits, c->l->bit_count, c->l->bit_room };
    ADD(&list) = (struct bit){ .kind = kind, .box = box, .start = c->l->length };
    c->l->bits = list.items;
    c->l->bit_count = list.count;
    c->l->bit_room = list.room;
    return list.count - 1;
}

static void add_letter(struct collector *c, size_t bit, uint32_t letter) {
    struct lines *l = c->l;
    if (l->room - l->length < 4) {
        struct { char *items; size_t count, room; } text = { l->text, l->length, l->room };
        text.count = text.room;
        ADD(&text) = 0;
        l->text = text.items;
        l->room = text.room;
    }
    const int size = write_utf8(l->text + l->length, letter);
    l->length += size;
    l->bits[bit].length += size;
}

static void end_line(struct collector *c, struct box *box) {
    c->solid = add_bit(c, NEW_LINE, box) + 1;
    add_letter(c, c->solid - 1, '\n');  // only for copying the text
    c->l->bits[c->solid - 1].length = 0;
    c->last = '\n';
}

static void collect_text(struct collector *c, struct box *t) {
    const struct style *s = t->style;
    const int keeps_lines = s->white_space != W_collapse, keeps = keeps_lines && s->white_space != W_preserve_breaks;
    const int wraps = s->text_wrap == W_wrap || s->white_space == W_break_spaces;
    size_t word = 0;             // the bit that gets the next letters, plus 1
    if (c->solid && c->l->bits[c->solid - 1].box->style->fonts != s->fonts)
        c->l->bits[c->solid - 1].is_apart = 1;
    for (const char *at = t->text, *end = at + t->length; at < end;) {
        uint32_t letter = read_utf8(&at, end);
        if (is_blank_letter(letter)) {
            word = 0;
            c->starts_word = 1;
            if (letter == '\n' && keeps_lines) {
                if (c->solid && c->l->bits[c->solid - 1].drops && !keeps)
                    c->l->bits[c->solid - 1].drops = 2;  // it isn't there at all
                end_line(c, t);
                c->after_blank = !keeps;
                continue;
            }
            if (letter == '\r' || (!keeps && c->after_blank)) {
                if (wraps && c->solid && c->l->bits[c->solid - 1].kind == BLANKS)
                    c->l->bits[c->solid - 1].can_end = 1;  // it isn't there, but the line can still end here
                continue;
            }
            if (letter == '\t' && keeps) {
                const size_t tab = add_bit(c, TAB, t);
                add_letter(c, tab, ' ');
                c->l->bits[tab].can_end = wraps;
                c->solid = tab + 1;
                c->after_blank = 0;
                c->last = letter;
                continue;
            }
            const int goes_on = keeps && c->solid == c->l->bit_count && c->solid && c->l->bits[c->solid - 1].kind == BLANKS && c->l->bits[c->solid - 1].box == t;
            if (s->white_space == W_break_spaces && s->line_break == W_anywhere && c->solid)
                c->l->bits[c->solid - 1].can_end = 1;
            const size_t blank = goes_on ? c->solid - 1 : add_bit(c, s->white_space == W_break_spaces ? WORD : BLANKS, t);  // those take their place like letters
            c->l->bits[blank].can_end = wraps;
            c->l->bits[blank].drops = !keeps;
            add_letter(c, blank, ' ');
            c->solid = blank + 1;
            c->after_blank = !keeps;
            c->before_last = c->last;
            c->last = ' ';
            continue;
        }
        const int is_part = is_added(letter) && c->last > ' ' && c->last != 0xfffc && font_glyph(font_emojis(), c->last);  // of an emoji
        if (is_invisible(letter) && !is_part) {
            if (letter > 0xa0 && (!c->solid || c->l->bits[c->solid - 1].kind != WORD)) {  // even a line with nothing else has its height
                c->solid = word = add_bit(c, WORD, t) + 1;
                c->after_blank = 0;
            }
            if (((letter == 0xad && s->hyphens != W_none) || letter == 0x200b) && c->solid && wraps) {
                if (!c->l->bits[c->solid - 1].can_end)
                    c->l->bits[c->solid - 1].can_end = letter == 0xad ? 2 : 1;
                word = 0;
            }
            continue;
        }
        uint32_t letters[3] = { letter };
        const int gets_big = s->text_transform == W_uppercase || (s->text_transform == W_capitalize && c->starts_word);
        const int count = gets_big || s->text_transform == W_lowercase ? lre_case_conv(letters, letter, gets_big ? TO_BIG : TO_SMALL) : 1;
        letter = letters[0];
        c->flag_letters = letter - 0x1f1e6 < 26 ? c->flag_letters + 1 : 0;
        c->starts_word = !is_word_letter(letter) && letter != '\'' && letter != 0x2019;
        if ((wraps || c->may_break) && c->solid && !is_blank_letter(c->last) && (!c->flag_letters || c->flag_letters % 2)
            && (c->l->bits[c->solid - 1].kind == WHOLE || (c->last && (breaks_between(c->last, letter, c->before_last)
                                                                       || (!word && c->tears && can_tear(c->tears, c->last, letter)))))) {
            c->l->bits[c->solid - 1].can_end = 1;
            word = 0;
        }
        if (!word)
            word = add_bit(c, WORD, t) + 1;
        for (int i = 0; i < count; i++)
            add_letter(c, word - 1, letters[i]);
        c->solid = word;
        c->after_blank = 0;
        c->before_last = c->last;
        c->last = letter;
        c->may_break = wraps;
    }
    c->tears = wraps && cuts_words(s) ? s : NULL;
}

static int has_side(const struct box *b, int side) {  // an inline box that takes some space there
    const struct style *s = b->style;
    if (side == LEFT ? b->cut_left : b->cut_right)
        return 0;
    return s->border[side] || s->padding[side].px || s->padding[side].part || s->margin[side].px || s->margin[side].part || s->margin[side].kind == SUM
           || s->padding[side].kind == SUM;
}

static void collect(struct collector *c, struct box *b) {
    static int FLEETING depth;
    if (++depth > 600) {
        depth--;
        return;
    }
    for (struct box *i = b->first; i; i = i->next) {
        page_steps(1);
        if (i->kind == TEXT_BOX) {
            collect_text(c, i);
        } else if (i->kind == BREAK_BOX) {
            end_line(c, i);
            c->after_blank = 1;
            c->starts_word = 1;
        } else if (i->kind == CHANCE_BOX) {
            if (c->solid && !c->l->bits[c->solid - 1].can_end)
                c->l->bits[c->solid - 1].can_end = 1;
        } else if (is_out(i)) {
            add_bit(c, AWAY, i);
        } else if (i->style->floats != W_none) {
            add_bit(c, SIDE, i);
        } else if (i->kind == INLINE_BOX) {
            add_bit(c, STARTS, i);
            collect(c, i);
            add_bit(c, ENDS, i);
            c->may_break |= b->style->text_wrap == W_wrap;
        } else {
            const int wraps = b->style->text_wrap == W_wrap;
            if (c->solid && wraps && c->l->bits[c->solid - 1].kind != NEW_LINE)
                c->l->bits[c->solid - 1].can_end = 1;
            c->solid = add_bit(c, WHOLE, i) + 1;
            c->l->bits[c->solid - 1].can_end = wraps;
            c->after_blank = 0;
            c->last = 0xfffc;
            c->starts_word = 1;
        }
    }
    depth--;
}

// If the page doesn't say how high lines are, letters of other fonts can make them higher.
static void look_at_height(struct bit *b, const struct font *f) {
    const struct style *s = b->box->style;
    if (s->line_height != NOTHING || s->line_factor != NOTHING)
        return;
    const float up = font_up(f, s->font_size), down = font_down(f, s->font_size), more = roundf(f->gap * letter_size(s->font_size) / f->units);
    b->up = max2(b->up, up + floorf(more / 2));
    b->down = max2(b->down, down + more - floorf(more / 2));
}

static int ends_line(const struct lines *l, size_t i) {  // whether this blank is never seen, because nothing comes after it
    while (++i < l->bit_count && l->bits[i].kind != NEW_LINE)
        if (l->bits[i].kind == WORD || l->bits[i].kind == WHOLE || l->bits[i].kind == TAB || (l->bits[i].kind == BLANKS && !l->bits[i].drops))
            return 0;
    return 1;
}

// How wide the words and blanks are. Some letters are closer to each other, like in "To", even if one of them is in another part.
static void measure_letters(struct lines *l) {
    struct letters at = { 0 };
    struct bit *before = NULL;   // what the next letter can get closer to
    for (size_t i = 0; i < l->bit_count; i++) {
        struct bit *b = &l->bits[i];
        if (b->kind == NEW_LINE || b->kind == TAB || b->kind == WHOLE || ((b->kind == STARTS || b->kind == ENDS) && has_side(b->box, b->kind == STARTS ? LEFT : RIGHT)))
            at.now.font = NULL;
        if ((b->kind != WORD && b->kind != BLANKS) || !b->length)
            continue;
        at.at = l->text + b->start;
        at.end = at.at + b->length;
        at.style = b->box->style;
        at.x = at.wide = at.joined = 0;
        next_letter(&at);
        if (before && !(b->kind == BLANKS && b->drops && ends_line(l, i)))
            before->w += at.x;
        at.x = 0;
        do {
            if (at.now.font != at.style->fonts->first)
                look_at_height(b, at.now.font);
        } while (next_letter(&at));
        b->w = b->drops == 2 ? 0 : at.x + at.wide;
        before = b;
        if (b->is_apart)
            at.now.font = NULL;
    }
}

static struct lines *all_lines;

static struct lines *lines_of(struct box *b) {
    if (b->lines)
        return b->lines;
    struct lines *l = b->lines = pool_take(&layout_pool, sizeof *l);
    struct collector c = { .l = l, .after_blank = 1, .starts_word = 1, .last = ' ' };
    l->next = all_lines;
    all_lines = l;
    collect(&c, b);
    measure_letters(l);
    for (size_t i = 0; i < l->bit_count;) {  // all texts are a whole number of 64ths wide
        const struct box *text = l->bits[i].box;
        float w = 0;
        for (; i < l->bit_count && l->bits[i].box == text && (l->bits[i].kind == WORD || l->bits[i].kind == BLANKS); i++)
            w += l->bits[i].w;
        if (w)
            l->bits[i - 1].w += ceilf(w * 64 - 0.01f) / 64 - w;
        else
            i++;
    }
    l->is_empty = 1;
    for (size_t i = 0; i < l->bit_count && l->is_empty; i++) {
        const struct bit *bit = &l->bits[i];
        if (bit->kind == STARTS || bit->kind == ENDS) {
            l->is_empty = !has_side(bit->box, bit->kind == STARTS ? LEFT : RIGHT);
        } else {
            l->is_empty = bit->kind == SIDE || bit->kind == AWAY || (bit->kind == BLANKS && bit->drops);
        }
    }
    return l;
}

int has_no_lines(struct box *b) {
    return lines_of(b)->is_empty;
}

static int can_split(const struct style *s) {
    return s->overflow_wrap != W_normal || cuts_words(s) || s->word_break == W_break_word;
}

// How wide the letters of a bit are, from the first one to the last one that fits. Returns where the next one starts.
static uint32_t letters_that_fit(const struct lines *l, const struct bit *bit, uint32_t from, float room, float *w) {
    struct letters at = { .at = l->text + bit->start + from, .end = l->text + bit->start + bit->length, .style = bit->box->style };
    const char *fits = at.at;
    *w = 0;
    while (next_letter(&at) && at.x + at.wide <= room) {
        fits = at.at;
        *w = at.x + at.wide;
    }
    return fits - l->text - bit->start;
}

// Where a word can be cut, at `end` or before that. Returns `from` if that can't be done.
static uint32_t tear_before(const struct lines *l, const struct bit *bit, uint32_t from, uint32_t end, float *w) {
    const char *text = l->text + bit->start, *stop = text + bit->length;
    for (; end > from; end--) {
        const char *next = text + end, *last = next - 1;
        while (last > text && (*last & 0xc0) == 0x80)
            last--;
        if ((*next & 0xc0) != 0x80 && can_tear(bit->box->style, read_utf8(&last, stop), read_utf8(&next, stop)))
            break;
    }
    struct bit part = *bit;
    part.length = end;
    *w = 0;
    if (end > from)
        letters_that_fit(l, &part, from, INFINITY, w);
    return max2(end, from);
}

static float tab_width(const struct bit *bit, const struct style *s, float used) {  // with the style of the block that it's in
    const float size = bit->box->style->tab_size, stop = size < 0 ? -size : size * (letter_of(s, ' ').advance + s->letter_spacing + s->word_spacing);
    const float w = stop > 0 ? stop - fmodf(used, stop) : 0;
    return w > 0 && w < letter_of(s, '0').advance / 2 ? w + stop : w;
}

static int hangs(const struct bit *bit) {  // blanks that are kept can stand over the end of a line
    return !bit->drops && (bit->kind == BLANKS || bit->kind == TAB) && bit->can_end && bit->box->style->white_space == W_preserve;
}

static float outer_width(const struct box *b) {
    return b->w + b->margin[LEFT] + b->margin[RIGHT];
}

// How wide the box has to be at least, and how wide it would be with lines that never end.
void measure_lines(struct box *b) {
    struct lines *l = lines_of(b);
    int tears = 0;               // whether the last word can be cut everywhere, even at its end
    float least = 0, most = 0, part = 0, blanks = 0, all = length_of(b->style->indent, 0), sides = 0;
    part = all;
    for (size_t i = 0; i < l->bit_count; i++) {
        const struct bit *bit = &l->bits[i];
        float w = bit->w, w_least = w;
        if (tears && (bit->kind == STARTS || bit->kind == WORD))
            part = 0, tears = 0;
        switch (bit->kind) {
        case STARTS: case ENDS: {
            struct box *box = bit->box;
            const int side = bit->kind == STARTS ? LEFT : RIGHT;
            set_sides(box, 0);
            w = (bit->kind == STARTS ? box->cut_left : box->cut_right) ? 0 : box->margin[side] + box->border[side] + box->padding[side];
            all += w;
            part += w;
            least = max2(least, part);
            continue;
        }
        case SIDE:
            set_sides(bit->box, 0);
            w = content_width(bit->box, 1) + bit->box->margin[LEFT] + bit->box->margin[RIGHT];
            sides += w;
            least = max2(least, content_width(bit->box, 0) + bit->box->margin[LEFT] + bit->box->margin[RIGHT]);
            continue;
        case AWAY:
            continue;
        case NEW_LINE:
            most = max2(most, all + sides);
            all = part = blanks = sides = 0;
            continue;
        case BLANKS:
            if (bit->drops) {
                blanks = all > 0 ? w : 0;
                if (bit->can_end)
                    part = 0;
                else
                    part += w;
                continue;
            }
            break;
        case TAB:
            w = tab_width(bit, b->style, all + blanks);
            w_least = tab_width(bit, b->style, part);
            break;
        case WHOLE:
            set_sides(bit->box, 0);
            w = bit->box->margin[LEFT] + bit->box->margin[RIGHT];
            w_least = w + content_width(bit->box, 0);
            w += content_width(bit->box, 1);
            break;
        case WORD:
            if (bit->box->style->overflow_wrap == W_anywhere || cuts_words(bit->box->style) || bit->box->style->word_break == W_break_word) {
                float one;
                letters_that_fit(l, bit, 0, 0, &one);
                w_least = min2(w, bit->box->style->font_size);
                tears = !cuts_words(bit->box->style);
            }
            break;
        }
        all += blanks + w;
        blanks = 0;
        part += hangs(bit) ? 0 : w_least;
        least = max2(least, part);
        if (bit->can_end)
            part = 0;
    }
    l->most = max2(most, all + sides);
    l->least = min2(least, l->most);
}

// Then the bits get their places, one line after the other.
struct level {                   // an inline box that's open on this line. The first one is the line itself
    struct box *box;
    size_t piece;                // its own one
    size_t first;                // the first one of what's in it
    float up, down;              // how far everything in it reaches above and below its base
    int has_height;
};
struct group { float up, down; int at_top; };  // what goes by the top or the bottom of the line
struct maker {
    struct box *b;
    struct lines *l;
    struct flow *flow;
    float x, y, w, around_h;     // where the content of the box is in the flow, and how big
    float top;                   // of this line
    float left, right;           // how much of it is free
    float limit;                 // lines can't be longer than this, even if there's more room
    float high;                  // this one needs at least so much room beside floats
    size_t first_level, first_group, first_later;
};
// Boxes in lines can have lines themselves. So these are for all lines that are being made, and everyone puts back what it took.
static LIST(struct level) levels;
static LIST(struct box *) opened;  // the boxes of those levels at the start of a line, in case it has to be made again
static LIST(struct group) groups;
static LIST(struct box *) later; // floats that didn't fit next to their line
#define MOST_BALANCED 6
struct stop {                    // where a line ends
    size_t bit;                  // the first one on the next line
    const struct box *newline;   // the <br> or the text that ends it here
    uint32_t letters;            // so many of it are still on this one
    float used;
    int is_set, hyphen, forced;
    size_t floats, later;        // the ones after that belong to the next line
    float last_top;
};

static void free_room(struct maker *m) {
    const float high = max2(max2(1, line_height_of(m->b->style)), m->high);
    float left = m->x, right = m->x + m->w;
    flow_room(m->flow, m->y + m->top, high, &left, &right);
    m->left = left - m->x;
    m->right = right - m->x;
}

static void put_float(struct maker *m, struct box *b) {
    place_float(b, m->flow, m->x, m->y, m->w, m->around_h, m->y + m->top);
    b->x += m->b->border[LEFT] + m->b->padding[LEFT];
    b->y += m->b->border[TOP] + m->b->padding[TOP];
}

static float hyphen_width(const struct bit *bit) {
    return letter_of(bit->box->style, '-').advance;
}

static struct stop stop_at(const struct maker *m, size_t bit, float used) {
    return (struct stop){ .bit = bit, .used = used, .is_set = 1, .floats = m->flow->count, .later = later.count, .last_top = m->flow->last_top };
}

// Finds out how much goes on this line. It starts at `start`, after some letters if a long word was cut.
static struct stop fill(struct maker *m, size_t start, uint32_t letters, float indent) {
    const struct lines *l = m->l;
    struct stop stop = { 0 }, before = { 0 };  // the last two places where it can end
    float used = indent, blanks = 0;
    int is_solid = 0;            // whether there's something on it
    size_t done = start;         // floats before this one have their place
    for (size_t i = start; i < l->bit_count; i++) {
        const struct bit *bit = &l->bits[i];
        struct box *b = bit->box;
        const uint32_t from = i == start ? letters : 0;
        float w = bit->w;
        page_steps(1);
        switch (bit->kind) {
        case AWAY:
            continue;
        case SIDE:
            if (i < done)
                continue;
            done = i + 1;
            set_sides(b, m->w);
            if (!is_solid || (later.count == m->first_later && used + loose_width(b, m->w, m->around_h) + b->margin[LEFT] + b->margin[RIGHT] <= m->right - m->left)) {
                put_float(m, b);
                free_room(m);
            } else {
                ADD(&later) = b;
            }
            continue;
        case STARTS:
            set_sides(b, m->w);
            used += b->cut_left ? 0 : b->margin[LEFT] + b->border[LEFT] + b->padding[LEFT];
            continue;
        case ENDS: {
            const float side = b->cut_right ? 0 : b->margin[RIGHT] + b->border[RIGHT] + b->padding[RIGHT];
            const int belongs = stop.is_set && stop.bit == i;  // to what's in front of it
            used += side;
            if (side > 0 && used > min2(m->right - m->left, m->limit) + 0.02f && (belongs ? before : stop).is_set)
                return belongs ? before : stop;
            if (belongs) {
                stop.bit = i + 1;
                stop.used = used;
            }
            continue;
        }
        case NEW_LINE: {
            size_t next = i + 1;
            while (next < l->bit_count && l->bits[next].kind == ENDS && !has_side(l->bits[next].box, RIGHT))
                next++;
            stop = stop_at(m, next, used);  // boxes that end here don't go on in the next line
            stop.forced = 1;
            stop.newline = b;
            return stop;
        }
        case TAB:
            w = tab_width(bit, m->b->style, m->left + used + blanks);
            if (!hangs(bit))
                break;
            // fall through
        case BLANKS:
            if (bit->drops && !is_solid)
                continue;
            blanks += w;
            if (bit->can_end)
                before = stop, stop = stop_at(m, i + 1, used);
            continue;
        case WHOLE:
            lay_loose(b, m->w, m->around_h);
            w = outer_width(b);
            break;
        }
        if (from)
            letters_that_fit(l, bit, from, INFINITY, &w);
        const float room = min2(m->right - m->left, m->limit);
        if (used + blanks + w > room + 0.02f) {
            const struct style *s = b->style;
            const int can_wrap = bit->kind == WORD && s->text_wrap == W_wrap;
            if (stop.is_set && !(can_wrap && cuts_words(s)))
                return stop;
            const int splits = can_wrap && can_split(s);
            float fits = 0;
            uint32_t end = splits ? letters_that_fit(l, bit, from, room - used - blanks + 0.02f, &fits) : from;
            end = splits && cuts_words(s) && end < bit->length ? tear_before(l, bit, from, end, &fits) : end;
            const float next = !is_solid && end <= from && room < m->w - 0.02f ? flow_next(m->flow, m->y + m->top) : NOTHING;
            if (next != NOTHING) {  // there could be more room further down, below a float
                m->top = next - m->y;
                free_room(m);
                stop = (struct stop){ 0 };
                used = indent, blanks = 0;
                i = start - 1;
                continue;
            }
            if (splits) {
                if (stop.is_set && end <= from)
                    return stop;
                if (is_solid && end <= from && !cuts_words(s))
                    return stop_at(m, i, used);
                if (end <= from) {  // at least one, or it would never end
                    const char *at = l->text + bit->start + from;
                    read_utf8(&at, l->text + bit->start + bit->length);
                    end = at - l->text - bit->start;
                }
                if (end < bit->length) {
                    stop = stop_at(m, i, used + blanks + fits);
                    stop.letters = end;
                    return stop;
                }
            }
        }
        if (bit->kind == WORD && !bit->can_end && cuts_words(b->style) && b->style->text_wrap == W_wrap) {
            float fits;              // if what comes next doesn't fit, the last letter goes with it
            const uint32_t end = tear_before(l, bit, from, bit->length - 1, &fits);
            if (end > from) {
                before = stop, stop = stop_at(m, i, used + blanks + fits);
                stop.letters = end;
            }
        }
        used += blanks + w;
        blanks = 0;
        is_solid = 1;
        if (bit->can_end == 1 || (bit->can_end == 2 && (!stop.is_set || used + hyphen_width(bit) <= room))) {
            before = stop;
            stop = stop_at(m, i + 1, used);
            stop.hyphen = bit->can_end == 2;
        }
    }
    stop = stop_at(m, l->bit_count, used);
    stop.forced = 1;
    return stop;
}

// Where a whole box stands on the line, from its top. If nothing in it could stand there, it's the bottom.
static float base_of(const struct box *b) {
    float base = b->base;
    if (b->kind == FLOW_BOX && b->centers)
        base = b->last_base == NOTHING ? b->h - b->border[BOTTOM] - b->padding[BOTTOM] : b->last_base;
    else if (b->kind == FLOW_BOX)
        base = is_scroller(b) ? NOTHING : b->last_base;
    return base == NOTHING ? b->h + b->margin[BOTTOM] : base;
}

static struct piece *add_piece(struct maker *m, struct box *box, float x) {
    struct lines *l = m->l;
    struct { struct piece *items; size_t count, room; } list = { l->pieces, l->piece_count, l->piece_room };
    struct piece *p = &ADD(&list);
    l->pieces = list.items;
    l->piece_count = list.count;
    l->piece_room = list.room;
    p->box = box;
    p->x = x;
    return p;
}

// The height of an empty line with this font. Even an empty inline box makes its line that high.
static void give_height(struct level *level, const struct style *s) {
    fonts_want(s->fonts);
    const float up = letters_up(s), down = letters_down(s), more = line_height_of(s) - up - down, above = floorf(more / 2);
    if (level->has_height)
        return;
    level->has_height = 1;
    level->up = max2(level->up, up + above);
    level->down = max2(level->down, down + more - above);
}

static void open_level(struct maker *m, struct box *b, float x, int starts) {
    struct level level = { .box = b, .up = -INFINITY, .down = -INFINITY };
    const struct style *s = b->style;
    if (b != m->b) {
        struct piece *p = add_piece(m, b, x);
        p->starts = starts;
        p->y = -letters_up(s) - b->padding[TOP] - b->border[TOP];
        p->h = letters_up(s) + letters_down(s) + upright(b);
        level.piece = m->l->piece_count - 1;
    }
    level.first = m->l->piece_count;
    if (page_age == MODERN || (b != m->b && across(b) != 0))
        give_height(&level, s);
    ADD(&levels) = level;
}

// Moves what goes by the text around it up or down, and returns how far. Groups go by the whole line, and get their place later.
static float shift_of(struct maker *m, const struct box *b, const struct style *around, float up, float down, int *group) {
    const struct style *s = b->style;
    *group = 0;
    switch (s->vertical_align) {
    case W_sub:
        return around->font_size / 5 + 1;
    case W_super:
        return -(around->font_size / 3 + 1);
    case W_length:
        return -length_of(s->vertical, line_height_of(s));
    case W_middle:
        return (up - down) / 2 - around->font_size * around->fonts->first->x_height / around->fonts->first->units / 2;
    case W_text_top:
        return up - letters_up(around);
    case W_text_bottom:
        return letters_down(around) - down;
    case W_top: case W_bottom:
        ADD(&groups) = (struct group){ up, down, s->vertical_align == W_top };
        *group = groups.count - m->first_group;
        return 0;
    default:
        return 0;
    }
}

static void close_level(struct maker *m, float x, int ends) {
    const struct level level = levels.items[levels.count - 1];
    struct box *b = level.box;
    struct lines *l = m->l;
    struct level *around = &levels.items[levels.count - 2];
    struct piece *own = &l->pieces[level.piece];
    own->w = x - own->x;
    own->ends = ends;
    b->last_piece = level.piece;
    int group;
    const float shift = level.up == -INFINITY ? 0 : shift_of(m, b, around->box->style, level.up, level.down, &group);
    for (size_t i = level.piece; i < l->piece_count && level.up != -INFINITY; i++) {
        if (!l->pieces[i].group) {
            l->pieces[i].y += shift;
            l->pieces[i].group = group;
        }
    }
    if (level.up != -INFINITY && !group) {
        around->up = max2(around->up, level.up - shift);
        around->down = max2(around->down, level.down + shift);
    }
    levels.count--;
}

static int count_blanks(const struct lines *l, const struct piece *p) {
    int count = 0;
    uint32_t end = p->length;
    while (end && p->hangs > 0 && l->text[p->start + end - 1] == ' ')
        end--;                   // nobody sees these
    for (uint32_t i = 0; i < end; i++)
        count += l->text[p->start + i] == ' ' || (l->text[p->start + i] == '\xc2' && l->text[p->start + i + 1] == '\xa0');
    return count;
}

static void justify(struct maker *m, struct line *line, float room, float used) {
    struct lines *l = m->l;
    int blanks = 0;
    for (size_t i = line->first; i < l->piece_count; i++) {
        const struct piece *p = &l->pieces[i];
        blanks += p->length ? count_blanks(l, p) : 0;
    }
    if (!blanks || room <= used)
        return;
    const float each = (room - used) / blanks;
    float more = 0;
    for (size_t i = line->first; i < l->piece_count; i++) {
        struct piece *p = &l->pieces[i];
        const float end = p->x + p->w;
        float inside = 0;
        for (size_t j = i + 1; j < l->piece_count && p->box->kind == INLINE_BOX && l->pieces[j].x < end; j++)
            inside += l->pieces[j].length ? count_blanks(l, &l->pieces[j]) * each : 0;
        p->x += more;
        if (p->length) {
            p->stretch = each;
            p->w += count_blanks(l, p) * each;
            more += count_blanks(l, p) * each;
        }
        p->w += inside;
    }
}

static float align(struct maker *m, struct line *line, float used, int is_last) {
    const struct style *s = m->b->style;
    const float room = m->right - m->left, left = max2(0, room - used);
    const int from_right = s->direction == W_rtl;
    word way = s->text_align;
    if (is_last && s->text_align_last != W_auto)
        way = s->text_align_last;
    else if (is_last && way == W_justify)
        way = W_start;
    if (way == W_start || way == W_end)
        way = (way == W_start) != from_right ? W_left : W_right;
    if (way == W_justify)
        justify(m, line, room, used);
    return way == W_center || way == W__webkit_center ? left / 2 : way == W_right || way == W__webkit_right ? left : 0;
}

// Blanks only count if something comes after them on the same line, unless they are kept. Boxes without anything in them don't count.
static void use_blanks(struct piece *p, uint32_t end, float *x, float *blanks) {
    if (!*blanks)
        return;
    *x += *blanks;
    *blanks = 0;
    p->length = end - p->start;
    p->w = *x - p->x;
}

static int more_comes(const struct lines *l, size_t i, const struct stop *stop) {
    for (; i < stop->bit + (stop->letters > 0) && i < l->bit_count; i++) {
        const struct bit *bit = &l->bits[i];
        if (bit->kind == WORD || bit->kind == WHOLE || bit->kind == TAB || (bit->kind == BLANKS && !bit->drops))
            return 1;
    }
    return 0;
}

// Puts the bits from one place to another on a line. Returns its height.
static float place_line(struct maker *m, size_t i, uint32_t letters, const struct stop *stop, float indent) {
    struct lines *l = m->l;
    struct { struct line *items; size_t count, room; } list = { l->items, l->count, l->item_room };
    struct line *line = &ADD(&list);
    l->items = list.items;
    l->count = list.count;
    l->item_room = list.room;
    line->first = l->piece_count;
    const float line_x = m->b->border[LEFT] + m->b->padding[LEFT] + m->left, line_y = m->b->border[TOP] + m->b->padding[TOP] + m->top;
    float x = indent, blanks = 0, kept = 0;  // the ones that are kept have to stay with their letters, but can reach out of the line
    int is_solid = 0;
    struct piece *text = NULL;   // the last one, while more letters can go into it
    size_t blank_text = 0;       // the one that the last blanks belong to, if something comes after them
    uint32_t blank_end = 0;

    // The inline boxes that were open at the end of the last line go on.
    const size_t open = levels.count;
    for (size_t j = m->first_level; j < open; j++) {
        struct box *b = levels.items[j].box;
        levels.count = j;
        open_level(m, b, x, 0);
    }
    if (m->b->marker && l->count == 1)  // the mark of a list makes the line as high as letters would, on old pages, too
        give_height(&levels.items[m->first_level], m->b->style);
    for (; i < stop->bit + (stop->letters > 0) && i < l->bit_count; i++, letters = 0) {
        const struct bit *bit = &l->bits[i];
        struct box *b = bit->box;
        struct level *level = &levels.items[levels.count - 1];
        float w = bit->w;
        switch (bit->kind) {
        case SIDE:
            break;
        case AWAY: {
            struct piece *p = add_piece(m, b, blanks && more_comes(l, i, stop) ? x + blanks : x);
            p->group = 0;
            p->start = is_solid;
            text = NULL;
            break;
        }
        case STARTS:
            if (blanks && more_comes(l, i, stop))
                use_blanks(&l->pieces[blank_text], blank_end, &x, &blanks);
            blanks = 0;
            x += b->cut_left ? 0 : b->margin[LEFT];
            open_level(m, b, x, !b->cut_left);
            b->first_piece = l->piece_count - 1;
            x += b->cut_left ? 0 : b->border[LEFT] + b->padding[LEFT];
            is_solid |= !b->cut_left && (b->margin[LEFT] || b->border[LEFT] || b->padding[LEFT]);
            text = NULL;
            break;
        case ENDS:
            if (blanks && more_comes(l, i, stop))  // then they are in the box that ends here
                use_blanks(&l->pieces[blank_text], blank_end, &x, &blanks);
            blanks = 0;
            x += b->cut_right ? 0 : b->border[RIGHT] + b->padding[RIGHT];
            close_level(m, x, !b->cut_right);
            x += b->cut_right ? 0 : b->margin[RIGHT];
            is_solid |= !b->cut_right && (b->margin[RIGHT] || b->border[RIGHT] || b->padding[RIGHT]);
            text = NULL;
            break;
        case NEW_LINE:
            is_solid = 1;
            give_height(level, level->box->style);
            if (b->kind == BREAK_BOX) {  // scripts want to know where it is
                struct piece *p = add_piece(m, b, x);
                p->y = -letters_up(b->style);
                b->h = p->h = letters_up(b->style) + letters_down(b->style);
            }
            break;
        case BLANKS:
            if (bit->drops && !is_solid)
                break;
            if (!text || text->box != b) {
                use_blanks(&l->pieces[blank_text], blank_end, &x, &blanks);
                text = add_piece(m, b, x);
                text->start = bit->start;
                text->y = -letters_up(b->style);
                text->h = letters_up(b->style) + letters_down(b->style);
            }
            if (bit->drops) {
                blanks += w;
                blank_text = text - l->pieces;
                blank_end = bit->start + bit->length;
            } else {
                text->length = bit->start + bit->length - text->start;
                x += w;
                kept += hangs(bit) ? w : 0;
                text->w = x - text->x;
                is_solid = 1;
            }
            if (!level->has_height && (!bit->drops || more_comes(l, i + 1, stop)))
                give_height(level, level->box->style);
            break;
        case WHOLE: {
            use_blanks(&l->pieces[blank_text], blank_end, &x, &blanks);
            struct piece *p = add_piece(m, b, x);
            const float base = base_of(b), up = base + b->margin[TOP], down = b->h + b->margin[BOTTOM] - base;
            int group;
            const float shift = shift_of(m, b, level->box->style, up, down, &group);
            level = &levels.items[levels.count - 1];
            p = &l->pieces[l->piece_count - 1];
            p->w = outer_width(b);
            p->h = up + down;
            p->y = shift - up;
            p->group = group;
            if (!group) {
                level->up = max2(level->up, up - shift);
                level->down = max2(level->down, down + shift);
            }
            x += p->w;
            kept = 0;
            is_solid = 1;
            text = NULL;
            break;
        }
        default: {
            const uint32_t end = stop->letters && i == stop->bit ? stop->letters : bit->length;
            if (bit->kind == TAB) {
                use_blanks(&l->pieces[blank_text], blank_end, &x, &blanks);
                w = tab_width(bit, m->b->style, m->left + x);
                text = NULL;
            } else if (letters || end < bit->length) {
                struct bit part = *bit;
                part.length = end;
                letters_that_fit(l, &part, letters, INFINITY, &w);
            }
            if (text && text->box == b && !letters) {  // it goes on, with the blanks in between
                text->length = bit->start + end - text->start;
            } else {
                use_blanks(&l->pieces[blank_text], blank_end, &x, &blanks);
                text = add_piece(m, b, x);
                text->start = bit->start + letters;
                text->length = end - letters;
                text->y = -letters_up(b->style);
                text->h = letters_up(b->style) + letters_down(b->style);
            }
            x += blanks + w;
            blanks = 0;
            kept = hangs(bit) ? kept + w : 0;
            text->w = x - text->x;
            level->up = max2(level->up, bit->up ? bit->up : level->up);
            level->down = max2(level->down, bit->up ? bit->down : level->down);
            if (bit->kind == TAB) {
                text->length = 0;
                text = NULL;
            }
            is_solid = 1;
            level = &levels.items[levels.count - 1];
            give_height(level, level->box->style);
        }
        }
    }
    if (stop->hyphen && l->piece_count > line->first && l->pieces[l->piece_count - 1].length) {
        struct piece *p = &l->pieces[l->piece_count - 1];
        p->hyphen = 1;
        p->w += letter_of(p->box->style, '-').advance;
        x += letter_of(p->box->style, '-').advance;
    }

    // Inline boxes that are still open end here for now.
    const size_t still_open = levels.count;
    while (levels.count > m->first_level + 1)
        close_level(m, x, 0);
    const struct level all = levels.items[m->first_level];
    levels.count = still_open;

    float up = all.up == -INFINITY ? 0 : all.up, down = all.down == -INFINITY ? 0 : all.down;
    for (size_t j = m->first_group; j < groups.count; j++) {
        const struct group *g = &groups.items[j];
        const float more = g->up + g->down - up - down;
        if (more > 0 && g->at_top)
            down += more;
        else if (more > 0)
            up += more;
    }
    const float used = stop->forced ? max2(x - kept, min2(x, m->right - m->left)) : x - kept;
    for (size_t j = line->first; j < l->piece_count && used < x; j++)
        l->pieces[j].hangs = max2(0, l->pieces[j].x + l->pieces[j].w - used);
    const float shift_x = align(m, line, used, stop->forced);
    for (size_t j = line->first; j < l->piece_count; j++) {
        struct piece *p = &l->pieces[j];
        const struct group *g = p->group ? &groups.items[m->first_group + p->group - 1] : NULL;
        p->x += line_x + shift_x;
        p->y += line_y + (!g ? up : g->at_top ? g->up : up + down - g->down);
        if (p->box->kind == TEXT_BOX || p->box->kind == INLINE_BOX)
            continue;
        p->box->x = p->x + (is_out(p->box) ? 0 : p->box->margin[LEFT]);
        p->box->y = p->y + (is_out(p->box) ? 0 : p->box->margin[TOP]);
        if (is_out(p->box)) {
            p->box->y = line_y;
            if (!p->box->style->was_inline) {  // a block would come below this line, if there's something in front of it
                p->box->x = m->b->border[LEFT] + m->b->padding[LEFT];
                p->box->y += p->start ? up + down : 0;
            }
        }
    }
    groups.count = m->first_group;
    line->y = line_y;
    line->h = is_solid ? up + down : 0;
    line->base = up;
    line->right = line_x + shift_x + used;
    line->count = l->piece_count - line->first;
    if (!is_solid) {             // there's nothing on it
        for (size_t j = line->first; j < l->piece_count; j++)
            l->pieces[j].w = l->pieces[j].h = 0;
        l->count--;
        return 0;
    }
    return line->h;
}

// "text-wrap: balance": all lines get about as long as the others. It tries all ways to put the words on as few lines as possible,
// and takes the one where the squares of what's left free at the ends are the smallest together. Returns how many lines it has
// a limit for, or 0 if that can't be done here.
struct end { size_t bit; float before, after; };  // where a line could end: how far that is without the blanks there, and with them

static int balance(struct maker *m, float indent, float *limits) {
    const struct lines *l = m->l;
    LIST(struct end) ends = { 0 };
    LIST(float) costs = { 0 };
    LIST(int) from = { 0 };
    float used = indent, blanks = 0;
    int is_plain = 1, lines = 0;
    ADD(&ends) = (struct end){ 0, 0, 0 };
    for (size_t i = 0; i < l->bit_count && is_plain; i++) {
        const struct bit *bit = &l->bits[i];
        struct box *b = bit->box;
        is_plain = bit->kind != SIDE && bit->kind != NEW_LINE && bit->kind != TAB && ends.count < 1000;
        set_sides(b, m->w);
        if (bit->kind == STARTS && !b->cut_left)
            used += b->margin[LEFT] + b->border[LEFT] + b->padding[LEFT];
        else if (bit->kind == ENDS && !b->cut_right)
            used += b->margin[RIGHT] + b->border[RIGHT] + b->padding[RIGHT];
        if (bit->kind == WHOLE)
            lay_loose(b, m->w, m->around_h);
        if (bit->kind == WHOLE || bit->kind == WORD) {
            used += blanks + (bit->kind == WHOLE ? outer_width(b) : bit->w);
            blanks = 0;
        } else if (bit->kind == BLANKS) {
            blanks += used > 0 ? bit->w : 0;
        }
        if (bit->can_end)
            ADD(&ends) = (struct end){ i, used, used + blanks };
    }
    ADD(&ends) = (struct end){ l->bit_count, used, used };
    const float room = m->right - m->left;
    const int count = ends.count;
    for (int k = 0; k < MOST_BALANCED && is_plain && !lines; k++) {  // the best way to get to each end with k + 1 lines
        for (int to = 0; to < count; to++) {
            float best = INFINITY;
            int best_from = 0;
            for (int i = to - 1; i >= 0; i--) {
                const float left = room - (ends.items[to].before - ends.items[i].after), before = k ? costs.items[(k - 1) * count + i] : i ? INFINITY : 0;
                if (left < -0.02f)
                    break;
                if (before + left * left < best)
                    best = before + left * left, best_from = i;
            }
            page_steps(1);
            ADD(&costs) = best;
            ADD(&from) = best_from;
        }
        lines = costs.items[k * count + count - 1] < INFINITY ? k + 1 : 0;
    }
    for (int k = lines - 1, to = count - 1; k >= 0; k--) {
        const int start = from.items[k * count + to];
        limits[k] = ends.items[to].before - ends.items[start].after + 0.1f;
        to = start;
    }
    free(ends.items);
    free(costs.items);
    free(from.items);
    return lines > 1 ? lines : 0;
}

float layout_lines(struct box *b, struct flow *f, float x, float y, float w, float around_h) {
    struct maker m = { .b = b, .l = lines_of(b), .flow = f, .x = x, .y = y, .w = w, .around_h = around_h, .limit = INFINITY };
    struct lines *l = m.l;
    size_t i = 0;
    uint32_t letters = 0;
    const struct box *before = b->is_anonymous ? b->before : NULL;
    while (before && is_loose(before))
        before = before->before;
    float indent = before ? 0 : length_of(b->style->indent, w);
    l->count = l->piece_count = 0;
    m.first_level = levels.count, m.first_group = groups.count, m.first_later = later.count;
    ADD(&levels) = (struct level){ .box = b };
    float limits[MOST_BALANCED];
    free_room(&m);
    const int balanced = b->style->balances && !f->count ? balance(&m, indent, limits) : 0;
    for (int number = 0; i < l->bit_count; number++) {
        const size_t pieces = l->piece_count, lines = l->count, sides = f->count;
        page_steps(1);
        free_room(&m);
        m.limit = number < balanced ? limits[number] : INFINITY;
        const struct stop stop = fill(&m, i, letters, indent);
        if (stop.floats < f->count) {  // these belong to the next line
            f->count = stop.floats;
            f->last_top = stop.last_top;
            free_room(&m);
        }
        later.count = stop.later;
        const size_t first_opened = opened.count;
        for (size_t j = m.first_level; j < levels.count; j++)
            ADD(&opened) = levels.items[j].box;
        const float h = place_line(&m, i, letters, &stop, indent), left = m.left, right = m.right;
        if (f->count && f->count == sides && h > max2(m.high, line_height_of(b->style))) {  // a high line can reach down to a float that begins there
            m.high = h;
            free_room(&m);
            if (m.left > left || m.right < right) {
                l->piece_count = pieces, l->count = lines, later.count = m.first_later;
                levels.count = m.first_level;
                for (size_t j = first_opened; j < opened.count; j++)
                    ADD(&levels) = (struct level){ .box = opened.items[j] };
                opened.count = first_opened;
                number--;
                continue;
            }
        }
        opened.count = first_opened;
        m.high = 0;
        if (h)
            indent = 0;
        m.top = snap(m.top + h);
        for (size_t j = m.first_later; j < later.count; j++)
            put_float(&m, later.items[j]);
        later.count = m.first_later;
        if (stop.newline && stop.newline->kind == BREAK_BOX && stop.newline->style->clear != W_none) {
            const float bottom = flow_bottom(f, stop.newline->style->clear);
            m.top = bottom == NOTHING ? m.top : max2(m.top, bottom - y);
        }
        i = stop.bit;
        letters = stop.letters;
    }
    b->base = l->count ? l->items[0].y + l->items[0].base : NOTHING;
    b->last_base = l->count ? l->items[l->count - 1].y + l->items[l->count - 1].base : NOTHING;
    levels.count = m.first_level;
    return m.top;
}

void lines_forget(void) {
    for (struct lines *l = all_lines; l; l = l->next) {
        free(l->text);
        free(l->bits);
        free(l->items);
        free(l->pieces);
    }
    all_lines = NULL;
    levels.count = opened.count = groups.count = later.count = 0;
}
