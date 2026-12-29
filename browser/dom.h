// A page as a tree: every tag is a part that can have more parts in it.
#pragma once
#include "base.h"

struct attribute {
    word name;
    const char *value;           // with a 0 at its end
    size_t length;
};
struct edit {                    // text that someone can change: in a field, or the address at the top of the window
    char *text;                  // with a 0 at its end
    size_t length, room;
    size_t cursor, mark;         // what's between them is selected
    size_t most;                 // how many characters can be in it, or 0 if it doesn't matter
    float goal;                  // how far right the cursor wants to be when it goes up or down, or 0 if that's where it is
    int has_lines;               // it can have more than one
    int is_secret;               // nobody can copy it
    int is_fixed;                // it never gets more room
};
enum { DOCUMENT, ELEMENT, TEXT, REMARK, DOCTYPE, FRAGMENT };
enum { HTML, SVG, MATH };        // the languages that a part can be in
struct node {
    struct node *parent, *first, *last, *before, *after;
    uint8_t kind, space;
    word name;                   // of an element
    word id;
    word *classes;
    struct attribute *attributes;
    uint16_t class_count, attribute_count;
    uint16_t state;              // see below
    char *text;                  // of a text
    size_t length, room;
    struct style *style, *before_style, *after_style, *marker_style, *placeholder_style, *letter_style;
    const struct body *hints, *own_style;  // styles from attributes like width, and from the attribute style
    struct box *box;             // the first one that shows it
    struct file *file;           // the picture that it shows
    float scroll_x, scroll_y;    // how far its content was moved
    struct edit *edit;           // what's in a field, once someone has been there. Until then, that's what the page says
    struct node *form;           // the one that was open when this field came. In tables, it isn't always around it
};
enum { HOVERED = 1, CHECKED = 2, VISITED = 4, FOCUSED = 8,  // it gets the keys
       FOCUS_SEEN = 16,          // and has a line around it that shows that
       FOCUS_IN = 32,            // it, or something in it
       // The page has rules for some of these, so its style is another one when they change:
       HOVER_MATTERS = 64, FOCUS_MATTERS = 128, FOCUS_IN_MATTERS = 256, TEXT_MATTERS = 512,  // whether a field is empty
       ALL_MATTER = HOVER_MATTERS | FOCUS_MATTERS | FOCUS_IN_MATTERS | TEXT_MATTERS,
       IS_EMPTY = 1024 };        // the field was, when it got its style

// Pages that are OLD count on what browsers did before 2000. With those that are HALF_OLD, that's only how high a line is.
enum { MODERN, HALF_OLD, OLD };

struct page {
    struct node *root;           // the document
    struct node *html, *body;
    int age;                     // MODERN, HALF_OLD or OLD
    const char *base;            // the address that its links go by, if that's not its own, or NULL
};

// html.c
struct page html_read(char *text, size_t length, int scripts);  // the text changes. It has to stay as long as the page does
struct node *html_read_part(struct node *context, char *text, size_t length, int scripts, int age);  // returns a FRAGMENT
char *html_clean(const uint8_t *data, size_t size, size_t *length);  // any page as UTF-8, with room for a 0 at its end

struct node *node_new(int kind);
void node_put(struct node *parent, struct node *before, struct node *node);  // `before` is NULL to put it at the end
void node_take_out(struct node *node);
struct node *node_next(const struct node *node, const struct node *top);     // in the order of the page, as long as it's in `top`
const char *node_value(const struct node *node, word name);                  // of an attribute, or NULL
int node_has(const struct node *node, word name);
struct node *node_copy(const struct node *node);                             // with all that's in it
struct node *node_by_id(const struct node *near, const char *id, size_t length);  // on the same page, or NULL
void node_set(struct node *node, word name, const char *value, size_t length);  // NULL takes the attribute away
int node_is(const struct node *node, word name);                             // an HTML element with this name
size_t node_text(const struct node *node, char *to, size_t room);            // all texts in it, one after the other

// edit.c
size_t count_letters(const char *text, size_t length);
size_t edit_from(const struct edit *e), edit_to(const struct edit *e);       // where what's selected starts and ends
void edit_move(struct edit *e, size_t to, int selects);                      // moves the cursor. 1 selects everything on the way
void edit_put(struct edit *e, const char *text, size_t length);              // in the place of what's selected
int edit_key(struct edit *e, uint32_t key);                                  // returns 0 if this key doesn't do anything here

// fields.c
int field_is(const struct node *n);                                          // whether it's a part of a form that can be turned off
int field_is_off(const struct node *n);
int field_is_empty(struct node *n);                                          // or nothing is chosen
void field_reset(struct node *n);                                            // what's in it is what the page says again
