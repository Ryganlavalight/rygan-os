// Drawing: shapes with smooth edges, letters, pictures and colors that run into each other.
#pragma once
#include "base.h"

struct matrix { float a, b, c, d, e, f; };  // x' = ax + cy + e and y' = bx + dy + f
static const struct matrix same_place = { 1, 0, 0, 1, 0, 0 };
struct matrix matrix_then(struct matrix first, struct matrix second);
struct matrix matrix_back(struct matrix m);     // the way back
struct area { float x, y, wide, high; };
struct dots { int x, y, wide, high; };          // the same in whole dots
struct dots dots_of(struct area area);          // the dots that are closest
struct dots dots_both(struct dots a, struct dots b);  // what's in both

// shape.c. A shape is made of lines, and curves get turned into many short ones.
struct point { float x, y; };
struct part { size_t start; int closed; };
struct shape {
    LIST(struct point) points;
    LIST(struct part) parts;
    float detail;                // how big one unit will be drawn, in dots. 0 means 1
};
void shape_clear(struct shape *shape);
void shape_free(struct shape *shape);
void shape_move(struct shape *shape, float x, float y);
void shape_line(struct shape *shape, float x, float y);
void shape_curve(struct shape *shape, float cx, float cy, float x, float y);
void shape_cubic(struct shape *shape, float ax, float ay, float bx, float by, float x, float y);
void shape_arc(struct shape *shape, float rx, float ry, float turn, int large, int sweep, float x, float y);  // like in SVG
void shape_close(struct shape *shape);
void shape_oval(struct shape *shape, float cx, float cy, float rx, float ry);
void shape_round(struct shape *shape, struct area area, const float radii[8]);  // a box with round corners: for each one,
                                 // from the top left on clockwise, how wide and how high it is
struct stroke {
    float width, miter;
    int cap, join;               // W_butt, W_round or W_square, and W_miter, W_round or W_bevel
    const float *dashes;
    int dash_count;
    float dash_start;
};
void shape_stroke(struct shape *to, const struct shape *from, const struct stroke *stroke);  // the outline of a thick line

// How much of each dot something covers: 0 is nothing, and 255 is all of it.
// What's inside of a shape: SIMPLE is the fastest, for shapes whose lines never lie on or across each other.
enum filling { SIMPLE, EVEN_ODD, NOT_ZERO };
struct mask { struct dots at; uint8_t *cover; uint64_t what; };  // the last one is for the notes below
struct mask mask_of(const struct shape *shape, struct matrix matrix, enum filling filling, struct dots limit);  // the cover is NULL
                                 // if it's empty. Free it later
#define MOST_BLUR   532         // stronger ones look like this one. It's the same in Chromium
#define MOST_SHADOW 256         // and for the blur of a shadow
void mask_blur(struct mask *mask, float across, float down);  // makes it bigger, too
int blur_reach(float by);        // by how much

// draw.c. Everything is drawn into a layer: the window, or one that's put into it later.
// Colors are 0xAARRGGBB. In the dots of layers and pictures, the colors are already multiplied by alpha.
struct layer {
    struct dots at;              // the part of the window that it stands for
    uint32_t *dots;
    struct dots clip;            // only draws in here
    struct mask *mask;           // and only so much, or NULL
    float fade;                  // for everything that's drawn: 1 is all of it, and 0 is nothing
    word blend;                  // how that and what's here already become one color, or 0 if it just covers it
    int is_mirrored;             // a blur takes what's around it from the inside, like in a mirror. Otherwise there's nothing
    size_t first;                // the first note about something in it
    struct layer *below;
};
extern struct layer *layer;      // where everything goes now

// Everything can be written down instead of being drawn: where it would go, and a number that's another one if it looks different. Comparing
// that with the last time shows which parts of the window have to be painted again. Then layers have no dots, and masks only say what they are.
struct note { struct dots at; uint64_t what; };
typedef LIST(struct note) note_list;
extern note_list *draw_notes;    // NULL: it gets drawn
uint64_t layer_what(const struct layer *layer);  // all notes about it become this number. 0 if it was drawn
void layer_join(const struct layer *layer, uint64_t more);  // they become one note
struct mask mask_noted(struct dots at, uint64_t what);
#define WHAT(hash, type, ...) hash_more(hash, (type[]){ __VA_ARGS__ }, sizeof (type[]){ __VA_ARGS__ })
#define MOST_PARTS 8
struct parts { struct dots items[MOST_PARTS]; int count; };  // of the window
void parts_add(struct parts *parts, struct dots at);  // makes the others bigger if there are too many
int parts_join(struct parts *parts, struct dots at);  // makes one part out of all that touch this place, and the place itself. Returns 0 if
                                 // that's how it was before
void notes_compare(const note_list *old, const note_list *new, struct parts *parts);  // adds all that's different

struct paint {
    enum { PLAIN, LINEAR, RADIAL, CONIC, PICTURE } kind;
    uint32_t color;
    float alpha;                 // for all of it
    struct matrix from_window;   // where a dot of the window is in the picture. In gradients, they go from 0 to 1
    const uint32_t *colors;      // SHADES of them, for gradients
    float first, last;           // the shades only go from here to there
    int repeats, reflects;       // the gradient starts again after its end
    const uint32_t *dots;        // for pictures
    uint64_t what;               // which one that is, for the notes
    int wide, high;
    int repeats_x, repeats_y;
    float step_x, step_y;        // the distance from one to the next, if it repeats
};
#define SHADES 1024
struct paint plain(uint32_t color);

void layer_start(struct layer *new, struct dots at);          // full of nothing. `at` should only be as big as what can be seen
void layer_end(float alpha, const struct matrix *matrix);     // puts it into the one below. The matrix is NULL if it stays there
void layer_end_masked(float alpha, const struct mask *mask);
void layer_cut(struct layer *layer, const struct mask *mask);  // only leaves so much of it. The mask is as big as the layer
struct clip { struct dots clip; struct mask *mask; };
struct clip clip_to(struct area area, const float radii[8]);  // returns what it was before. Radii can be NULL
struct clip clip_to_mask(struct mask mask);                   // takes the mask over
struct clip clip_to_shape(const struct shape *shape, struct matrix matrix, enum filling filling);
void clip_back(struct clip before);

void draw_area(struct dots at, const struct mask *mask, const struct paint *paint);  // only where the mask is, if there's one
void draw_box(struct area area, uint32_t color);
void draw_round(struct area area, const float radii[8], const struct paint *paint);
void draw_shape(const struct shape *shape, struct matrix matrix, enum filling filling, const struct paint *paint);
void draw_shadow(struct area area, const float radii[8], float blur, uint32_t color, struct area without, const float without_radii[8]);
void draw_inner_shadow(struct area area, const float radii[8], struct area hole, const float hole_radii[8], float blur, uint32_t color);
uint32_t multiplied(uint32_t color);
int is_round(const float radii[8]);                           // whether any corner is

// font.c
struct font {
    const uint8_t *data;
    size_t size;
    word family;
    int weight, italic;
    float units;                 // how many of them are as long as the letters are big. All other lengths are in these
    float ascent, descent, gap, x_height, cap_height;
    float average, widest;       // how wide a letter usually is, and the widest one
    uint32_t glyf, loca, hmtx, kern, map;  // where its tables are. 0 if it doesn't have one
    int glyph_count, advance_count, long_places, pair_count, map_kind;
    int is_crisp;                // its letters are stretched a little, so that they look sharper
    uint16_t quick[256];         // the glyphs for the first characters
    int is_bold;                 // that's what its file says
    int is_bolder;               // because it isn't bold itself
    uint32_t cff;                // curves.c
    uint32_t colr, cpal;         // glyphs in color, and their colors
    float down;                  // its glyphs are drawn this much lower, for a size of 1
    int emoji_sign;              // if this is the font with the emojis, the glyph for "this is one", U+FE0F. Otherwise 0
    struct pairs *pairs;         // pairs.c
    struct pair *known_pairs;
#define MOST_AXES 20
    int axis_count;              // vary.c: this font can have any weight, for example. Then it's one of its versions,
    float places[MOST_AXES];     // and that's where it is on each axis
    const struct font *base;     // the one that this one was made from
    struct font *next;
};
const struct font *font_find(word family, int weight, int italic);  // the closest one of the browser's own, or NULL
const struct font *font_symbols(void);   // has many characters that the others don't
const struct font *font_emojis(void);
void fonts_start(void);
int font_glyph(const struct font *font, uint32_t character);  // 0 if it doesn't have this one
float font_advance(const struct font *font, int glyph);       // how far the next letter is away, for a size of 1
float font_kern(const struct font *font, int left, int right);
struct axis;
int font_swap(const struct font *font, int glyph, const struct axis *features, int count);  // the shape that a style wants, like digits that are all as wide
#define MOST_JOINED 64
int font_joins(const struct font *font, int glyph, int is_spaced);  // how many letters can become one that starts with this one, or 0
int font_join(const struct font *font, int *glyphs, int count, int is_spaced);  // changes the first one. Returns how many of the others are in it
void font_outline(const struct font *font, int glyph, float size, float x, float y, int crisp, struct shape *shape);
int font_layers(const struct font *font, int glyph, uint32_t *first);  // how many glyphs on top of each other this one is, if it's in color
int font_layer(const struct font *font, uint32_t number, uint32_t *color);  // the glyph of one of them. If it has no color, that stays
void draw_glyph(const struct font *font, int glyph, float size, float x, float baseline, int slanted, uint32_t color, int is_plain);  // plain:
                                 // only in this color
void glyphs_forget(void);
