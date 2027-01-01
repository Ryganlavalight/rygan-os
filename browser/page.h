// A page with all that belongs to it: style sheets, pictures and fonts, which come from other addresses.
#pragma once
#include "style.h"
#include "../programs/address.h"

struct file {
    struct file *next, *same_place;
    const char *address;
    enum { WANTED, ORDERED, HERE, MISSING } state;
    enum { STYLES, PICTURES, FONTS, SCRIPTS } kind;
    uint8_t *data;
    size_t size;
    struct picture *picture;     // picture.c
    struct font *font;           // font.c
    float y;                     // where on the page the picture is, or 0 if nobody knows
    int can_wait;                // it's only needed when someone gets near
    const char *type;            // of a script: what its website calls it, like "text/javascript", or NULL if nobody knows
    int is_strict;               // and the website says that it's never anything else
    int is_module;               // scripts import it
    int is_secret;               // it comes from another website, which doesn't let this page read it. It can only run
};
struct page_state {
    struct page page;
    char address[ADDRESS_ROOM];  // of the page
    char base[ADDRESS_ROOM];     // what its links go by
    int encoding;                // how it was written, see encodings.c
    struct file *files, **last;
    struct file *by_address[256];
    struct node *hovered;        // the smallest part that the mouse is on, or NULL
    struct node *focused;        // the one that gets the keys, or NULL
    struct node *left_at;        // where someone was before that, or clicked last. Tab goes on from there
    struct node *wants_file;     // the field that someone should choose a file for, or NULL
    int wants_keys, had_first;   // whether a new part wants to be the first one that gets the keys, and whether there was one
    float scroll_x, scroll_y;    // how far down someone is
    int shows_cursor;            // whether you can see it right now, because it blinks
    struct { struct node *select, *marked; float scroll; } list;  // the one that's open, see lists.c
    const char *link;            // the one that someone followed, ...
    const char *save_as;         // what it says after "download", or NULL if it leads to a page
    const struct wanted *form;   // ... or what a form sends
    char opens[ADDRESS_ROOM];    // what should come into a window of its own, or nothing
};
extern struct page_state now;    // the page that's open
extern LIST(struct node *) page_above;  // dialogs and menus that lie above all of it, from the lowest to the highest
void page_raise(struct node *n, int is_above);  // puts it there, or takes it away from there
extern uint64_t page_time;       // in ticks, for everything that depends on how fast someone types

// What isn't up to date, as bits:
enum {
    PAINT = 1,
    PLACES = 2,                  // everything needs a new place
    STYLES_TOO = 4,              // there are other rules, so everything needs a new style before that
    LOOKS = 64,                  // like STYLES_TOO, but with the same rules
    TITLE = 128,
    MOVED = 256,                 // everything has a new place now, but the window hasn't looked at that yet
    SOME_LOOKS = 512,            // only what's stale needs a new style, see change_looks()
    NOT_SETTLED = STYLES_TOO | LOOKS | SOME_LOOKS | PLACES,
};
extern int news;

int page_follow(char address[ADDRESS_ROOM], const char *link);  // like follow_link(), for what's written on the page
void page_open(const uint8_t *data, size_t size, const char *address, const char *type);  // what its website calls it, like "text/html; charset=utf-8"
struct file *page_file(const char *link, size_t length, int kind);  // one that's needed. NULL if it can't be an address
struct file *page_known(const char *link, size_t length, int kind);  // the same, but only if it doesn't have to be downloaded for that
int fonts_arrived(const struct file *file);  // in faces.c: whether it's here or missing, someone waits for it. Returns what's not up to date now
void page_keep(const char *address, const uint8_t *data, size_t size, int is_there);  // a file that a script has made. If it isn't there, it goes
const uint8_t *page_bytes(const char *link, size_t *size);  // of such a file, or what's in a link like data:text/plain,Hello. NULL for all others
struct file *page_wants(float top, float bottom);  // the next one to download, or NULL. Someone looks at this part of the page
void page_take(struct file *file, uint8_t *data, size_t size);  // takes the data over. NULL if there's none
int page_waits(void);            // whether style sheets are still missing
int page_is_loading(void);       // or anything else that isn't only for later
void page_look_for_sheets(void);  // finds out which ones it needs
struct file *page_sheet(const struct node *link);  // of a <link>, or NULL if it's for something else
void page_restyle(void);
struct scope *page_rules_in(struct node *top);  // all that count in the document, or in an inside on the page. The caller is one more user of them
void page_settle(void);          // brings styles and places up to date, if news says that they aren't
void page_rescue(void);          // cleans up after page_failed(). There's no page then

enum { AT_START, IN_MIDDLE, AT_END, CLOSEST, IF_NEEDED };
void page_show(struct node *n, int down, int right);  // scrolls everything around a part, so that it's there to see
int page_scroll_to(float x, float y);  // the page itself. 0 if it can't go there, or is there already
int page_scroll(struct node *on, float right, float down);  // the closest box around it that can still move. 0 if there's none
void page_scrolled(struct node *n);  // scripts want to know that it was moved. NULL is the page itself
extern LIST(struct node *) scrolled;  // all of those, until the scripts know it
extern uint32_t page_moves;      // another number whenever things in the window may be somewhere else
const char *page_link(const struct node *on);  // where it leads to, or NULL if it isn't in a link

// focus.c. These return what has to be done now: PAINT, FIELD, or PLACES, and that right away. And also:
enum {
    LEAVES = 16,                 // the page leads to another one: now.link or now.form
    USED = 32,                   // the page did something with it. Otherwise it's for the window
};
int page_hover(struct node *on);           // the mouse is on this part now
int page_focus(struct node *n, int is_seen);  // it gets the keys from now on. If it's seen, there's a line around it. NULL is fine, too
int page_start_focus(int is_placed);       // some pages want a field to have it when they open, or when it comes later
int page_tab(int back);                    // it goes on to the next part, or back. 0 after the last one
int page_can_focus(struct node *n);
struct node *page_first_in(struct node *around, int is_any);  // what wants to get the keys once this opens, or the first part that can have them
struct node *page_first_field(struct node *host);  // if its inside gives the keys to a field in there, that one. Or NULL
int page_click(struct node *on, float x, float y);  // all places are in the window
int page_press(struct node *on, float x, float y);  // for pages with scripts, where the click only comes when the button goes up again
int page_drag(float x, float y);           // selects text in a field, after a click there
int page_key(uint32_t key);
int page_is_pressed(uint32_t key);           // whether what the key does has to wait until it goes up again
int page_paste(const char *text, size_t length);
struct edit *page_typing(void);            // the field that someone types in, or NULL
int page_text_changed(struct node *field);
int is_same_group(const struct node *a, const struct node *b);  // fields.c: radio buttons where only one can be on
float page_bring(struct node *n);          // scrolls what's around a part until it can be seen, and returns how far the page itself has to go

// forms.c
int is_submit(const struct node *n);       // whether it's a button that sends a form
int is_reset(const struct node *n);        // or one that empties it
int form_send(struct node *form, struct node *button, float x, float y);  // the button is NULL if it was the Enter key
void form_forget(void);                    // now.form is on its way. With files in it, it can be big
int form_enter(struct node *field);        // the same for the Enter key
void form_reset(struct node *form);
extern int svg_waits;         // whether one of them shows something that isn't on the page yet
void svg_copy(struct node *use);  // svg.c: gives a <use> what it shows
void pictures_close(void);
