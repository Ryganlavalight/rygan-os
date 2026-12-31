// Which font a letter gets. A page can have fonts of its own. Those are files, which only come once a letter needs them, and
// until then the next font of the list stands in. Most of them are only for some letters, so each letter goes through that list.
#include "page.h"
#include "font.h"
#include <cutils.h>
#include <libunicode.h>

// Fonts that this browser has under another name, or has one that's as wide.
static const struct { const char *name; word same; } other_fonts[] = {
    // A page can also ask for these ones with local(), because they're really the same:
    { "arial", W_sans_serif }, { "helvetica", W_sans_serif }, { "liberation sans", W_sans_serif }, { "arimo", W_sans_serif },
    { "times new roman", W_serif }, { "times", W_serif }, { "liberation serif", W_serif }, { "tinos", W_serif },
    { "courier new", W_monospace }, { "courier", W_monospace }, { "liberation mono", W_monospace },
#define SAME_FONTS 11
    { "helvetica neue", W_sans_serif }, { "consolas", W_monospace }, { "menlo", W_monospace }, { "monaco", W_monospace },
    { "sfmono-regular", W_monospace }, { "segoe ui", W_sans_serif }, { "georgia", W_serif }, { "verdana", W_sans_serif },
    { "tahoma", W_sans_serif }, { "-apple-system", W_sans_serif }, { "blinkmacsystemfont", W_sans_serif }, { "cambria", W_serif },
    { "ui-monospace", W_monospace }, { "ui-sans-serif", W_sans_serif }, { "ui-serif", W_serif }, { "ui-rounded", W_sans_serif },
    { "system-ui", W_sans_serif }, { "cursive", W_sans_serif }, { "fantasy", W_sans_serif }, { "math", W_serif }, { "palatino", W_serif },
    { "garamond", W_serif }, { "trebuchet ms", W_sans_serif }, { "lucida grande", W_sans_serif },
};

struct choice {                  // one font of the list
    const struct face *face;     // NULL for one of the browser's own
    const struct font *font;     // NULL if it isn't here
    const struct file *file;     // that it waits for
    int is_known;                // someone has looked for it already
};

static const struct face **faces;
static int face_count;
static struct fonts *all;
struct made { struct scope *rules; const struct face *face; int is_used; };
static LIST(struct made) made;   // by scripts
uint32_t fonts_news;

static int is_generic(word family) { return family == W_serif || family == W_sans_serif || family == W_monospace; }

static const struct font *own_font(word family, int count, const struct wish *w) {
    for (int i = 0; i < count; i++)
        if (!strcmp(word_text(family), other_fonts[i].name))
            family = other_fonts[i].same;
    return is_generic(family) ? font_find(family, w->weight, w->italic) : NULL;
}

static int is_for(const struct face *f, uint32_t letter) {
    for (int i = 0; i < f->range_count; i++)
        if (letter >= f->ranges[i][0] && letter <= f->ranges[i][1])
            return 1;
    return !f->range_count;
}

static int can_read(struct tokens t) {  // whether this browser knows the format of a font. It's fine if nothing says what it is
    static const char *const formats[] = { "woff2", "woff", "truetype", "opentype", "woff2-variations", "woff-variations", "truetype-variations", "opentype-variations" };
    for (; t.at < t.end; t.at++)
        if (t.at->kind == FUNCTION && t.at->name == W_format && t.at + 1 < t.end) {
            for (size_t i = 0; i < sizeof formats / sizeof *formats; i++)
                if (same(t.at[1].text, t.at[1].length, formats[i]))
                    return 1;
            return 0;
        }
    return 1;
}

static const struct font *font_in(struct file *f) {
    if (f->state == HERE && !f->font) {
        size_t size;
        uint8_t *plain = font_unpack(f->data, f->size, &size);
        if (plain) {
            free(f->data);
            f->data = plain;
            f->size = size;
        }
        f->font = font_read(f->data, f->size);
        f->state = f->font ? HERE : MISSING;
    }
    return f->font;
}

// The next place where it could be: the name of a font that this browser has, or an address. Returns 0 if that's all.
static int next_source(struct tokens *rest, struct tokens *name, const struct token **address) {
    *name = (struct tokens){ 0 }, *address = NULL;
    while (rest->at < rest->end && !name->at && !*address) {
        const struct tokens one = css_split(rest, ',');
        if (one.at < one.end && one.at->kind == FUNCTION && one.at->name == W_local) {
            *name = (struct tokens){ one.at + 1, one.end - 1 };
            continue;
        }
        const struct token *a = one.at < one.end && one.at->kind == FUNCTION && one.at->name == W_url ? one.at + 1 : one.at;
        *address = a < one.end && (a->kind == ADDRESS || a->kind == STRING) && can_read(one) ? a : NULL;
    }
    return name->at || *address;
}

// Goes through all of them. Files are only ordered if someone needs it right now.
static enum face_state find_font(const struct face *face, const struct wish *w, int is_needed, const struct font **font, struct file **file) {
    struct tokens rest = face->sources, name;
    const struct token *address;
    *font = NULL, *file = NULL;
    while (next_source(&rest, &name, &address)) {
        if (name.at && (*font = own_font(css_family(name, 0), SAME_FONTS, w)))
            return FACE_HERE;
        if (!address)
            continue;
        *file = is_needed ? page_file(address->text, address->length, FONTS) : page_known(address->text, address->length, FONTS);
        if (!*file && !is_needed)
            return FACE_AWAY;
        if (*file && ((*file)->state == WANTED || (*file)->state == ORDERED))
            return FACE_COMES;
        if (*file && (*font = font_in(*file)))
            return FACE_HERE;
    }
    *file = NULL;
    return FACE_LOST;
}

enum face_state face_state(const struct face *face, int is_needed) {
    const struct font *font;
    struct file *file;
    return find_font(face, &(struct wish){ .weight = 400 }, is_needed, &font, &file);
}

static void look_for(struct choice *c, const struct fonts *f, int is_needed) {
    const struct font *font;
    struct file *file;
    const enum face_state state = find_font(c->face, &f->wish, is_needed, &font, &file);
    c->is_known = state != FACE_AWAY;
    c->file = state == FACE_COMES ? file : NULL;
    if (state != FACE_HERE)
        return;
    if (file && vary_has(font, TAG('o', 'p', 's', 'z')) && !fonts_go_by_size) {
        fonts_go_by_size = 1;
        news |= LOOKS;
    }
    c->font = font_like(font, c->face, file ? &f->wish : &(struct wish){ .weight = 400, .wide = 100 });
}

// How far a font is from what the style asks for. The closest one is taken.
static double distance(const struct face *f, const struct wish *w) {
    const float from = f->weight[0], to = f->weight[1], weight = w->weight, narrower = w->wide - f->wide[1], wider = f->wide[0] - w->wide;
    const int is_narrow = w->wide <= 100;  // then narrower ones are better than wider ones
    const double width = narrower > 0 ? narrower + 1000 * !is_narrow : wider > 0 ? wider + 1000 * is_narrow : 0;
    const double wrong = 1e6 * width + (f->italic != w->italic ? 10000 : 0);
    if (weight >= from && weight <= to)
        return wrong;
    if (weight < 400 || (weight <= 500 && from > 500))  // those that aren't as bold are better
        return wrong + (to < weight ? weight - to : 1000 + from - weight);
    if (weight <= 500)
        return wrong + (from > weight ? from - weight : 500 + weight - to);
    return wrong + (from > weight ? from - weight : 1000 + weight - to);
}

static void add_choice(struct fonts *f, struct choice c) {
    f->choices = realloc(f->choices, (f->count + 1) * sizeof c);
    if (!f->choices)
        page_failed("There isn't enough memory for that.");
    if (c.face)
        look_for(&c, f, 0);
    f->choices[f->count++] = c;
}

// The page's fonts of a family: all that are as close as the closest one. The last ones win.
static void add_faces(struct fonts *f, word family) {
    const struct face *best = NULL;
    for (int i = 0; i < face_count; i++)
        if (faces[i]->family == family && (!best || distance(faces[i], &f->wish) < distance(best, &f->wish)))
            best = faces[i];
    for (int i = face_count; best && i--;)
        if (faces[i]->family == family && faces[i]->italic == best->italic && !memcmp(faces[i]->weight, best->weight, sizeof best->weight)
            && !memcmp(faces[i]->wide, best->wide, sizeof best->wide))
            add_choice(f, (struct choice){ .face = faces[i] });
}

static void settle(struct fonts *f) {  // after something has changed
    memset(f->signs, 0, sizeof f->signs);
    for (int i = f->count; i--;)
        if (f->choices[i].font && (!f->choices[i].face || is_for(f->choices[i].face, ' ')))
            f->first = f->choices[i].font;
}

static void choose(struct fonts *f) {
    const struct font *own = NULL;
    f->count = 0;
    for (const word *family = f->wish.families; *family && !own; family++) {
        const word name = word_small(word_text(*family), word_length(*family));
        if (!is_generic(name))
            add_faces(f, name);
        own = own_font(name, sizeof other_fonts / sizeof *other_fonts, &f->wish);
    }
    add_choice(f, (struct choice){ .font = own ? own : own_font(W_serif, 0, &f->wish), .is_known = 1 });
    settle(f);
}

static int same_families(const word *a, const word *b) {
    while (a != b && *a && *a == *b)
        a++, b++;
    return a == b || *a == *b;
}

static int same_axes(const struct axis *a, int count, const struct axis *b, int count_b) {
    return count == count_b && (!count || !memcmp(a, b, count * sizeof *a));
}

static int is_off(const struct wish *w, uint32_t feature) {
    int off = 0;
    for (const struct axis *a = w->features; a < w->features + w->feature_count; a++)
        off = a->name == feature ? !a->value : off;  // the last one counts
    return off;
}

int fonts_go_by_size;

const struct fonts *fonts_of(const struct wish *wish) {
    const float size = fonts_go_by_size ? wish->size : 0;
    int count = 0;
    for (struct fonts *f = all; f; f = f->next)
        if (f->wish.weight == wish->weight && f->wish.wide == wish->wide && f->wish.italic == wish->italic && f->wish.no_fakes == wish->no_fakes && f->wish.size == size && same_families(f->wish.families, wish->families)
            && same_axes(f->wish.axes, f->wish.axis_count, wish->axes, wish->axis_count)
            && same_axes(f->wish.features, f->wish.feature_count, wish->features, wish->feature_count))
            return f;
    while (wish->families[count++])
        ;
    struct axis *axes;
    const int axis_count = wish->axis_count + wish->feature_count;
    struct fonts *f = calloc(1, sizeof *f + axis_count * sizeof *axes + count * sizeof *wish->families);
    if (!f)
        page_failed("There isn't enough memory for that.");
    f->wish = *wish;
    axes = (struct axis *)(f + 1);
    for (int i = 0; i < axis_count; i++)
        axes[i] = i < wish->axis_count ? wish->axes[i] : wish->features[i - wish->axis_count];
    f->wish.axes = axes;
    f->wish.features = axes + wish->axis_count;
    f->wish.families = memcpy(axes + axis_count, wish->families, count * sizeof *wish->families);
    f->wish.size = size;
    f->no_joins = is_off(wish, TAG('l', 'i', 'g', 'a'));
    f->no_kerning = is_off(wish, TAG('k', 'e', 'r', 'n'));
    f->next = all;
    all = f;
    choose(f);
    return f;
}

// Whether a character is an emoji by itself. Others only are if there's a sign behind them, like some hearts. QuickJS has the list.
static int is_emoji(uint32_t letter) {
    static CharRange list;       // where they begin and end, by turns
    if (!list.len) {
        cr_init(&list, NULL, NULL);
        unicode_prop(&list, "Emoji_Presentation");
    }
    int low = 0, high = list.len;
    while (low < high) {
        const int middle = (low + high) / 2;
        *(letter < list.points[middle] ? &high : &low) = letter < list.points[middle] ? middle : middle + 1;
    }
    return low % 2;
}

static int take_emoji(struct sign *sign, uint32_t letter) {
    const int glyph = font_glyph(font_emojis(), letter);
    if (glyph)
        *sign = (struct sign){ sign->letter, font_emojis(), glyph, 136 / 109.0f, 9 / 109.0f };
    return glyph;
}

const struct sign *font_sign(const struct fonts *wanted, uint32_t wish) {
    struct fonts *f = (struct fonts *)wanted;
    struct sign *known = &f->signs[wish % (sizeof f->signs / sizeof *f->signs)], sign = { .letter = wish, .font = f->first };
    if (known->letter == wish && known->font)
        return known;
    const uint32_t letter = wish & ~(AS_EMOJI | AS_TEXT);
    if ((wish & AS_EMOJI || (letter == wish && letter > 0x2300 && is_emoji(letter))) && take_emoji(&sign, letter)) {
        *known = sign;
        return known;
    }
    const int is_private = letter >= 0xe000 && letter <= 0xf8ff;  // every font has something else there, mostly icons
    int is_hidden = 0;
    for (int i = 0; i < f->count && !sign.glyph; i++) {
        struct choice *c = &f->choices[i];
        if (c->face && !is_for(c->face, letter))
            continue;
        if (!c->is_known && letter != ' ')
            look_for(c, f, 1);
        is_hidden |= c->file && c->face->hides;
        if (c->font && (sign.glyph = font_glyph(c->font, letter)))
            sign.font = c->font;
    }
    if (!sign.glyph && letter > 126 && !is_private && (sign.glyph = font_glyph(font_symbols(), letter)))
        sign.font = font_symbols();
    if (!sign.glyph && letter > 0x2300 && !is_private && take_emoji(&sign, letter)) {
        *known = sign;
        return known;
    }
    if (sign.glyph && f->wish.feature_count)
        sign.glyph = font_swap(sign.font, sign.glyph, f->wish.features, f->wish.feature_count);
    sign.advance = font_advance(sign.font, sign.glyph);
    if (!sign.glyph && letter - 0xff01 < 94 && (sign.glyph = font_glyph(sign.font, letter - 0xfee0))) {  // a letter as wide as Chinese ones
        sign.shift = (1 - font_advance(sign.font, sign.glyph)) / 2;
        sign.advance = 1;
    }
    if (is_hidden || (!sign.glyph && is_private))  // empty room looks better than a box for "missing"
        sign.glyph = font_glyph(sign.font, ' ');
    *known = sign;
    return known;
}

void fonts_use(const struct face *const *list, int count) {
    const struct face **new = malloc((count + made.count + 1) * sizeof *new);
    if (!new)
        page_failed("There isn't enough memory for that.");
    if (count)
        memcpy(new, list, count * sizeof *list);
    for (size_t i = 0; i < made.count; i++)
        if (made.items[i].is_used)
            new[count++] = made.items[i].face;
    if (count == face_count && (!count || !memcmp(faces, new, count * sizeof *new))) {
        free(new);
        return;
    }
    free(faces);
    faces = new;
    face_count = count;
    fonts_news++;
    for (struct fonts *f = all; f; f = f->next)
        choose(f);
}

const struct face *face_make(const char *text, size_t length) {
    struct chunk *moment = chunk_new(4096), *before = read_into(moment);
    struct sheet *sheet = css_sheet(text, length, now.base, 0);
    struct scope *rules = css_scope_of(&sheet, 1);
    int count;
    const struct face *const *face = css_faces(rules, &count);
    struct tokens rest = count ? face[0]->sources : (struct tokens){ 0 }, name;
    const struct token *address;
    const int is_fine = count == 1 && next_source(&rest, &name, &address);
    read_into(before);
    chunk_leave(moment);
    if (!is_fine) {
        css_scope_leave(rules);
        return NULL;
    }
    ADD(&made) = (struct made){ rules, face[0], 0 };
    return face[0];
}

void face_use(const struct face *face, int is_used) {
    for (size_t i = 0; i < made.count; i++)
        if (made.items[i].face == face && made.items[i].is_used != is_used) {
            made.items[i].is_used = is_used;
            news |= STYLES_TOO;
        }
}

int face_is_known(const struct face *face) {
    int is_known = 0;
    for (int i = 0; i < face_count; i++)
        is_known |= faces[i] == face;
    for (size_t i = 0; i < made.count; i++)
        is_known |= made.items[i].face == face;
    return is_known;
}

// For a line's height and for sizes that go by the letters. The first font is ordered, even if nothing is written with it.
void fonts_want(const struct fonts *wanted) {
    struct fonts *f = (struct fonts *)wanted;
    if (f->is_wanted)
        return;
    f->is_wanted = 1;
    for (int i = 0; i < f->count; i++) {
        if (!f->choices[i].is_known && is_for(f->choices[i].face, ' '))
            look_for(&f->choices[i], f, 1);
        if (f->choices[i].font || f->choices[i].file)
            break;
    }
    settle(f);
}

int fonts_need(const struct fonts *f, const char *text, size_t length, const struct face **needed, int most) {
    int count = 0;
    for (int i = 0; i < f->count && count < most; i++)
        for (const char *at = text, *end = text + length; at < end && f->choices[i].face;)
            if (is_for(f->choices[i].face, read_utf8(&at, end))) {
                needed[count++] = f->choices[i].face;
                break;
            }
    return count;
}

int fonts_arrived(const struct file *file) {
    int changes = 0;
    fonts_news++;
    for (struct fonts *f = all; f; f = f->next) {
        int is_new = 0;
        for (int i = 0; i < f->count; i++) {
            struct choice *c = &f->choices[i];
            if (c->file == file || !c->is_known) {  // blanks don't order a font, but they take it if it's here
                look_for(c, f, c->file == file);
                is_new |= c->is_known;
            }
        }
        if (is_new) {
            settle(f);
            changes |= PLACES | (f->is_measured ? LOOKS : 0);
        }
    }
    return changes;
}

void fonts_forget(void) {        // the page is gone. The browser's own letters stay
    struct fonts **at = &all;
    while (*at) {
        struct fonts *f = *at;
        if (is_generic(f->wish.families[0]) && !f->wish.families[1] && !f->wish.size && !f->wish.axis_count && !f->wish.feature_count) {
            at = &f->next;
            continue;
        }
        *at = f->next;
        free(f->choices);
        free(f);
    }
    glyphs_forget();
    font_forget_likes();
    free(faces);
    faces = NULL;
    face_count = fonts_go_by_size = made.count = 0;
}
