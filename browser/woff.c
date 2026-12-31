// Unpacks fonts from the web. WOFF is a font whose tables are packed like in a zip file. WOFF2 packs them better, and writes
// outlines in another way. Those become the usual ones here again, just without the hints for old screens.
#include "font.h"
#include "stb_image.h"
#include <brotli/decode.h>

#define MOST_UNPACKED (48u << 20)
#define MOST_TABLES 64

struct stream { uint8_t *at, *end; int is_over; };  // for reading, and for writing

static uint32_t take(struct stream *s, int bytes) {
    uint32_t number = 0;
    if (s->end - s->at < bytes) {
        s->is_over = 1;
        return 0;
    }
    while (bytes--)
        number = number << 8 | *s->at++;
    return number;
}

static void put(struct stream *s, uint32_t number, int bytes) {
    if (s->end - s->at < bytes) {
        s->is_over = 1;
        return;
    }
    for (int i = bytes; i--; number >>= 8)
        s->at[i] = number;
    s->at += bytes;
}

static uint32_t take_long(struct stream *s) {  // 7 bits in each byte, and the first bit says whether there are more
    uint32_t number = 0, byte = 128;
    for (int i = 0; i < 5 && byte & 128; i++)
        number = number << 7 | ((byte = take(s, 1)) & 127);
    return number;
}

static uint32_t take_short(struct stream *s) {  // small numbers only need one byte
    const uint32_t first = take(s, 1);
    return first == 253 ? take(s, 2) : first == 254 ? take(s, 1) + 506 : first == 255 ? take(s, 1) + 253 : first;
}

struct table {
    char name[4];
    int is_changed;              // it isn't written like in other fonts
    uint32_t size, packed;
    uint8_t *data;
};

// How far a point is away from the one before. The flag says how the next bytes have to be read.
static void take_step(struct stream *s, int flag, int by[2]) {
    static const int more[] = { 0, 256, 512, 768, 1024 };
    const int first = take(s, 1), sign_x = flag & 1 ? 1 : -1, sign_y = flag & 2 ? 1 : -1;
    by[0] = by[1] = 0;
    if (flag < 10) {
        by[1] = sign_x * (more[flag / 2] + first);
    } else if (flag < 20) {
        by[0] = sign_x * (more[(flag - 10) / 2] + first);
    } else if (flag < 84) {
        by[0] = sign_x * (1 + ((flag - 20) & 0x30) + (first >> 4));
        by[1] = sign_y * (1 + (((flag - 20) & 0x0c) << 2) + (first & 15));
    } else if (flag < 120) {
        by[0] = sign_x * (1 + more[(flag - 84) / 12] + first);
        by[1] = sign_y * (1 + more[(flag - 84) % 12 / 4] + (int)take(s, 1));
    } else if (flag < 124) {
        const int second = take(s, 1);
        by[0] = sign_x * ((first << 4) + (second >> 4));
        by[1] = sign_y * (((second & 15) << 8) + (int)take(s, 1));
    } else {
        by[0] = sign_x * ((first << 8) + (int)take(s, 1));
        by[1] = sign_y * (int)take(s, 2);
    }
}

enum { CONTOURS, POINTS, FLAGS, GLYPHS, PARTS, BOXES, HINTS, STREAMS };

static int take_outline(struct stream *s, int contours, struct stream *out) {  // returns how high it reaches
    uint32_t count = 0;
    for (int i = 0; i < contours; i++) {
        count += take_short(&s[POINTS]);
        put(out, count - 1, 2);
    }
    put(out, 0, 2);
    if (count > s[FLAGS].end - s[FLAGS].at) {
        s[FLAGS].is_over = 1;
        return 0;
    }
    const uint8_t *flags = s[FLAGS].at;
    const struct stream steps = s[GLYPHS];
    int y = 0, top = INT16_MIN;
    s[FLAGS].at += count;
    for (uint32_t i = 0; i < count; i++)
        put(out, !(flags[i] >> 7), 1);
    for (int side = 0; side < 2; side++) {
        s[GLYPHS] = steps;
        for (uint32_t i = 0; i < count; i++) {
            int by[2];
            take_step(&s[GLYPHS], flags[i] & 127, by);
            put(out, by[side], 2);
            y += side ? by[1] : 0;
            top = side && y > top ? y : top;
        }
    }
    take_short(&s[GLYPHS]);      // how many hints there are
    return top;
}

static void take_parts(struct stream *s, struct stream *out) {  // of a glyph that's made of others
    uint32_t flags, has_hints = 0;
    do {
        flags = take(&s[PARTS], 2);
        put(out, flags & ~256u, 2);  // the hints don't come along
        for (int bytes = 2 + (flags & 1 ? 4 : 2) + (flags & 8 ? 2 : flags & 64 ? 4 : flags & 128 ? 8 : 0); bytes; bytes--)
            put(out, take(&s[PARTS], 1), 1);
        has_hints |= flags & 256;
    } while (flags & 32 && !s[PARTS].is_over);
    if (has_hints)
        take_short(&s[GLYPHS]);
}

static int split_glyphs(const struct table *t, struct stream s[STREAMS], uint32_t *count) {
    struct stream in = { t->data, t->data + t->packed, 0 };
    uint32_t sizes[STREAMS];
    take(&in, 4);
    *count = take(&in, 2);
    take(&in, 2);
    for (int i = 0; i < STREAMS; i++)
        sizes[i] = take(&in, 4);
    for (int i = 0; i < STREAMS; i++) {
        if (sizes[i] > in.end - in.at)
            return 0;
        s[i] = (struct stream){ in.at, in.at + sizes[i], 0 };
        in.at += sizes[i];
    }
    return sizes[BOXES] >= (*count + 31) / 32 * 4;
}

static int write_glyphs(const struct table *t, struct stream *out, struct stream *places) {
    struct stream s[STREAMS];
    uint32_t count;
    if (!split_glyphs(t, s, &count))
        return 0;
    const uint8_t *start = out->at, *has_box = s[BOXES].at;
    s[BOXES].at += (count + 31) / 32 * 4;
    for (uint32_t i = 0; i < count; i++) {
        const int contours = (int16_t)take(&s[CONTOURS], 2);
        put(places, out->at - start, 4);
        if (!contours)
            continue;
        put(out, contours, 2);
        struct stream box = *out;
        for (int side = 0; side < 4; side++)
            put(out, has_box[i / 8] & 128 >> i % 8 ? take(&s[BOXES], 2) : 0, 2);
        if (contours < 0) {
            take_parts(s, out);
            continue;
        }
        const int top = take_outline(s, contours, out);
        box.at += 6;
        if (!(has_box[i / 8] & 128 >> i % 8))
            put(&box, top, 2);
    }
    put(places, out->at - start, 4);
    for (int i = 0; i < HINTS; i++)
        if (s[i].is_over)
            return 0;
    return 1;
}

static void write_widths(const struct table *t, uint32_t count, struct stream *out) {
    struct stream in = { t->data, t->data + t->packed, 0 };
    take(&in, 1);
    for (uint32_t i = 0; i < count; i++)
        put(out, take(&in, 2) << 16, 4);
}

static uint32_t number_in(const struct table *t, uint32_t at) { return t && at + 2 <= t->size ? t->data[at] << 8 | t->data[at + 1] : 0; }

// Puts the tables together into a font like all others.
static uint8_t *put_together(uint32_t kind, struct table *tables, int count, size_t *size) {
    const struct table *hhea = NULL, *glyf = NULL;
    size_t room[MOST_TABLES], all = 12 + 16 * count;
    for (int i = 0; i < count; i++) {
        hhea = memcmp(tables[i].name, "hhea", 4) ? hhea : &tables[i];
        glyf = memcmp(tables[i].name, "glyf", 4) || !tables[i].is_changed ? glyf : &tables[i];
    }
    uint32_t glyphs = 0;
    struct stream s[STREAMS];
    if (glyf && !split_glyphs(glyf, s, &glyphs))
        return NULL;
    const size_t outlines = glyf ? 14 * glyphs + 2 * (s[POINTS].end - s[POINTS].at) + 5 * (s[FLAGS].end - s[FLAGS].at) + (s[PARTS].end - s[PARTS].at) : 0;
    for (int i = 0; i < count; i++) {
        const struct table *t = &tables[i];
        room[i] = t == glyf ? outlines : !t->is_changed ? t->size : !memcmp(t->name, "loca", 4) ? 4 * glyphs + 4 : 4 * number_in(hhea, 34);
        all += (room[i] + 3) & ~3u;
    }
    uint8_t *font = all <= MOST_UNPACKED ? calloc(1, all) : NULL;
    if (!font)
        return NULL;
    struct stream list = { font, font + 12 + 16 * count, 0 }, places = { 0 };
    uint8_t *at = list.end, *of_glyphs = NULL;
    put(&list, kind, 4);
    put(&list, count, 2);
    list.at += 6;
    for (int i = 0; i < count; i++) {
        const struct table *t = &tables[i];
        memcpy(list.at, t->name, 4);
        list.at += 8;
        put(&list, at - font, 4);
        put(&list, room[i], 4);
        struct stream out = { at, at + room[i], 0 };
        if (t == glyf)
            of_glyphs = at;
        else if (t->is_changed && !memcmp(t->name, "loca", 4))
            places = out;
        else if (t->is_changed)
            write_widths(t, room[i] / 4, &out);
        else
            memcpy(at, t->data, room[i]);
        if (glyf && !memcmp(t->name, "head", 4) && room[i] > 51)
            at[50] = 0, at[51] = 1;   // the places of glyphs have 4 bytes now
        at += (room[i] + 3) & ~3u;
    }
    if (glyf && !write_glyphs(glyf, &(struct stream){ of_glyphs, of_glyphs + outlines, 0 }, &places)) {
        free(font);
        return NULL;
    }
    *size = all;
    return font;
}

static uint8_t *unpack_old(struct stream in, size_t *unpacked) {  // WOFF
    const uint8_t *start = in.at;
    const size_t size = in.end - in.at;
    struct table tables[MOST_TABLES];
    take(&in, 4);
    const uint32_t kind = take(&in, 4);
    take(&in, 4);
    const int count = take(&in, 2);
    in.at += 30;                 // up to the list of tables
    size_t all = 0;
    if (count > MOST_TABLES || size < 44)
        return NULL;
    for (int i = 0; i < count; i++) {
        struct table *t = &tables[i];
        const uint32_t name = take(&in, 4), place = take(&in, 4);
        put(&(struct stream){ (uint8_t *)t->name, (uint8_t *)t->name + 4, 0 }, name, 4);
        t->is_changed = 0;
        t->packed = take(&in, 4);
        t->size = take(&in, 4);
        t->data = (uint8_t *)start + place;
        take(&in, 4);
        all += t->size;
        if (place > size || t->packed > size - place || t->packed > t->size || all > MOST_UNPACKED)
            return NULL;
    }
    uint8_t *plain = malloc(all + 1), *at = plain, *font = NULL;
    int is_good = plain != NULL;
    for (int i = 0; i < count && is_good; i++) {
        struct table *t = &tables[i];
        if (t->packed < t->size) {
            is_good = stbi_zlib_decode_buffer((char *)at, t->size, (const char *)t->data, t->packed) == (int)t->size;
            t->data = at;
            at += t->size;
        }
    }
    if (is_good)
        font = put_together(kind, tables, count, unpacked);
    free(plain);
    return font;
}

static uint8_t *unpack_new(struct stream in, size_t *unpacked) {  // WOFF2
    static const char names[63][5] = { "cmap", "head", "hhea", "hmtx", "maxp", "name", "OS/2", "post", "cvt ", "fpgm", "glyf", "loca", "prep",
        "CFF ", "VORG", "EBDT", "EBLC", "gasp", "hdmx", "kern", "LTSH", "PCLT", "VDMX", "vhea", "vmtx", "BASE", "GDEF", "GPOS", "GSUB", "EBSC",
        "JSTF", "MATH", "CBDT", "CBLC", "COLR", "CPAL", "SVG ", "sbix", "acnt", "avar", "bdat", "bloc", "bsln", "cvar", "fdsc", "feat", "fmtx",
        "fvar", "gvar", "hsty", "just", "lcar", "mort", "morx", "opbd", "prop", "trak", "Zapf", "Silf", "Glat", "Gloc", "Feat", "Sill" };
    struct table tables[MOST_TABLES];
    take(&in, 4);
    const uint32_t kind = take(&in, 4);
    take(&in, 4);
    const int count = take(&in, 2);
    if (count > MOST_TABLES || in.end - in.at < 34 || kind == 0x74746366)  // shortcut: not for several fonts in one file, nobody uses that on the web
        return NULL;
    in.at += 34;
    size_t all = 0;
    for (int i = 0; i < count; i++) {
        struct table *t = &tables[i];
        const uint32_t flags = take(&in, 1), way = flags >> 6;
        put(&(struct stream){ (uint8_t *)t->name, (uint8_t *)t->name + 4, 0 }, (flags & 63) == 63 ? take(&in, 4) : 0, 4);
        if ((flags & 63) < 63)
            memcpy(t->name, names[flags & 63], 4);
        const int is_outline = !memcmp(t->name, "glyf", 4) || !memcmp(t->name, "loca", 4);
        t->is_changed = is_outline ? way != 3 : way != 0;
        t->size = take_long(&in);
        t->packed = t->is_changed ? take_long(&in) : t->size;
        all += t->packed;
        if (all > MOST_UNPACKED || (t->is_changed && way != (is_outline ? 0 : 1)) || (t->is_changed && !is_outline && memcmp(t->name, "hmtx", 4)))
            return NULL;
    }
    uint8_t *plain = malloc(all + 1), *at = plain, *font = NULL;
    size_t size = all;
    if (plain && !in.is_over && BrotliDecoderDecompress(in.end - in.at, in.at, &size, plain) == BROTLI_DECODER_RESULT_SUCCESS && size == all) {
        for (int i = 0; i < count; at += tables[i++].packed)
            tables[i].data = at;
        font = put_together(kind, tables, count, unpacked);
    }
    free(plain);
    return font;
}

uint8_t *font_unpack(const uint8_t *data, size_t size, size_t *unpacked) {
    const struct stream in = { (uint8_t *)data, (uint8_t *)data + size, 0 };
    return size < 48 ? NULL : !memcmp(data, "wOF2", 4) ? unpack_new(in, unpacked) : !memcmp(data, "wOFF", 4) ? unpack_old(in, unpacked) : NULL;
}
