// Paints the page.
#pragma once
#include "picture.h"

struct move { float x, y; };

// paint.c
void paint_prepare(void);                       // what's above what. Once for each layout
void paint_page(struct dots view, float x, float y);  // into this part of the window. The page was scrolled by x and y
struct node *paint_find(struct dots view, float x, float y, int at_x, int at_y);  // the part that's there in the window, or NULL
struct matrix turns_of(const struct style *s, struct area area);  // what "transform" does with something in this area
int box_turns(const struct box *b, struct matrix *matrix);  // what "transform" does with it. Returns 0 if there's nothing like that
int box_clips(const struct box *b);             // whether what's outside of it is cut off
void paint_text_of(const struct box *b);        // only what's written in it
extern struct dots paint_view;                  // the part of the window for the page

// decor.c: what a box looks like. All places are in the window.
struct look {
    const struct style *style;
    struct area outer, inner, content;          // with its border, without it, and without its padding, too
    float border[4], radii[8], inner_radii[8];
    int has_no_background;                      // the window shows it instead
};
struct look look_of(const struct style *s, struct area outer, const float border[4], const float padding[4]);
void paint_look(const struct look *look, const struct box *b);  // shadows, background and border. The box is for text that cuts out its background
void paint_background(const struct look *look, struct dots all);  // of the whole page
void paint_outline(const struct look *look);
void paint_edge(struct area area, int side, word style, uint32_t color);  // one straight piece of a border
struct shade { float at; uint32_t color; };
void mix_shades(const struct shade *stops, int count, int by_alpha, uint32_t shades[SHADES]);  // all colors from the first stop to the last. In style
                                                // sheets, they're multiplied by alpha before they get mixed, and in drawings after that
void paint_image(const struct image *image, struct area area, struct picture_size size, struct position position, struct repeats repeats,
                 struct area clip, const float radii[8]);

// text.c
void paint_text(const struct box *b, const struct piece *p, struct move move, float limit);  // letters behind the limit are left out
float ellipsis_width(const struct box *b);
void paint_ellipsis(const struct box *b, const struct line *line, struct move move, float limit);
void paint_marker(const struct box *b, struct move move);
void paint_mark(const struct marker *m, const struct style *s, float x, float y, float size);  // a small sign, like the dot of a list
float paint_letters(const struct style *s, const char *text, size_t length, float x, float base, uint32_t color);  // returns how wide they are
extern uint32_t paint_text_as;                  // a color for all text, or 0

// svg.c
void paint_svg(const struct node *svg, struct area area, float w, float h);  // it's w x h big, and gets as big as the area

// fields.c
int paint_frame(const struct box *b, struct area area);  // the box of a field that looks like in other browsers. Returns 0 if it doesn't
void paint_field(const struct box *b, struct area content);
