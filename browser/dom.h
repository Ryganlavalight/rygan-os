// A page as a tree: every tag is a part that can have more parts in it.
#pragma once
#include "base.h"

struct attribute {
    word name;
    const char *value;           // with a 0 at its end
    size_t length;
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
    uint8_t state;               // see below
    char *text;                  // of a text
    size_t length, room;
    struct style *style, *before_style, *after_style, *marker_style, *placeholder_style, *letter_style;
    const struct body *hints, *own_style;  // styles from attributes like width, and from the attribute style
    struct box *box;             // the first one that shows it
    struct file *file;           // the picture that it shows
    float scroll_x, scroll_y;    // how far its content was moved
};
enum { HOVERED = 1, CHECKED = 2, OPEN = 4, HOVER_MATTERS = 8, FOCUSED = 16, VISITED = 32 };

struct page {
    struct node *root;           // the document
    struct node *html, *body;
    int quirks;                  // it's written for browsers from before 2000
    const char *base;            // the address that its links go by, if that's not its own, or NULL
};

// html.c
struct page html_read(char *text, size_t length, int scripts);  // the text changes. It has to stay as long as the page does
struct node *html_read_part(struct node *context, char *text, size_t length, int scripts, int quirks);  // returns a FRAGMENT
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
