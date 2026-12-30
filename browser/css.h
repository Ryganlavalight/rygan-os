// Style sheets: which rules there are, and which parts of the page they are for.
#pragma once
#include "dom.h"

// A piece of a style sheet. Values stay lists of these, because some only make sense once it's known what they're for.
struct token {
    enum { END_TOKEN, NAME, FUNCTION, AT, HASH, STRING, ADDRESS, NUMBER, PERCENT, SIZED, MARK, OPEN_, CLOSE } kind : 8;
    uint8_t space;               // there's one in front of it
    word name;                   // in small letters. For SIZED it's the unit, and for marks and brackets the character
    union {
        float number;
        uint32_t length;         // of the text. For a function or a bracket: how many tokens until it closes
    };
    const char *text;
};
struct tokens { const struct token *at, *end; };
struct declaration {
    word property;
    uint8_t important, has_var;
    struct tokens value;
};
struct body { struct declaration *items; int count, important, custom; };  // how many are important, or have names like --color

struct test {                    // one thing that a selector asks for
    enum { ANY_TAG, TAG, ID, CLASS, ATTRIBUTE, STATE, NTH, LIST_, NEVER } kind : 8;
    uint8_t how;                 // for attributes: =, ~, |, ^, $ or *, or 0 if it only has to be there
    uint8_t any_case;
    word name;                   // for lists: W_is, W_not or W_has
    const char *value;
    size_t length;
    struct selector **list;
    int count, step, offset;     // for :nth-child(2n+1)
};
struct compound {                // like a.button:hover
    uint8_t joint;               // what's to the left of it: a space, >, + or ~
    int count;
    struct test *tests;
};
struct selector {
    struct compound *compounds;  // the last one comes first
    int count;
    uint32_t weight;             // which rule wins
    word pseudo;                 // for ::before and ::after
    uint32_t around[4];          // names that must be on the way up, for a quick no
};
struct rule {
    const struct selector *selector;
    const struct body *body;
    uint64_t order;              // where it comes from, its layer, its weight and its place, so that comparing this is enough
    struct rule *next;
};
enum { FROM_BROWSER, FROM_HINTS, FROM_PAGE };

struct frames { word name; const struct body *last; struct frames *next; };      // an animation, and how it ends
struct custom { word name; struct tokens value; struct custom *next; };          // what @property says
struct face { word family; int weight, italic; const char *address; size_t length; struct face *next; };  // a font to download

struct screen { float wide, high; int dark, no_scripts; };  // the window that the page gets
extern struct screen screen;

void css_start(void);            // forgets all rules
void css_aside(int is_drawing);  // drawings have rules of their own. 1 keeps those of the page, and 0 brings them back
void css_add(const char *text, size_t length, int origin);  // the text has to stay
void css_look_for_imports(const char *text, size_t length);
extern LIST(struct tokens) css_imports;                      // what it found: the addresses of those that are for this screen
const struct body *css_body(const char *text, size_t length);  // of a style attribute
struct tokens css_tokens(const char *text, size_t length);
struct tokens css_split(struct tokens *rest, char mark);     // what's before the next one of these marks. It's not in brackets
void css_match(struct tokens *tokens);                       // counts what's in each bracket, for tokens in a new order
const struct frames *css_frames(word name);
const struct custom *css_custom(word name);
extern struct face *css_faces;
int css_media(struct tokens query);                          // whether it's true for this screen
int css_supports(struct tokens condition);                   // or for this browser
struct selector **css_selectors(struct tokens tokens, int *count);  // NULL if they don't make sense

struct match { const struct rule *rule; };
size_t css_find(struct node *node, word pseudo, struct match **matches);  // all rules for it, from the weakest to the strongest
int css_matches(const struct selector *selector, struct node *node);
extern struct node *css_scope;             // what :scope means while a script looks for something
void css_enter(const struct node *node);  // the parts in this one come next, and css_find() needs to know what's around them
void css_leave(const struct node *node);
const char *css_address(const char *link, size_t *length);  // in page.c: the whole address of something that a style sheet needs
extern int css_links_stay;                // in page.c, too: 1 if they stay the way they are written
extern int page_age;                      // in style.c, too
int css_can(struct tokens declaration);   // in style.c: whether the browser understands this
