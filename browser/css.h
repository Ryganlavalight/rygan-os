// Style sheets: which rules there are, and which parts of the page they are for.
#pragma once
#include "dom.h"

// A piece of a style sheet. Values stay lists of these, because some only make sense once it's known what they're for.
#define NOT_WHOLE (~(word)0)
struct token {
    enum { END_TOKEN, NAME, FUNCTION, AT, HASH, STRING, ADDRESS, NUMBER, PERCENT, SIZED, MARK, OPEN_, CLOSE } kind : 8;
    uint8_t space;               // there's one in front of it
    word name;                   // in small letters. For SIZED it's the unit, for marks and brackets the character, and for numbers NOT_WHOLE if they have a dot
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
    enum { ANY_TAG, TAG, ID, CLASS, ATTRIBUTE, STATE, NTH, LIST_, HOST, SLOTTED, PART, ALWAYS, NEVER } kind : 8;
    uint8_t how;                 // for attributes: =, ~, |, ^, $ or *, or 0 if it only has to be there. For STATE, NTH and LIST_, see css_uses()
    uint8_t any_case;
    word name;                   // for lists: W_is, W_not or W_has. For HOST: W_host or W_host_context
    const char *value;
    size_t length;
    union {
        struct selector **list;
        const word *names;       // for ::part()
    };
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
    int across;                  // SLOTTED or PART if it's for something in another tree: a.x::part(b) means an a here, and a b in its inside
    int noted;                   // see css_uses()
    uint32_t around[4];          // names that must be on the way up, for a quick no
};

struct frames { word name; const struct body *last; struct frames *next; };      // an animation, and how it ends
struct custom { word name; struct tokens value; int stays; struct custom *next; };  // what @property says. If it stays, the parts inside don't get it
struct face {                    // and @font-face: a font of the page. Several of them can be one family
    struct face *next;
    word family;
    float weight[2];             // from, to
    int is_open;                 // nobody says how bold it is, so it's as bold as the file can be
    float wide[2];               // its letters: 100 is usual
    int is_any_width;            // the same for that
    int italic;
    struct tokens all, sources;  // everything that the page says about it, and where to get it, the best place first
    const uint32_t (*ranges)[2]; // the characters that it's for: from, to
    int range_count;             // 0 for all of them
    float scale, up, down, gap;  // how big it's drawn, and how high its lines are. NOTHING is what the font says
    int hides;                   // its letters stay away until it's here
};

struct screen { float wide, high; int dark, no_scripts; };  // the window that the page gets
extern struct screen screen;

// A style sheet is only read once for a screen. Its rules stay as long as a scope has them: that's all rules that count in one place.
struct sheet *css_sheet(const char *text, size_t length, const char *base, int stays);  // links go by the base. If the text doesn't stay, it's copied
struct scope *css_scope_of(struct sheet *const *sheets, int count);  // with one user more
void css_scope_leave(struct scope *scope);                   // one less. NULL is fine, too
void css_use(struct scope *browser, struct scope *page);     // from now on, and leaves those before
void css_aside(struct scope *drawing);                       // drawings only have their own. NULL brings those of the page back
void css_forget(void);                                       // the page is gone with all of them
size_t css_look_for_imports(const char *text, size_t length);  // returns how much is in front of the first one: names of layers, in their order
extern LIST(struct import { const struct token *address; struct tokens layer; int has_layer; }) css_imports;  // what it found, if it's for this screen
const struct body *css_body(const char *text, size_t length);  // of a style attribute
struct tokens css_tokens(const char *text, size_t length);
struct tokens css_split(struct tokens *rest, char mark);     // what's before the next one of these marks. It's not in brackets
void css_match(struct tokens *tokens);                       // counts what's in each bracket, for tokens in a new order
const struct frames *css_frames(const struct node *node, word name);  // that this part can use
const struct custom *css_custom(word name);
const struct face *const *css_faces(const struct scope *rules, int *count);  // all fonts in there, in their order. NULL is the page
int css_is_name(const char *text);                             // so it doesn't need quotes
float css_font_width(const struct token *t);                 // 75 for "condensed" or 75%, or NOTHING
word css_family(struct tokens name, int as_written);         // the name of a font, or 0 if it doesn't make sense. In small letters if that doesn't matter
int css_media(struct tokens query);                          // whether it's true for this screen
int css_supports(struct tokens condition);                   // or for this browser
struct selector **css_selectors(struct tokens tokens, int *count);  // NULL if they don't make sense

// The question of a @container: is a part around this one so wide?
struct asks {
    word name;                                               // which one, or 0 for the closest
    struct tokens tokens;
    int is_wide, is_high;                                    // it's about its width, or its height
    const struct asks *around;                               // of the one around it. All of them have to be true
    const struct asks *other;                                // or this one instead
};
struct room { float wide, high, font_size; const struct style *style; };
int css_is_true(const struct asks *asks, const struct room *room);  // for a part with this size
int css_fits(const struct asks *asks, const struct node *node, word pseudo);  // in style.c: whether all of them are, for what's around this one
struct match { const struct body *body; uint64_t order; };  // below 1 << 61, it's one of the browser's own rules
size_t css_find(struct node *node, word pseudo, struct match **matches);  // all rules for it, from the weakest to the strongest
int css_matches(const struct selector *selector, struct node *node);
// Who can look different when a TAG, an ID, a CLASS, an ATTRIBUTE or a STATE like W_hover comes or goes, because some rule asks for
// it: the part itself, those in it, those beside it, or those around it that have a rule with :has(). For LIST_ and W_has, it's
// whether there's such a rule. SHOWN is for an attribute whose text is on the page.
enum { ITSELF = 1, INNER = 2, NEIGHBORS = 4, OUTER = 8, SHOWN = 16 };
int css_uses(int kind, word name);
void css_shows(word attribute);
extern word css_target;                    // the id that the page's address ends with, for :target
extern int css_asks_for_target;            // whether any rule does
extern struct node *css_scope, *css_host;  // what :scope and :host mean while a script looks for something
void css_start(int is_all);  // everything gets a new style now, or only some parts. Until the next time, the page stays the way it is
int css_ask_again(struct node *node);  // rules with :has() that were for this part, or not, after something in there has changed. Returns who looks different now
void css_enter(const struct node *node);  // the parts in this one come next, and css_find() needs to know what's around them
void css_leave(const struct node *node);
const char *css_address(const char *link, size_t *length);  // in page.c: the whole address of something that a style sheet needs
extern int css_links_stay;                // in page.c, too: 1 if they stay the way they are written
extern int page_age;                      // in style.c, too
extern float root_font_size;
int style_says(const struct style *style, struct tokens value);  // whether it has this name with this value, like --look: big
float css_dots(struct tokens length, const struct style *style);  // in value.c: how long that is, or NOTHING if it isn't a length
float css_number(struct tokens number, const struct style *style, int is_resolution);  // the same for 2, 16 / 9 or 2dppx
int css_can(struct tokens declaration);   // in style.c: whether the browser understands this
int css_is_value(struct tokens *value);    // whether it could be one. If it ends with "!important", that goes away, and it returns 2
