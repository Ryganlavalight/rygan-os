// Where everything on the page goes. Every part gets a box. What's in lines of text is cut into pieces.
#pragma once
#include "page.h"

struct strut { float most, least; };  // margins that touch each other: the biggest one counts, and the most negative one

struct piece {                   // what's on a line: some letters, a whole box, or as much of an inline box as fits on it
    struct box *box;
    float x, y, w, h;            // in the box that has the lines
    uint32_t start, length;      // of the letters, in the text of these lines
    float stretch;               // how much wider its blanks are, so that the line gets full
    float hangs;                 // how much of its end is only blanks that the line has no room for
    uint8_t starts, ends;        // whether the inline box does that here. Only then it has a left and a right side
    uint8_t hyphen;              // the word goes on in the next line
    uint8_t group;               // while the line is made
};
struct line {
    float y, h, base, right;     // base: where its letters stand, from its top
    uint32_t first, count;       // its pieces
    int column;
};
struct bit;                      // of a line, before it's known where the lines end. See lines.c
struct lines {
    struct lines *next;          // of all on the page
    char *text;                  // all letters in it, the way they're shown
    size_t length, room;
    struct bit *bits;
    size_t bit_count, bit_room;
    struct line *items;
    size_t count, item_room;
    struct piece *pieces;
    size_t piece_count, piece_room;
    float least, most;           // how wide it has to be, and how wide it would be without breaking a line
    int is_empty, is_moved;      // the pieces are where `position: relative` moves them
};

struct marker {                  // in front of the items of a list
    enum { DISC, CIRCLE, SQUARE, CLOSED, OPENED, MARK_TEXT, MARK_IMAGE } kind;
    const struct style *style;
    const char *text;
    size_t length;
    struct file *image;
    float w, h;
    float side;                  // how far a float pushes it away
};

struct edge { float w; word style; uint32_t color; int order; };   // a border that two cells share. Whose it is: first come the cells
struct cell { struct box *box; int row, column, rows, columns; };
struct table_row { struct box *box, *group; float y, h, base, down; int is_fixed; };  // base: where the letters of its cells stand
struct column { struct box *box, *group; float x, w, least, most, part, sides; int is_fixed, is_set; };  // part: like 0.2 for 20% of the table, `sides` comes on top of it
struct table {
    struct cell *cells;
    struct table_row *rows;
    struct column *columns;
    int cell_count, row_count, column_count, is_measured;
    float top, h;                // the part without its captions
    struct edge *beside, *above; // only if they share their borders: (columns + 1) for each row, and (rows + 1) times all columns
};

enum { FLOW_BOX, INLINE_BOX, TEXT_BOX, BREAK_BOX, CHANCE_BOX, REPLACED_BOX, FLEX_BOX, GRID_BOX, TABLE_BOX,
       ROWS_BOX, ROW_BOX, CELL_BOX, CAPTION_BOX, COLUMNS_BOX, COLUMN_BOX };  // the last six are parts of a table
struct box {
    struct box *parent, *first, *last, *before, *next;
    struct node *node;           // NULL if it's only there because the others need it
    const struct style *style;
    uint8_t kind;
    uint8_t has_lines;           // there's text or the like in it, and no blocks
    uint8_t on_line;             // it's in a line itself
    uint8_t part;                // of a node: 0 for the node itself, 1 for ::before, 2 for ::after, 3 for a marker
    uint8_t cut_left, cut_right; // an inline box with a block in the middle gets a box for each part around that
    struct box *goes_on;         // and this is the next one
    struct box *within;          // of the parts after the first one: that one. Of a block in the middle: the innermost inline box that it's in
    uint8_t stays_whole;         // an inline box that isn't cut like that, because something is done to all of it at once
    uint8_t has_out;             // there's something in it that has a place of its own
    uint8_t own_flow;            // floats and margins in it have nothing to do with those outside
    uint8_t goes_across;         // all columns of the box around
    uint8_t centers;             // like in a button, what's in it is in the middle
    uint8_t is_anonymous;
    uint8_t is_placed;           // of an inline box: x, y, w and h are around all pieces of it
    uint8_t is_missing;          // the symbol for a picture that isn't there
    float x, y, w, h;            // with its border, in the closest box around it that isn't an inline one, before it's moved
    float margin[4], border[4], padding[4];
    float move_x, move_y;        // position: relative
    float page_x, page_y;        // where it is on the page, or on the screen if it's fixed there
    float base, last_base;       // where the letters of its first and last line stand, or NOTHING
    struct strut under;          // the margin below it, with those in it that touch it
    float natural_w, natural_h;  // the size of what's in it, if that has one, like a field. NOTHING if not
    float given;                 // how high the box around it makes it, if that's known before anything is in it, or 0
    float measured_given, measured_high;  // what `least` and `most` go by, if they go by a height
    float ratio;                 // width by height, or 0
    const char *text;            // of a TEXT_BOX
    size_t length;
    struct lines *lines;
    struct marker *marker;
    struct box *legend;          // of a fieldset. It's not in the list of boxes
    union {
        struct { int rule_count, clamped; };  // how many lines there are between its columns, and how many lines of text are shown if there's a limit
        struct { uint32_t first_piece, last_piece; };  // of an inline box
    };
    struct stretch { float x, y, h; } *parts;  // only if it goes over several columns: where, from its own place. h above is the first one's
    int part_count;
    struct stretch *rules;       // the lines between its columns. If h is negative, they go to the bottom
    struct file *image;          // in a REPLACED_BOX
    struct table *table;         // table.c
    struct item *items;          // flex.c
    int item_count;
    struct grid *grid;           // grid.c
    float least, most;           // how wide it has to be at least, and how wide it would like to be. NOTHING if that's not known yet
    float down;                  // how far what's in a cell or a button was moved down, or where the border of a fieldset begins
    struct { float w, h, around_w, around_h, inside; int is_set, h_counts; } known;  // what it was laid out for, because that can come again
    struct { float w, around_w, around_h, h, inside, base, last_base; int is_set; } natural;  // and how high it is when nobody decides that
    struct { float w, around_w, around_h, inside; int is_set; } content;  // the same if it doesn't say itself how high it is
    float reach_right, reach_bottom;  // of everything in it, for scrolling
    // The rest is for paint.c.
    struct edges { float left, top, right, bottom; } ink;  // around everything in it, for leaving out what can't be seen
    struct box *frame;           // the closest one around it that cuts off, scrolls or moves what's in it
    struct box *over, *last_over, *next_over;  // what's painted after the rest of it, because it's above that (or before it, if it's below)
    uint32_t number;             // of a box with lines: its place in page_texts
    uint8_t is_over;             // it's in such a list itself
    uint8_t has_blends;          // something in it changes with what's behind it, but only with what's in this box, too
    uint8_t has_glass;           // the same for glass inside of glass: what shines through this box doesn't shine through that one again
    uint8_t is_pinned;           // it stays where it is when the page scrolls
};

// box.c
struct box *boxes_make(struct node *root);            // for everything in it. The old ones are gone
int is_loose(const struct box *b);                    // it floats or has its own place, so it doesn't stand between the others
extern uint32_t letter_upper(uint32_t character);

// layout.c
extern struct box *page_box;                          // of the whole page
void layout_page(void);                               // boxes, places and all
void layout_forget(void);
void layout(struct box *b, float w, float h, int h_counts, float around_w, float around_h);  // the inside of a box that's this wide.
                                                      // h is NOTHING if what's in it decides that. h_counts: "50%" can go by it
float natural_height(struct box *b, float w, float around_w, float around_h);  // without giving everything in it a place
int is_scroller(const struct box *box);                  // someone can scroll in it. What scrolls() says is also true for what's only cut off
int only_sizes(void);                                 // whether that's going on now. If so, whoever asks can leave out the rest
void set_sides(struct box *b, float around);          // margins, borders and paddings
float across(const struct box *b);                    // left and right border and padding
float upright(const struct box *b);                   // top and bottom
int holds_away(const struct style *s);                // whether everything in a box like that goes by it, even without a position
int box_is_above(const struct box *b);                // whether it's a dialog or the like, which goes by the window and lies above everything else
void scroll_room(const struct box *b, float *right, float *down);  // how far it can be scrolled
int is_by_content(struct length l);
word align_in(const struct box *grid, const struct box *item, int is_down);
struct area grid_field(const struct box *grid, const struct box *b);  // what a box with its own place in there goes by
float set_high_around(float h);                       // for measuring widths: how high the inside of the box around is, or NOTHING. Returns what it was
float own_height(struct box *b, float around_h);      // if that's known before anything is in it
float keep_shape(struct box *b, int is_height, float size, float around_w, float around_h);  // what limits one side of it also limits the other one
float content_height(struct box *b, float w, float around_w, float around_h);  // what natural_height() would be if it didn't say anything about that
float inside_width(struct box *b, int most);          // with its border: how wide what's in it has to be, or would like to be
float content_width(struct box *b, int most);         // the same, if it doesn't say itself how wide it is
float fitting_width(struct box *b, float room);       // as wide as what's in it, but not wider than the room
float chosen_width(struct box *b, struct length length, float around);   // with its border, or NOTHING if the length doesn't say
float chosen_height(struct box *b, struct length length, float around);
float limited_width(struct box *b, float w, float around);     // by min-width and max-width
float limited_height(struct box *b, float h, float around);
float loose_width(struct box *b, float around_w, float around_h);  // of floats, boxes in lines and the like
void lay_loose(struct box *b, float around_w, float around_h);
void replaced_size(struct box *b, float around_w, float around_h, float *w, float *h);
float ratio_of(const struct box *b);                  // width by height, or 0
float width_by_ratio(const struct box *b, float h);   // with its border
float height_by_ratio(const struct box *b, float w);
float snap(float size);                               // browsers count in 64ths of a dot
void push_down(struct box *b, float by);              // moves everything in it, for cells and buttons
int is_out(const struct box *b);                      // absolute or fixed
const struct box *lines_around(const struct box *b);  // of a text or an inline box: the box with the lines that it's in
int cuts_off(const struct box *b, int is_down);
int scrolls(const struct box *b);                     // or cuts off what's outside

// Floats, and what goes around them.
struct flow { size_t first, count; float last_top; };
void flow_room(const struct flow *f, float y, float high, float *left, float *right);  // what floats leave free there
float flow_next(const struct flow *f, float y);       // where the next one ends, or NOTHING
float flow_bottom(const struct flow *f, word sides);  // of all on the left, on the right or both. NOTHING without any
void place_float(struct box *b, struct flow *f, float x, float y, float w, float around_h, float least_y);  // the box around it is at x, y

// lines.c
float layout_lines(struct box *b, struct flow *f, float x, float y, float w, float around_h);  // returns how high they are
void measure_lines(struct box *b);                    // least and most
int has_no_lines(struct box *b);                      // there's nothing in it that would make a line
void lines_forget(void);
struct letter { const struct font *font; int glyph; float size, advance, shift; };  // it's drawn that much further to the right
struct letter letter_of(const struct style *s, uint32_t character);
struct letters {                                      // for going through a text
    const char *at, *end;
    const struct style *style;
    float x, wide, stretch;                           // where the letter is, how far the next one is away, and how much wider blanks are
    struct letter now;                                // its glyph is -1 if the letter before has it, too
    int glyph, joined;                                // the last real one, and how many letters are still in it
    uint32_t character;
};
int next_letter(struct letters *l);                   // returns 0 at the end
float text_width(const struct style *s, const char *text, size_t length);

// The other ways to put boxes next to each other. They return how high what's in the box is.
float layout_flex(struct box *b, float w, float h, float part_h, float least_h, float most_h);  // part_h: what "50%" goes by
float flex_width(struct box *b, int most);
float gap_of(struct length gap, float whole);
float share(word way, float free, int count, float *between);
float layout_grid(struct box *b, float w, float h, float least_h);
float grid_width(struct box *b, int most);
int is_safe(const struct box *around, const struct box *item, int is_down);  // it never stands over the start
float layout_table(struct box *b, float w, float h, float least);
float table_width(struct box *b, int most);          // 2: as wide as it can get
float table_corner(const struct table *t, int row, int column, const struct edge *own);  // of its shared borders: how far this one goes into it
void table_start(struct box *b);                      // which cell is where, and which borders they share
float cut_into_columns(struct box *b, float inside, int count, float wide, float gap, float most_h);
