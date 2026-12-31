// A page as a tree: every tag is a part that can have more parts in it.
#pragma once
#include "base.h"

struct attribute {
    word name;
    int is_own;                  // the value has its own memory, because a script wrote it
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
    int is_new;                  // it isn't what the page says any more
    int was_wrong;               // when it got its style
};
enum { DOCUMENT, ELEMENT, TEXT, REMARK, DOCTYPE, FRAGMENT };
enum { HTML, SVG, MATH, OTHER };  // the languages that a part can be in
struct node {
    struct node *parent, *first, *last, *before, *after;
    uint8_t kind, space;
    uint8_t stale;               // needs new styles, see change_looks()
    word name;                   // of an element
    word id;
    word *classes;
    struct attribute *attributes;
    uint16_t class_count, attribute_count;
    uint16_t class_room, attribute_room;  // how many fit into these lists if they have their own memory, or 0 if not
    uint32_t state;              // see below
    uint16_t asked;              // what rules go by here, see below
    char *text;                  // of a text
    size_t length, room;         // room is 0 if it doesn't have its own memory, like all that came with the page
    struct style *style, *before_style, *after_style, *marker_style, *letter_style;
    struct style *placeholder_style;  // or of what's behind a dialog
    const struct body *hints, *own_style;  // styles from attributes like width, and from the attribute style
    struct box *box;             // the first one that shows it
    struct file *file;           // the picture that it shows
    float scroll_x, scroll_y;    // how far its content was moved
    float room_w, room_h;        // for @container: the size that it's asked about, plus 1. 0 as long as nobody knows that
    union {
        struct edit *edit;       // what's in a field, once someone has been there. Until then, that's what the page says
        struct scope *rules;     // of an inside, see slots.c. NULL as long as nobody has looked for them
    };
    struct node *slot;           // the one that shows it, if the part around it has an inside of its own
    struct node *form;           // the one that was open when this field came. In tables, it isn't always around it
    struct chunk *chunk;         // the memory that it's in, or NULL if that's the page's own, or see IS_OWN
    struct chunk *looks;         // the one for hints and own_style, once a script has changed them. NULL if they're where the part is
    void *object;                // what scripts see of it, or NULL as long as none did, see objects.c
};
// Three attributes stay inside of the browser: MOVED is what a part's animations lead to, STATES what it says about itself, for
// :state(), and SPACE the namespace of a part in an unknown language. The attributes of pages always have small letters.
static inline int is_hidden_attribute(word name) { return name == W_MOVED || name == W_STATES || name == W_SPACE; }
enum { HOVERED = 1, CHECKED = 2, VISITED = 4, FOCUSED = 8,  // it gets the keys
       FOCUS_SEEN = 16,          // and has a line around it that shows that
       FOCUS_IN = 32,            // it, or something in it
       // The page has rules for some of these, so its style is another one when they change:
       HOVER_MATTERS = 64, FOCUS_MATTERS = 128, FOCUS_IN_MATTERS = 256, TEXT_MATTERS = 512,  // whether a field is empty
       ALL_MATTER = HOVER_MATTERS | FOCUS_MATTERS | FOCUS_IN_MATTERS | TEXT_MATTERS,
       IS_EMPTY = 1024,          // the field was, when it got its style
       IS_OWN = 2048,            // it has its own memory, because a script made it
       IS_DEAD = 4096,           // nobody needs it any more, and it goes with the next nodes_clean()
       HAS_RUN = 8192,           // a script does that only once
       IS_COPY = 16384,          // of something in a drawing, see svg_copy(). Scripts don't see it
       TOUCHED = 32768,          // someone or a script has checked or chosen it, so what the page says doesn't count any more
       NOT_ASYNC = 65536,        // a script that wants to run after those that came before it
       OWN_LOOKS = 131072,       // a script has changed the attributes that its look comes from
       HAS_FIELDS = 262144,      // some of them can point to this form, so its memory has to stay
       OWN_RULES = 524288,       // a script has changed the rules in its style sheet, so script_sheet() knows them
       IS_CUSTOM = 1048576,      // it's one of those that the page has made itself, like <my-menu>, see js/watch.js
       LOADS = 2097152,          // scripts get to know when its file is here, see loads.c
       IS_ABOVE = 4194304,       // the whole page, like a dialog
       IS_SHADOW = 8388608,      // it's the inside of the part around it, see slots.c
       TAKES_KEYS = 16777216,    // and if someone clicks there, its first field gets the keys
       IS_CLOSED = 33554432,     // and the scripts of the page don't get to see it
       FROM_PAGE_ITSELF = 67108864,  // and it was written into the page, in a <template>
       HAS_SHEETS = 134217728,   // scripts gave it style sheets that don't belong to any part. It's an inside, or the document
       IS_MIXED = HAS_SHEETS,    // for a check box: neither on nor off
       IS_FIELD = 268435456,     // it's an element that the page has made itself, and wants to be a field of a form
       IS_NOTED = 536870912,     // it's on one of the lists in slots.c
       IS_WRONG = 1073741824 };  // a script says that what's in this field isn't right
#define WAS_USED (1u << 31)      // someone has changed this field, or tried to send it
// What's stale: the style of the part itself, those of everything in it, too, only something in it, or what :has() has said about it.
enum { ITS_STYLE = 1, ALL_STYLES = 2, STYLES_IN_IT = 4, ASKS_AGAIN = 8 };
// What happens around a part that other parts look different after it. The first four are about what comes and goes in it:
enum { BEFORE_MATTERS = 1, AFTER_MATTERS = 2,  // a part in it goes by what's before it, or after it
       ENDS_MATTER = 4,          // or by whether it's the first or the last one
       EMPTY_MATTERS = 8,        // whether it's empty
       NEXT_MATTERS = 16,        // a part in it has a rule with :has(+ ...), so everything after it counts
       PASSES_MORE = 32,         // a part in it took something over that usually isn't passed on
       HAS_MATTERS = 64 };       // it has a rule with :has()

// Pages that are OLD count on what browsers did before 2000. With those that are HALF_OLD, that's only how high a line is.
enum { MODERN, HALF_OLD, OLD };

struct page {
    struct node *root;           // the document
    struct node *html, *body;
    int age;                     // MODERN, HALF_OLD or OLD
    const char *base;            // the address that its links go by, if that's not its own, or NULL
};

void page_find_parts(struct page *page);  // <html> and <body>, after something in there has changed. Both can be NULL

// html.c. The text changes while it's read, and has to stay as long as the page does.
struct page html_read(char *text, size_t length, int scripts);
struct node *html_read_part(struct node *context, const char *text, size_t length, int insides, int age);  // returns a FRAGMENT. This text can go. With 1, parts in it can bring their insides

// The same step by step, because scripts run as soon as they're complete, and only see what's in front of them.
struct reader *html_start(struct node *root, char *text, size_t length, int scripts);  // the root is an empty DOCUMENT, or NULL for a new one
struct node *html_go_on(struct reader *r);           // reads up to the end of the next script, and returns that. NULL if there's no more
extern void (*html_came)(struct node *node);         // someone who wants to know about each new part of the page, or NULL
const struct page *html_page(struct reader *r);      // as far as it's there
void html_write(struct reader *r, const char *text, size_t length);  // what a script writes comes next
struct node *html_read_whole(const char *text, size_t length);  // another page, for a script that looks something up in there. Returns a DOCUMENT
struct input *html_stop(struct reader *r, struct input *stop);  // where the script writes: NULL before each one, and later what it was before
struct node *html_look_ahead(struct reader *r);      // the next <script> or <link> that isn't on the page yet, or NULL
char *html_clean(const uint8_t *data, size_t size, int encoding, size_t *length);  // any page as UTF-8, with room for a 0 at its end
char *html_from_xml(char *text, size_t *length);     // the same page, written in HTML

// encodings.c. How texts were written that aren't UTF-8.
enum { UTF8, UTF16, UTF16_BIG, NO_TEXT, OWN_SIGNS, WINDOWS };  // the first ones of all that it knows
int encoding_named(const char *name, size_t length);  // -1 if there's none with that name
const char *encoding_name(int encoding);
// What a file or its website says. If nobody says anything and it isn't UTF-8, it's the usual one, or a guess if that's -1.
int encoding_of(const uint8_t *data, size_t size, const char *type, int is_page, int usual);
int is_utf8(const uint8_t *data, size_t size);  // without a mistake
char *text_read(const uint8_t *data, size_t size, int encoding, size_t *length);  // as UTF-8, for free(), with a 0 at its end. NULL if there isn't enough memory
int is_whole_letter(const uint8_t *at, size_t left, size_t *length);  // the next one of a text in UTF-8: 1, or 0 if it makes no sense, or -1 if it isn't complete
int encoding_byte(int encoding, uint32_t letter);  // the sign for a letter, or -1 if there's none

// nodes.c
extern uint32_t page_version;    // another number whenever something in a tree has changed
struct node *node_new(int kind);                                             // for everything that's read
struct node *node_make(int kind);                                            // for scripts. It goes as soon as nobody needs it
void node_put(struct node *parent, struct node *before, struct node *node);  // `before` is NULL to put it at the end
void node_take_out(struct node *node);
struct node *node_next(const struct node *node, const struct node *top);     // in the order of the page, as long as it's in `top`
struct node *node_behind(const struct node *node, const struct node *top);   // the next one that isn't in this one
struct node *node_next_seen(const struct node *node, const struct node *top);  // like node_next(), without what scripts don't see: what's in a
                                                                             // <template>, and copies in drawings
struct node *node_first(const struct node *node);                            // the first one in it that they see
const char *node_value(const struct node *node, word name);                  // of an attribute, or NULL
int node_is_rtl(const struct node *node);  // whether it goes from right to left, as far as the page says it with `dir`
int node_has(const struct node *node, word name);
const struct attribute *node_attribute(const struct node *node, word name);  // the whole thing, or NULL
struct node *node_copy(const struct node *node, int is_deep);                // for scripts. If it's deep, with all that's in it
struct node *node_next_whole(const struct node *node, const struct node *top);  // also with the insides of parts, see slots.c
struct node *node_root(const struct node *node);                             // of the tree that scripts see: the document, an inside, ...
struct node *node_top(const struct node *node);                              // the same, but on through all insides
struct node *node_shadow(const struct node *node);                           // its own inside, or NULL
int node_contains(const struct node *around, const struct node *node);       // or whether it's the same one
struct node *node_by_id(const struct node *near, const char *id, size_t length);  // on the same page, or NULL
void node_set(struct node *node, word name, const char *value, size_t length);  // NULL takes the attribute away
void node_names(struct node *node);                                          // finds its id and its classes, once it's read
int node_is(const struct node *node, word name);                             // an HTML element with this name
size_t node_text(const struct node *node, char *to, size_t room);            // all texts in it, one after the other
size_t node_text_length(const struct node *node);
void node_write(struct node *node, const char *text, size_t length);         // a new text for a TEXT or a REMARK
typedef LIST(char) chars;
void node_html(const struct node *node, int only_inside, chars *to);       // writes it down as HTML
const char *node_proper_name(const struct node *in, word name);              // SVG has names with capitals, like viewBox
void node_drop(struct node *top);                                            // this tree isn't needed any more
void nodes_clean(void);                                                      // and now nobody looks at such trees any more
void nodes_forget(void);                                                     // the page is gone with all of them

// slots.c. How the page is shown: with the insides of parts, and with what belongs into the slots in there.
extern int page_insides;                                                     // how many there are
int is_slot(const struct node *node);
struct node *slot_of(const struct node *node);                               // where its host shows it, or NULL
struct node *shown_first(const struct node *node);
struct node *shown_after(const struct node *node);
struct node *shown_parent(const struct node *node);                          // NULL if nobody shows it
struct node *shown_next(const struct node *node, const struct node *top);
void slots_settle(struct node *shadow);                                      // finds out which slot shows what
void slots_open(struct node *host, struct node *shadow, uint32_t ways);      // this FRAGMENT is its inside now, with states like IS_CLOSED
int can_have_inside(const struct node *node);                                // only some kinds of parts can

// objects.c. Scripts hold on to parts of the page through their objects.
void object_joins(struct node *node);                                        // it has one, and is in another part now
void object_left(struct node *node, struct node *parent);                    // or not in that one any more

// forms.c
struct node *form_of(const struct node *field);                              // or NULL

// edit.c
size_t count_letters(const char *text, size_t length);
size_t edit_from(const struct edit *e), edit_to(const struct edit *e);       // where what's selected starts and ends
void edit_move(struct edit *e, size_t to, int selects);                      // moves the cursor. 1 selects everything on the way
void edit_put(struct edit *e, const char *text, size_t length);              // in the place of what's selected
int edit_key(struct edit *e, uint32_t key);                                  // returns 0 if this key doesn't do anything here

// fields.c
int field_is(const struct node *n);                                          // whether it's a part of a form that can be turned off
int field_is_off(const struct node *n);
int field_has_text(const struct node *n);                                     // that someone can type
int field_is_needed(const struct node *n);
int field_is_checked(const struct node *n);                                   // whether it can be wrong at all
int field_is_wrong(struct node *n);                                          // what's in it isn't allowed, or in one of the fields of a form
int field_is_empty(struct node *n);                                          // or nothing is chosen
void field_reset(struct node *n);                                            // what's in it is what the page says again
void field_write(struct node *n, const char *text, size_t length);           // a script puts this in it
void field_forget(struct node *n);                                           // nobody has typed in it, so it's what the page says

// uploads.c
struct upload {                  // a file that someone has chosen for a field
    const struct node *field;
    int number;                  // no other one has it
    char *name;
    uint8_t *bytes;
    size_t size, room;
    int uses;                    // by the field and by scripts
};
void upload_add(struct node *field, const char *name, uint8_t *bytes, size_t size, size_t room);  // takes the bytes over, from heap_take(room)
void uploads_drop(const struct node *field);  // it has none any more
void uploads_forget(void);       // the page is gone
const struct upload *upload_of(const struct node *field, int place);  // the first one is number 0. NULL after the last one
const char *upload_type(const char *name);  // what others call this kind of file, like "text/plain", or nothing
void field_turns(struct node *n, int before);                                 // its type has changed, and that was its kind before
void field_joins(struct node *n);                                             // one that's on has come, so others that belong to it go off
void field_check(struct node *n, int is_on);                                 // or chooses an option. Others that belong to it can go off then
void option_joins(struct node *option);
struct node *select_of(const struct node *option);                            // the list that it's in, or NULL
void choice_settle(struct node *select);                                     // for lists where only one can be on, after they've changed
