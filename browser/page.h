// A page with all that belongs to it: style sheets, pictures and fonts, which come from other addresses.
#pragma once
#include "style.h"
#include "../programs/address.h"

struct file {
    struct file *next, *same_place;
    const char *address;
    enum { WANTED, ORDERED, HERE, MISSING } state;
    enum { STYLES, PICTURES, FONTS } kind;
    uint8_t *data;
    size_t size;
    struct picture *picture;     // picture.c
    float y;                     // where on the page the picture is, or 0 if nobody knows
    int can_wait;                // it's only needed when someone gets near
};
struct page_state {
    struct page page;
    char address[ADDRESS_ROOM];  // of the page
    char base[ADDRESS_ROOM];     // what its links go by
    struct file *files, **last;
    struct file *by_address[256];
    struct node *hovered;        // the smallest part that the mouse is on, or NULL
    struct node *focused;        // the one that gets the keys, or NULL
    int restyle_count;           // how many parts got new styles because of these two
    int shows_cursor;            // whether you can see it right now, because it blinks
    struct { struct node *select, *marked; float scroll; } list;  // the one that's open, see lists.c
    const char *link;            // the one that someone followed, ...
    const struct wanted *form;   // ... or what a form sends
};
extern struct page_state now;    // the page that's open
extern uint64_t page_time;       // in ticks, for everything that depends on how fast someone types

void page_open(const uint8_t *data, size_t size, const char *address);
struct file *page_file(const char *link, size_t length, int kind);  // one that's needed. NULL if it can't be an address
struct file *page_wants(float top, float bottom);  // the next one to download, or NULL. Someone looks at this part of the page
void page_take(struct file *file, uint8_t *data, size_t size);  // takes the data over. NULL if there's none
int page_waits(void);            // whether style sheets are still missing
void page_restyle(void);
void page_rescue(void);          // cleans up after page_failed(). There's no page then

int page_scroll(struct node *on, float right, float down);  // the closest box around it that can still move. 0 if there's none
const char *page_link(const struct node *on);  // where it leads to, or NULL if it isn't in a link

// focus.c. These return what has to be done now, as bits:
enum {
    PAINT = 1,
    PLACES = 2,                  // everything needs a new place, and that right away
    STYLES_TOO = 4,              // and a new style before that
    FIELD = 8,                   // only the field that gets the keys has to be painted
    LEAVES = 16,                 // the page leads to another one: now.link or now.form
    USED = 32,                   // the page did something with it. Otherwise it's for the window
};
int page_hover(struct node *on);           // the mouse is on this part now
int page_focus(struct node *n, int is_seen);  // it gets the keys from now on. If it's seen, there's a line around it. NULL is fine, too
int page_start_focus(void);                // some pages want a field to have it when they open
int page_tab(int back);                    // it goes on to the next part, or back. 0 after the last one
int page_click(struct node *on, float x, float y);  // all places are in the window
int page_drag(float x, float y);           // selects text in a field, after a click there
int page_key(uint32_t key);
int page_paste(const char *text, size_t length);
struct edit *page_typing(void);            // the field that someone types in, or NULL
int page_text_changed(struct node *field);
float page_bring(struct node *n);          // scrolls what's around a part until it can be seen, and returns how far the page itself has to go

// forms.c
int is_submit(const struct node *n);       // whether it's a button that sends a form
int is_reset(const struct node *n);        // or one that empties it
struct node *form_of(const struct node *field);  // or NULL
int form_send(struct node *form, struct node *button, float x, float y);  // the button is NULL if it was the Enter key
int form_enter(struct node *field);        // the same for the Enter key
void form_reset(struct node *form);
void svg_copy(struct node *use);  // svg.c: gives a <use> what it shows
void pictures_close(void);
