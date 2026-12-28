// Paints the page.
#pragma once
#include "picture.h"

struct move { float x, y; };

// paint.c
void paint_prepare(void);                       // what's above what. Once for each layout
extern LIST(struct box *) page_texts;           // all boxes with lines of text, in the order of the page
struct move move_inside(const struct box *b);     // from the places of what's in a box to those in the window
void paint_page(struct dots view, float x, float y);  // into this part of the window. The page was scrolled by x and y
struct node *paint_find(struct dots view, float x, float y, int at_x, int at_y);  // the part that's there in the window, or NULL
struct matrix turns_of(const struct style *s, struct area area);  // what "transform" does with something in this area
struct edges turned_edges(struct edges edges, struct matrix matrix);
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
    const struct look *whole;                   // if this is a piece of a link that goes over several lines: all of them, one after the other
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

// select.c: text that's selected, for copying it. All places are in the window
void select_start(struct node *on, float x, float y);  // this part of the page is there
void select_go_on(struct node *on, float x, float y);
void select_all(void);
void select_nothing(void);
size_t select_copy(char *to, size_t room);      // with a 0 at its end. Returns how long it is
int select_in(const struct box *b, uint32_t start, uint32_t length, uint32_t *from, uint32_t *to);  // which letters between these two
                                                // are selected, counted in the text of the box. 0 if there are none

// svg.c
void paint_svg(const struct node *svg, struct area area, float w, float h);  // it's w x h big, and gets as big as the area

// fields.c
int paint_frame(const struct box *b, struct area area);  // the box of a field that looks like in other browsers. Returns 0 if it doesn't
void paint_field(const struct box *b, struct area content);
