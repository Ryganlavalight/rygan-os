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
    int hover_count;             // how many parts got new styles because of that
};
extern struct page_state now;    // the page that's open

void page_open(const uint8_t *data, size_t size, const char *address);
struct file *page_file(const char *link, size_t length, int kind);  // one that's needed. NULL if it can't be an address
struct file *page_wants(float top, float bottom);  // the next one to download, or NULL. Someone looks at this part of the page
void page_take(struct file *file, uint8_t *data, size_t size);  // takes the data over. NULL if there's none
int page_waits(void);            // whether style sheets are still missing
void page_restyle(void);
void page_rescue(void);          // cleans up after page_failed(). There's no page then

// All of these return whether the page needs a new layout.
int page_hover(struct node *on);           // the mouse is on this part now
int page_click(struct node *on);           // opens or closes a menu, and changes check marks
int page_scroll(struct node *on, float right, float down);  // the closest box around it that can still move. This one only has to be painted
const char *page_link(const struct node *on);  // where it leads to, or NULL if it isn't in a link
void svg_copy(struct node *use);  // svg.c: gives a <use> what it shows
void pictures_close(void);
