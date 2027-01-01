// Paints the page.
#pragma once
#include "picture.h"

struct move { float x, y; };

// paint.c
void paint_prepare(void);                       // what's above what. Once for each layout
extern LIST(struct box *) page_texts;           // all boxes with lines of text, in the order of the page
struct move paint_stuck(const struct box *b);     // how far one with `position: sticky` is from its usual place now
struct move move_inside(const struct box *b);     // from the places of what's in a box to those in the window
void paint_page(struct dots view, float x, float y);  // into this part of the window. The page was scrolled by x and y
void paint_glass(struct parts *parts);  // after the notes for the whole page: makes the parts bigger where glass is painted again
void glass_forget(void);         // gives back the memory for that
void paint_scrolled(struct dots view, float x, float y);  // the same without painting it, for whoever wants to know where something is
struct node *paint_find(struct dots view, float x, float y, int at_x, int at_y);  // the part that's there in the window, or NULL
extern LIST(struct node *) paint_all_there;  // and what's behind that, from the back to the front. The same one can be in it more than once
int turns(const struct style *s);                                            // whether "transform" or one like it says something
struct matrix turns_of(const struct style *s, struct area area);  // what "transform" does with something in this area
struct edges turned_edges(struct edges edges, struct matrix matrix);
int box_turns(const struct box *b, struct matrix *matrix);  // what "transform" does with it. Returns 0 if there's nothing like that
int box_clips(const struct box *b);             // whether what's outside of it is cut off
void paint_text_of(const struct box *b);        // only what's written in it
extern struct dots paint_view;                  // the part of the window for the page
struct area inside_window(const struct box *b);  // where what's in a box goes
struct area outside_window(const struct box *b);  // where the box itself is
struct area inside_page(const struct box *b);   // the first one, but on the page, which stays the same when that gets scrolled
struct area look_inside(const struct box *b);   // without its border
struct area turned_window(const struct box *b, struct area area);  // the same for any part of it, if "transform" turns it or makes it bigger, too. The
                                                // area is on the page, and what comes back is the rectangle around it
void paint_bars(const struct box *b);           // that show where something was scrolled to
#define SELECTED 0x803399ff                     // the color behind text that's selected

// decor.c: what a box looks like. All places are in the window.
struct look {
    const struct style *style;
    struct area outer, inner, content;          // with its border, without it, and without its padding, too
    float border[4], radii[8], inner_radii[8];
    int has_no_background;                      // the window shows it instead
    const struct look *whole;                   // if this is a piece of a link that goes over several lines: all of them, one after the other
    struct area reach;                          // if it can be scrolled: where all that's in it is
};
struct look look_of(const struct style *s, struct area outer, const float border[4], const float padding[4]);
void fit_radii(float radii[8], struct area area);  // makes them smaller if they don't fit next to each other
struct area box_by_word(const struct look *look, word box, float radii[8]);  // W_border_box and the like
struct mask mask_by_pictures(const struct node *n, const struct look *look, struct dots at);  // what a "mask" leaves of a box

// filters.c
struct sight { float w, h; };                                // how big a drawing is, in its own numbers. Sizes in % go by that
struct mask mask_of_layer(const struct layer *l, int by_light);  // how much of each dot is there, or how bright it is
void filter_layer(struct layer *l, const struct filter *filters, int count, const struct node *n, struct area box, struct sight in, struct matrix m);
                                                // the box is around what's in the layer, in its own numbers, and the matrix leads to the window
uint64_t filters_what(const struct filter *filters, int count);  // for the notes in draw.h
float filters_need(const struct style *s, const struct node *n, struct area box, struct sight in, struct matrix m);  // from how far away dots come
struct edges filters_reach(const struct style *s, const struct node *n, struct area box, struct sight in, struct matrix m, struct edges ink);

// cut.c, for "clip-path"
word cut_box(struct tokens t);                               // the box that it goes by
void svg_path(struct shape *s, const char *text, size_t length);  // in svg.c
float svg_amount(const struct node *n, word name, float whole, float usual);
int svg_numbers(const struct node *n, word name, float *to, int most);  // returns how many there are. The others stay as they are
struct node *svg_linked(const struct node *n, const char *link, size_t length);  // what "url(#name)" or "#name" stands for, or NULL
int svg_cut(const struct node *n, const char *link, size_t length, word name, struct area area, struct mask *mask);  // by a W_clippath or a W_mask. 0 if there's none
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
void paint_text(const struct box *b, const struct piece *p, struct move move, float shift, float limit);  // letters behind the limit are left out
int piece_fits(const struct box *b, const struct line *line, uint32_t piece, float limit);
float ellipsis_width(const struct box *b);
void paint_ellipsis(const struct box *b, const struct line *line, struct move move, float limit);
void paint_marker(const struct box *b, struct move move);
void paint_mark(const struct marker *m, const struct style *s, float x, float y, float size);  // a small sign, like the dot of a list
float paint_letters(const struct style *s, const char *text, size_t length, float x, float base, uint32_t color);  // returns how wide they are
extern uint32_t paint_text_as;                  // a color for all text, or 0

// select.c: text that's selected, for copying it. All places are in the window
int select_start(struct node *on, float x, float y);   // this part of the page is there. Returns 0 if moving the mouse doesn't change what's marked
void select_go_on(struct node *on, float x, float y);
void select_all(void);
void select_nothing(void);
size_t select_copy(char *to, size_t room);      // with a 0 at its end. Returns how long it is
int select_in(const struct box *b, uint32_t start, uint32_t length, uint32_t *from, uint32_t *to);  // which letters between these two
                                                // are selected, counted in the text of the box. 0 if there are none

// svg.c
void paint_svg(const struct node *svg, struct area area, float w, float h);  // it's w x h big, and gets as big as the area
struct node *svg_find(const struct node *svg, struct area area, float w, float h);  // which part of it is at the dot that the layer has, or NULL
int svg_measure(const struct node *n, struct area *own, struct matrix *out);  // how big a part of it is in its own numbers, and the way from these to
                                                // the page. Returns 0 if it can't be seen
float svg_length(const struct node *n, float at, struct point *point);  // how long a line is, and where it is after that much of it

// fields.c
int paint_frame(const struct box *b, struct area area);  // the box of a field that looks like in other browsers. Returns 0 if it doesn't
void paint_field(const struct box *b, struct area content);

// typing.c. All places are in the window.
void paint_typed(const struct box *b, struct area content);
const char *field_text(struct node *n, size_t *length);  // what's in it now
struct edit *field_edit(struct node *n);        // the same, for changing it
size_t field_letter(struct node *n, float x, float y);  // the one in its text that's closest to this place
void field_to_row(struct node *n, uint32_t key);  // moves the cursor to another line, or to the start or the end of this one
void field_follow(struct node *n);              // scrolls what's in it, so that the cursor can be seen
void field_measure(struct node *n);             // before it's scrolled

// lists.c: what opens when someone clicks on a <select>
void list_open(struct node *select);
void paint_open_list(void);                     // after the rest of the page
int list_key(uint32_t key);                     // these return what has to be done, see page.h
int list_mouse(uint32_t kind, float x, float y);  // or 0 if the mouse isn't on it
int list_look_for(struct node *select, uint32_t key);  // chooses something without opening it, by its first letters or with the arrow keys
