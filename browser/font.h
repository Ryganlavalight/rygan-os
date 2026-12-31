// What's inside of a font, for the files that read them: font.c, woff.c, vary.c, curves.c and pairs.c. Numbers in there are big
// endian. Fonts come from websites, so nothing in them can be trusted: behind their end, everything is 0.
#pragma once
#include "draw.h"

static inline uint32_t u8(const struct font *f, uint32_t at) { return at < f->size ? f->data[at] : 0; }
static inline uint32_t u16(const struct font *f, uint32_t at) { return at < f->size && at + 1 < f->size ? f->data[at] << 8 | f->data[at + 1] : 0; }
static inline int s16(const struct font *f, uint32_t at) { return (int16_t)u16(f, at); }
static inline uint32_t u32(const struct font *f, uint32_t at) { return u16(f, at) << 16 | u16(f, at + 2); }
uint32_t font_table(const struct font *f, const char name[4]);  // where it is, or 0

struct face;
struct wish;
struct font *font_read(const uint8_t *data, size_t size);  // or NULL if it's broken. The data has to stay
void font_free(struct font *f);
const struct font *font_like(const struct font *f, const struct face *face, const struct wish *wish);  // the way the page wants it
void font_forget_likes(void);                              // all of those

// Letters look sharper when their lower edge, the top of the small ones and the top of the big ones are exactly between two
// rows of dots. So this stretches them a little. Round letters are a bit higher than flat ones, which only looks blurry.
struct zones { float scale, small, big; int crisp; };
struct outline {                 // what's drawn now
    const struct font *font;
    struct shape *shape;
    struct zones zones;
    float x, y;
};
struct point outline_place(const struct outline *o, struct matrix m, float x, float y);
float font_widening(const struct font *f, int glyph);      // how much wider a glyph is in this version. For fonts without a table that says it

// curves.c
void curves_outline(const struct outline *o, int glyph);

// vary.c
void vary_read(struct font *f);
int vary_has(const struct font *f, uint32_t axis);
void vary_set(struct font *f, uint32_t axis, float value);
void vary_points(const struct font *f, int glyph, struct point *points, int count, const uint16_t *ends, int contours);
float vary_advance(const struct font *f, int glyph);       // how much wider
float vary_pair(const struct font *f, uint32_t outer, uint32_t inner);
float vary_height(const struct font *f, uint32_t name);    // how much more a height is in this version, like "xhgt"
#define TAG(a, b, c, d) ((uint32_t)(a) << 24 | (b) << 16 | (c) << 8 | (d))

// pairs.c
struct pair { uint32_t pair; float by; };
#define KNOWN_PAIRS 1024
struct pairs *pairs_read(const struct font *f);            // or NULL if there's nothing
void pairs_free(struct pairs *pairs);
int pairs_know(const struct font *f);                      // whether they say something about kerning
float pairs_kern(const struct font *f, int left, int right);

// woff.c
uint8_t *font_unpack(const uint8_t *data, size_t size, size_t *unpacked);  // a font that was made smaller for the web. NULL if it's broken
