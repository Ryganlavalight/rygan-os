// How each part of the page looks, after all rules are applied.
#pragma once
#include "css.h"
#include "draw.h"

struct length {                  // like 10px, 50% or calc(100% - 10px)
    enum { FIXED, AUTO, NONE, MIN_CONTENT, MAX_CONTENT, FIT_CONTENT, STRETCH, SUM } kind;
    float px, part;              // a fixed size, and how much of the space around it: 0.5 is half of that, and NO_PART is 0%
    int no_gap;                  // always 0. A gap could have anything in it, and then two that are the same look different
    const struct sum *sum;
};
#define NO_PART 1e-30f             // 0% isn't the same as 0: it also needs to know the whole
float length_of(struct length length, float whole);  // NOTHING if it's not a size, or if it needs the whole and that's NOTHING
int length_has_part(struct length length);

enum { TOP, RIGHT, BOTTOM, LEFT };

struct gradient_stop { uint32_t color; struct length at; int has_place; };
struct gradient {
    int kind;                    // LINEAR, RADIAL or CONIC
    int repeats;
    float angle;                 // where it goes, or starts from. Up is 0
    int to_x, to_y;              // towards a side or a corner instead: -1, 0 or 1
    int circle;
    word reach;                  // how big a round one is, like W_farthest_corner, or 0 if it has a size
    struct length wide, high, x, y;
    const struct gradient_stop *stops;
    int count;
};
struct image {
    enum { NO_IMAGE, FROM_ADDRESS, FROM_GRADIENT } kind;
    const char *address;
    size_t length;
    const struct gradient *gradient;
    float sharp;                 // how many of its dots go next to each other into one of the window, or 0 for one
};
struct position { struct length x, y; };
struct picture_size { word fit; struct length wide, high; };  // W_cover, W_contain or 0
struct repeats { word x, y; };   // W_repeat, W_no_repeat, W_space or W_round
struct marks { const char *address[3]; size_t length[3]; };
struct layers {                  // pictures on top of each other. A list with less than those starts again
    const struct image *images;
    const struct position *positions;
    const struct picture_size *sizes;
    const struct repeats *repeats;
    const word *clips, *origins;
    const word *attachments;     // for a mask: how it counts, W_alpha, W_luminance or W_match_source
    const word *blends;          // for a mask: how it goes together with those below it, W_add and the like
    int image_count, position_count, size_count, repeat_count, clip_count, origin_count, attachment_count, blend_count;
};

struct shadow { float x, y, blur, spread; uint32_t color; int inside; const struct shadow *next; };
struct turn {                    // one step of a transform
    word kind;                   // W_translate, W_scale, W_rotate, W_skew or W_matrix
    struct length x, y;
    float a, b, c, d;
    int is_back;                 // it turns so far in space that its back side is in front
};
struct filter { word kind; float amount; const struct shadow *shadow; const char *address; size_t length; };  // the last two for W_url
enum { SAFE_CONTENT = 1, SAFE_ITEMS = 4, SAFE_SELF = 16 };  // the same twice as big is for the other direction
struct underline { word line, style; uint32_t color; float font_size; struct length size, offset; const struct fonts *fonts; const struct underline *next; };

struct track {                   // a column or a row of a grid
    struct length least, most;
    float share;                 // like 1fr, or 0
};
struct tracks {
    const struct track *items;
    int count, again_from, again_count;  // some are repeated as often as they fit
    int again_fit;                       // and the empty ones disappear
    const struct line_name { word name; int line; } *names;
    int name_count, subgrid;
};
struct areas { const word *names; int columns, rows; };
struct grid_line { int number, span; word name; };  // all of them are 0 for auto

struct motions {                 // changes or animations, and how many seconds they take. If there are less of these than names, they start over
    const word *names;
    const float *times, *delays, *counts;
    int name_count, time_count, delay_count, counts_count;
};
float motion_time(const float *list, int count, int i, float usual);

struct axis { uint32_t name; float value; };  // "wght" 500

struct ink { enum { NO_INK, INK, INK_CURRENT, INK_FROM } kind; uint32_t color; const char *address; size_t length; };  // for SVG
struct counts { word name; int number; };

// Some colors are the color of the text. That's only known in the end.
#define CURRENT 0x00000001

struct style {
    // What parts inside of it get, too.
    uint32_t color, text_fill;  // the letters can have another color than everything else
    uint32_t caret, accent;      // of the cursor in a field, and of what's on in one. The second is 0 if it's the usual one
    const struct fonts *fonts;
    const word *families;
    float font_size;
    int size_word, size_is_fixed;  // it was given as a word, like "small", or in dots. Letters that are all as wide are smaller if not
    float line_height;           // in dots, or NOTHING for the usual one of the font
    float line_factor;           // or as a part of the font size, or NOTHING
    float letter_spacing, word_spacing, tab_size;
    float spacing[2];            // between the cells of a table
    int balances;                // lines that are all about as long
    struct length indent;
    int weight, italic;
    float font_width;            // 100 is usual
    const struct axis *axes, *features;  // font-variation-settings and font-feature-settings
    int axis_count, feature_count;
    uint32_t joins, figures;     // font-variant-ligatures and font-variant-numeric: a bit for each word in font_variants[]
    word kerning;
    word text_align, text_align_last, text_transform, white_space, text_wrap, word_break, line_break, hyphens, overflow_wrap, skip_ink, visibility, cursor;
    word fake_weight, fake_style, fake_caps;  // font-synthesis: whether letters may be made bold, slanted or small if the font can't do that
    word direction, list_type, list_position, border_collapse, caption_side, empty_cells, pointer_events, small_caps, user_select;
    const char *list_mark;       // a text instead of a type
    size_t list_mark_length;
    struct image list_image;
    const struct token *quotes;
    int quote_count;
    const struct shadow *text_shadow;
    const struct underline *underlines;  // from all parts around it
    const struct variables *variables;
    int dark;                    // its form fields and so on are dark
    int orphans, widows;         // how many lines at least stay together where a column ends, and where the next one begins
    struct ink fill, stroke;
    const struct marks *marks;   // at the start, in the middle and at the end of the lines of a drawing, or NULL
    struct length stroke_width;
    float fill_opacity, stroke_opacity, miter;
    word fill_rule, clip_rule, line_cap, line_join, text_anchor, stroke_first;
    const float *dashes;
    int dash_count;
    float dash_start;
    char own[1];                 // from here on, it's only for the part itself

    word display, position, floats, clear, box_sizing, overflow_x, overflow_y, text_overflow, unicode_bidi;
    word flex_direction, flex_wrap, justify_content, align_items, align_self, align_content, justify_items, justify_self, auto_flow;
    int safe;                    // alignments that don't let anything stand over the start: a bit for each, see SAFE_CONTENT
    word table_layout, object_fit, appearance, break_inside, break_before, break_after, column_span, column_fill, isolation, column_rule_style, content_visibility, box_orient;
    int dense, is_flex_item;
    int by_text;                 // which of its colors were given as `currentcolor`, a bit for each one in own_colors[] (style.c)
    int no_bar[2];               // to the right, and down: the page doesn't want to show how far something was scrolled
    int was_inline;              // before it got a place of its own
    int own_look;                // the page says how a button or a field looks
    int contain;                 // what the property says: APART_WIDTH and so on
    int apart;                   // what comes out of that, and out of others that do the same
    word container_type;         // whether questions in @container can be about it: W_normal, W_inline_size or W_size
    const word *container_names; // with a 0 at the end, or NULL
    const word *will_change;     // the same
    struct length empty_width, empty_height;  // how big it is if what's in it doesn't count
    struct length perspective;
    word transform_style;        // W_flat or W_preserve_3d. shortcut: nothing is really in space here
    word backface_visibility;
    word mix_blend_mode;         // how its colors and those behind it become one
    const struct filter *backdrops;  // for what's behind it
    int backdrop_count;
    struct length width, height, min_width, min_height, max_width, max_height, basis;
    struct length margin[4], padding[4], inset[4];
    struct length scroll_margin[4], scroll_padding[4];  // how much room should be around something that the page jumps to
    float border[4];             // how wide
    word border_style[4];
    uint32_t border_color[4];
    struct length radius[8];     // for each corner how wide and how high, from the top left on clockwise
    float grow, shrink, opacity;
    int order, z, has_z, line_clamp, columns;
    float ratio;                 // width by height, or 0
    int ratio_auto;              // only if a picture doesn't have its own
    struct length row_gap, column_gap, column_width;
    float column_rule_width;
    uint32_t column_rule_color;
    uint32_t background_color;
    struct layers back;
    const struct layers *mask;   // NULL if there's none
    const struct shadow *shadow;
    const struct turn *turns;
    int turn_count;
    const struct turn *own_translate, *own_rotate, *own_scale;
    struct position turn_origin, object_position;
    word turn_box;               // what the first one and percentages in turns go by
    const struct filter *filters;
    int filter_count;
    struct tokens clip_path;
    const struct length *places;  // of a part of a drawing, if a rule says that: x, y, cx, cy, r, rx and ry. NONE means it doesn't
    struct length clip[4];
    int has_clip;
    float outline_width, outline_offset;
    word outline_style;
    uint32_t outline_color;
    struct length vertical;      // up or down from the line
    word vertical_align;         // or one of these
    word line, line_style;       // text-decoration. W_underline, W_overline, W_line_through or two of them
    int line_more;               // the other ones, as bits
    uint32_t line_color;
    struct length line_size, line_offset;
    struct tokens content;       // for ::before and ::after
    int has_content;             // 1, or -1 for "none"
    const struct counts *counter_reset, *counter_increment, *counter_set;
    int reset_count, increment_count, set_count;
    const struct tracks *grid_columns, *grid_rows, *auto_columns, *auto_rows;
    const struct areas *areas;
    struct grid_line column[2], row[2];
    uint32_t stop_color;
    float stop_opacity;
    struct motions change, act;
    int animation_stays;
};

// How far a part is kept apart from what's around it.
enum { APART_WIDTH = 1, APART_HEIGHT = 2,  // its size doesn't come from what's in it
       APART_PLACES = 4,                   // for what's in it, there's nothing around it
       APART_PAINT = 8,                    // and that can't be seen outside of it
       APART_NUMBERS = 16,                 // shortcut: nothing, until a page counts something in there
       HOLDS_AWAY = 32,                    // "absolute" and "fixed" go by it
       IS_WHOLE = 64,                      // it's painted as a whole
       OWN_FLOW = 128 };                   // floats and margins in it stay there
extern const struct contain { word name; int apart; } contain_ways[];  // what the property can say. The last one has no name

// A property that only needs a word, a size, a color or a number.
struct field {
    word name;
    uint16_t offset, size;       // where it is in a style
    enum { WORDS_ONLY, LENGTH_, COLOR_, NUMBER_, WIDTH_, PIXELS_ } kind : 8;
    int can;                     // for sizes
    const word *choices;
};
const struct field *style_field(word property);          // NULL for all others
const word *style_parts(word property);                  // of one that stands for several, like margin. NULL if it's only one
word style_name(word property);
int style_knows(word property);                          // whether it's one at all
const char *style_usual(word property);                  // what one always is that doesn't matter here, or NULL if it's none of these
extern const struct unused { const char *usual, *names; } style_unused[];  // all of those
void style_compare(const struct style *a, const struct style *b, word group, void (*tell)(word property));  // tells what could be different. 0 is all
int style_covers(word group, word property);             // whether one of them sets the other
struct looked { struct node *node; const struct style *style; };                          // what a part looked like before
extern void (*style_watcher)(const struct looked *seen, size_t count, int has_animations);  // gets to know that when it may have changed
void style_prepare(void);                                // so that all of these work, even if the page has no styles yet
struct tokens style_variable(const struct style *s, word name);  // like --color
int style_try(word property, struct tokens value, struct style *style);  // returns 0 if the value makes no sense
int style_with_font(struct tokens value, struct style *style);           // the same for one like "bold 12px Arial", with its letters
int length_parts(struct length length, float *px, float *part);  // for writing it down. Returns 0 if it isn't just a sum of both

float style_room(int is_high);  // how wide or high the part is that cqw and cqh go by, for the part that gets its style now
extern int style_asks_for_rooms;  // whether @container or something like cqw does
const void *style_keep(const void *data, size_t size);  // for what styles point to. What's the same is only kept once
static inline float outline_width_of(const struct style *s) { return s->outline_style == W_none ? 0 : s->outline_width; }
static inline uint32_t real_color(uint32_t color, const struct style *s) { return color == CURRENT ? s->color : color; }

const struct style *style_plain(const struct style *around);  // of something in there that no rule is for
struct scope *style_start(void);                         // the colors' names, and returns the browser's own rules
void style_page(struct page *page);                      // works out the style of everything
int style_rest(struct page *page);                       // only of what's stale. Returns whether anything looks different now
void style_drawing(struct node *svg);                    // of a file. It only goes by its own rules
struct style *style_anonymous(const struct style *around, word display);  // for boxes that aren't a part of the page
float line_height_of(const struct style *style);          // in dots
float usual_line_height(const struct style *style);       // if the page doesn't say how high
float letters_up(const struct style *style);
float letters_down(const struct style *style);
float letter_size(float size);                           // what letters with that size really get
float font_up(const struct font *font, float size);        // the same for a font
float font_down(const struct font *font, float size);
const struct style *style_hidden(struct node *node, word pseudo);  // even if it's in something hidden. Only scripts want to know that
void style_rescue(void);                                // after a page has failed
void styles_empty(void);
void style_forget(struct node *node);                   // it isn't on the page any more
void style_attributes_changed(struct node *node);       // so what they say about its look has to be read again
const struct node *picture_sizes(const struct node *n);  // in picture.c: the part of the page that says how big this picture is
struct scope *page_rules_in(struct node *top);           // in page.c
int style_differs(const struct style *a, const struct style *b);  // 0 if not, 1 if it only has other colors, 2 if its place changes
extern float root_font_size;

// faces.c: which font a letter gets.
struct wish {                    // what a style says about its letters
    const word *families;
    float wide;
    int weight, italic, no_fakes;  // the last one: a font that isn't bold (1) or slanted (2) stays that way
    float size;                  // in dots, if some font looks different when it's big. Otherwise 0
    const struct axis *axes, *features;  // its version, and which shapes of letters: all of the "font-variant" and "font-feature-settings"
    int axis_count, feature_count;
};
extern const struct font_variant { word name, property; uint32_t feature; int value; } font_variants[];  // until one without a name
#define NO_JOINS 0xaa  // the bits of all of them that start with "no"
struct sign { uint32_t letter; const struct font *font; int glyph; float advance, shift; };  // how a letter looks, how wide it is, and how far
                                 // from its left side it's drawn
enum { AS_EMOJI = 1 << 29, AS_TEXT = 1 << 30 };  // with a letter, to ask for that. Otherwise, it depends on the letter
struct fonts {                   // what that comes to
    const struct font *first;    // the first one that's here. It says how high lines are
    struct fonts *next;
    struct wish wish;
    struct choice *choices;
    int count;
    int is_wanted;               // something goes by it, so the first font has been ordered
    int is_measured;             // a length goes by it, like 2ex
    int no_joins, no_kerning;    // letters never become one, like "fi", and are never closer together, like "AV"
    struct sign signs[256];      // the last ones that someone asked for
};
extern int fonts_go_by_size;     // whether there's a font that looks different when it's big
const struct fonts *fonts_of(const struct wish *wish);  // the same ones for the same wish
const struct sign *font_sign(const struct fonts *fonts, uint32_t letter);    // until the next question
void fonts_use(const struct face *const *faces, int count);  // the page has these from now on, and those that scripts gave it
extern uint32_t fonts_news;      // changes when a font is ordered, arrives, or is a new one of the page
enum face_state { FACE_AWAY, FACE_COMES, FACE_HERE, FACE_LOST };
enum face_state face_state(const struct face *face, int is_needed);  // if it's needed, that orders it
const struct face *face_make(const char *text, size_t length);  // a font that a script brings, written like @font-face. NULL if that makes no sense
void face_use(const struct face *face, int is_used);  // whether the page has it
int face_is_known(const struct face *face);
void fonts_want(const struct fonts *fonts);       // they are needed, even without letters
int fonts_need(const struct fonts *fonts, const char *text, size_t length, const struct face **needed, int most);  // the page's own fonts for that text
void filters_forget(void);
void fonts_forget(void);

// value.c. All of these move `t` behind what they read, and return 0 if that's not there.
struct context { const struct style *style, *parent; int plain_numbers; };  // sizes can go by the font, and in SVG they have no unit
enum { CAN_AUTO = 1, CAN_NONE = 2, CAN_CONTENT = 4, CAN_NORMAL = 8, NOT_NEGATIVE = 16, ONLY_FIXED = 32 };
int read_length(struct tokens *t, const struct context *c, int can, struct length *length);
int read_px(struct tokens *t, const struct context *c, float *px);
int read_number(struct tokens *t, const struct context *c, float *number);
int read_angle(struct tokens *t, const struct context *c, float *angle);  // in radians
int read_time(struct tokens *t, const struct context *c, float *seconds);
int read_math(struct tokens *t, const struct context *c, float whole, float *number);  // also from calc() and the like. Returns 1 for a number, 2 for a part
                                                                                       // of `whole`, and 0 if it's something else. Angles are in degrees
struct tokens enter_function(struct tokens *t);       // what's in it. `t` goes on behind it
extern struct known_number { word name; float number; } known_numbers[4];  // for a moment, these names can be used like numbers
extern int known_count;
float brightness_of(uint32_t color);
int is_picture_type(const char *type, size_t length);  // like "image/png": whether RYGAN can show that
int read_image(struct tokens *t, const struct context *c, struct image *image);
int read_position(struct tokens *t, const struct context *c, struct position *position);
const struct token *cut_link(struct tokens t);  // in cut.c. The address, if it's a part of a drawing, or NULL
int cut_shape(struct tokens t, const struct context *c, struct area area, const float radii[8], struct shape *shape, enum filling *filling);  // 0 if it's none
int place_in_drawing(word property);  // which one of those a name stands for, or -1
int read_radii(struct tokens *t, const struct context *c, struct length radii[8]);  // "5px 10px / 20%"
int read_word(struct tokens *t, const word *choices, word *found);
int read_mark(struct tokens *t, char mark);

// colors.c
struct tint { int space; float p[3], alpha; int missing, is_old; };  // a color in numbers. is_old: it was said in one of the ways that always were there
struct mixing { int space, way; };                    // like "in oklch longer hue"
int read_color(struct tokens *t, const struct context *c, uint32_t *color);
int read_tint(struct tokens *t, const struct context *c, struct tint *tint);
int read_mixing(struct tokens *t, struct mixing *how);
struct mixing usual_mixing(int is_old);
struct tint mix_tints(struct tint a, struct tint b, float part, struct mixing how);
uint32_t color_of_tint(struct tint t);
void colors_start(void);
