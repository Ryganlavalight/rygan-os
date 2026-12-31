// Letters that change next to others: some pairs are closer together, like "AV", and some letters become one, like "fi". And
// some letters have several shapes that a page can choose from. Fonts have big tables for all of that (GPOS and GSUB).
// shortcut: this only reads the parts that Latin letters and icons need. Letters like the Arabic ones, which look different in
// each place of a word, need the rest.
#include "style.h"
#include "font.h"

struct place { uint32_t at; int number, must; };  // a table with pairs. All with the same number belong together, and the first one that fits counts
typedef LIST(struct place) places;
struct pairs {
    places closer, joins;
    uint8_t *most[2];            // for each glyph, how many letters can become one that starts with it, and that also when letters are far apart
};

static int which(const struct font *f, uint32_t list, int glyph) {  // in a list of glyphs, or -1
    const int has_ranges = u16(f, list) == 2;
    int low = 0, high = u16(f, list + 2);
    while (low < high) {
        const int middle = (low + high) / 2;
        const uint32_t at = list + 4 + (has_ranges ? 6 : 2) * middle;
        if (glyph < (int)u16(f, at))
            high = middle;
        else if (glyph > (int)u16(f, at + (has_ranges ? 2 : 0)))
            low = middle + 1;
        else
            return has_ranges ? (int)u16(f, at + 4) + glyph - (int)u16(f, at) : middle;
    }
    return -1;
}

static uint32_t class_of(const struct font *f, uint32_t list, int glyph) {
    if (u16(f, list) == 1) {
        const int first = u16(f, list + 2);
        return glyph >= first && glyph < first + (int)u16(f, list + 4) ? u16(f, list + 6 + 2 * (glyph - first)) : 0;
    }
    int low = 0, high = u16(f, list + 2);
    while (low < high) {
        const int middle = (low + high) / 2;
        const uint32_t at = list + 4 + 6 * middle;
        if (glyph < (int)u16(f, at))
            high = middle;
        else if (glyph > (int)u16(f, at + 2))
            low = middle + 1;
        else
            return u16(f, at + 4);
    }
    return 0;
}

static uint32_t find_script(const struct font *f, uint32_t scripts) {
    static const uint32_t best[] = { TAG('l', 'a', 't', 'n'), TAG('D', 'F', 'L', 'T'), TAG('d', 'f', 'l', 't') };
    for (int i = 0; i < 3; i++)
        for (uint32_t k = 0; k < u16(f, scripts); k++)
            if (u32(f, scripts + 2 + 6 * k) == best[i])
                return scripts + u16(f, scripts + 6 + 6 * k);
    return u16(f, scripts) ? scripts + u16(f, scripts + 6) : 0;
}

// Finds all tables of one kind that belong to these features, like "kern".
static void find_tables(const struct font *f, uint32_t table, const uint32_t *features, uint32_t kind, uint32_t far_kind, places *found) {
    const uint32_t all = table + u16(f, table + 6), lookups = table + u16(f, table + 8), script = find_script(f, table + u16(f, table + 4));
    const uint32_t language = script && u16(f, script) ? script + u16(f, script) : 0, count = u16(f, lookups);
    uint8_t *used = calloc(1, count + 1);  // 1, or 2 if it has to be done
    if (!used)
        page_failed("There isn't enough memory for that.");
    for (uint32_t i = 0; language && i < u16(f, language + 4); i++) {
        const uint32_t number = u16(f, language + 6 + 2 * i), name = all + 2 + 6 * number, feature = all + u16(f, name + 4);
        for (const uint32_t *wanted = features; number < u16(f, all) && *wanted; wanted++)
            for (uint32_t j = 0; u32(f, name) == *wanted && j < u16(f, feature + 2); j++)
                if (u16(f, feature + 4 + 2 * j) < count)
                    used[u16(f, feature + 4 + 2 * j)] |= 1 + (*wanted == TAG('r', 'l', 'i', 'g') || *wanted == TAG('c', 'c', 'm', 'p'));
        page_steps(1 + u16(f, feature + 2) / 8);
    }
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t lookup = lookups + u16(f, lookups + 2 + 2 * i);
        for (uint32_t k = 0; used[i] && k < u16(f, lookup + 4); k++) {
            uint32_t at = lookup + u16(f, lookup + 6 + 2 * k), is = u16(f, lookup);
            if (is == far_kind)
                is = u16(f, at + 2), at += u32(f, at + 4);
            if (is == kind)
                ADD(found) = (struct place){ at, i, used[i] > 1 };
            page_steps(1);
        }
    }
    free(used);
}

int font_swap(const struct font *f, int glyph, const struct axis *features, int count) {
    const uint32_t gsub = font_table(f, "GSUB");
    for (const struct axis *a = features; gsub && a < features + count; a++)
        for (uint32_t kind = 1; kind <= 3 && a->value > 0; kind += 2) {  // letters with one other shape, and those with several
            const uint32_t wanted[] = { a->name, 0 };
            places found = { 0 };
            find_tables(f, gsub, wanted, kind, 7, &found);
            int done = -1;       // the last one of these that changed it
            for (size_t i = 0; i < found.count; i++) {
                const uint32_t at = found.items[i].at;
                const int place = done == found.items[i].number ? -1 : which(f, at + u16(f, at + 2), glyph);
                if (place < 0)
                    continue;
                const uint32_t others = at + u16(f, at + 6 + 2 * place);
                const int other = kind == 3 ? a->value <= u16(f, others) ? (int)u16(f, others + 2 * (int)a->value) : glyph
                                  : u16(f, at) == 1 ? (glyph + s16(f, at + 4)) & 0xffff : (int)u16(f, at + 6 + 2 * place);
                glyph = other < f->glyph_count ? other : glyph;
                done = found.items[i].number;
            }
            free(found.items);
        }
    return glyph;
}

static void count_letters_in(const struct font *f, struct pairs *p) {
    p->most[0] = calloc(2, f->glyph_count + 1);
    if (!p->most[0])
        page_failed("There isn't enough memory for that.");
    p->most[1] = p->most[0] + f->glyph_count;
    for (size_t i = 0; i < p->joins.count; i++) {
        const uint32_t at = p->joins.items[i].at;
        for (int glyph = 0; glyph < f->glyph_count; glyph++) {
            const int place = which(f, at + u16(f, at + 2), glyph);
            const uint32_t set = place < 0 ? 0 : at + u16(f, at + 6 + 2 * place);
            for (uint32_t k = 0; set && k < u16(f, set); k++) {
                const uint32_t letters = u16(f, set + u16(f, set + 2 + 2 * k) + 2);
                for (int must = 0; must <= p->joins.items[i].must; must++)
                    if (letters > p->most[must][glyph] && letters <= MOST_JOINED)
                        p->most[must][glyph] = letters;
            }
            page_steps(1 + (set ? u16(f, set) : 0));
        }
    }
}

void pairs_free(struct pairs *p) {
    if (!p)
        return;
    free(p->closer.items);
    free(p->joins.items);
    free(p->most[0]);
    free(p);
}

struct pairs *pairs_read(const struct font *f) {
    static const uint32_t kern[] = { TAG('k', 'e', 'r', 'n'), 0 }, join[] = { TAG('r', 'l', 'i', 'g'), TAG('c', 'c', 'm', 'p'), TAG('l', 'i', 'g', 'a'), TAG('c', 'l', 'i', 'g'), 0 };
    const uint32_t gpos = font_table(f, "GPOS"), gsub = font_table(f, "GSUB");
    struct pairs *p = calloc(1, sizeof *p);
    if (!p)
        page_failed("There isn't enough memory for that.");
    if (gpos)
        find_tables(f, gpos, kern, 2, 9, &p->closer);
    if (gsub)
        find_tables(f, gsub, join, 4, 7, &p->joins);
    if (p->joins.count)
        count_letters_in(f, p);
    if (p->joins.count || p->closer.count)
        return p;
    pairs_free(p);
    return NULL;
}

// What a pair says about its first letter: a list of numbers, and the bits say which ones there are. In fonts that can have
// any weight, each number also leads to how it changes.
static float number_in(const struct font *f, uint32_t parent, uint32_t at, uint32_t bits) {
    const float by = bits & 4 ? s16(f, at + 2 * __builtin_popcount(bits & 3)) : 0;
    const uint32_t more = bits & 64 && f->axis_count ? u16(f, at + 2 * __builtin_popcount(bits & 63)) : 0;
    return more && u16(f, parent + more + 4) == 0x8000 ? by + vary_pair(f, u16(f, parent + more), u16(f, parent + more + 2)) : by;
}

static int is_pair(const struct font *f, uint32_t at, int left, int right, float *by) {
    const uint32_t bits = u16(f, at + 4), size = 2 * __builtin_popcount(bits) + 2 * __builtin_popcount(u16(f, at + 6));
    const int place = which(f, at + u16(f, at + 2), left);
    if (place < 0)
        return 0;
    if (u16(f, at) == 2) {       // all glyphs are in classes, and there's a number for each pair of those
        const uint32_t a = class_of(f, at + u16(f, at + 8), left), b = class_of(f, at + u16(f, at + 10), right), count = u16(f, at + 14);
        if (!b || a >= u16(f, at + 12) || b >= count)
            return 0;
        *by += number_in(f, at, at + 16 + size * (a * count + b), bits);
        return 1;
    }
    const uint32_t set = at + u16(f, at + 10 + 2 * place);
    uint32_t low = 0, high = u16(f, set);
    while (low < high && u16(f, at) == 1) {
        const uint32_t middle = (low + high) / 2, pair = set + 2 + (2 + size) * middle, other = u16(f, pair);
        if (other == (uint32_t)right) {
            *by += number_in(f, set, pair + 2, bits);
            return 1;
        }
        *(other < (uint32_t)right ? &low : &high) = other < (uint32_t)right ? middle + 1 : middle;
    }
    return 0;
}

int pairs_know(const struct font *f) { return f->pairs && f->pairs->closer.count; }

float pairs_kern(const struct font *f, int left, int right) {
    const struct pairs *p = f->pairs;
    const uint32_t pair = (uint32_t)left << 16 | right;
    struct pair *known = &f->known_pairs[(pair * 2654435761u) >> 22];
    if (known->pair == pair && pair)
        return known->by;
    float by = 0;
    int done = -1;
    page_steps(p->closer.count);
    for (size_t i = 0; i < p->closer.count; i++)
        if (p->closer.items[i].number != done && is_pair(f, p->closer.items[i].at, left, right, &by))
            done = p->closer.items[i].number;
    known->pair = pair, known->by = by;
    return by;
}

int font_joins(const struct font *f, int glyph, int is_spaced) {
    return f->pairs && f->pairs->most[0] && glyph >= 0 && glyph < f->glyph_count ? f->pairs->most[is_spaced][glyph] : 0;
}

int font_join(const struct font *f, int *glyphs, int count, int is_spaced) {
    for (size_t i = 0; i < f->pairs->joins.count; i++) {
        const struct place *p = &f->pairs->joins.items[i];
        const int place = is_spaced && !p->must ? -1 : which(f, p->at + u16(f, p->at + 2), glyphs[0]);
        const uint32_t set = place < 0 ? 0 : p->at + u16(f, p->at + 6 + 2 * place);
        for (uint32_t k = 0; set && k < u16(f, set); k++) {
            const uint32_t join = set + u16(f, set + 2 + 2 * k);
            const int letters = u16(f, join + 2);
            int same = 1, used = 1;
            while (same < letters) {
                const int wanted = u16(f, join + 4 + 2 * (same - 1)), is_same = used < count && wanted == glyphs[used];
                if (!is_same && !(f->emoji_sign && (wanted == f->emoji_sign || (used < count && glyphs[used] == f->emoji_sign))))
                    break;       // that sign can be missing, and some texts have too many of them
                same += is_same || wanted == f->emoji_sign;
                used += is_same || wanted != f->emoji_sign;
            }
            page_steps(1);
            if (letters > 1 && same == letters && (int)u16(f, join) < f->glyph_count) {
                glyphs[0] = u16(f, join);
                return used - 1;
            }
        }
    }
    return 0;
}
