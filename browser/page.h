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
};
struct page_state {
    struct page page;
    char address[ADDRESS_ROOM];  // of the page
    char base[ADDRESS_ROOM];     // what its links go by
    struct file *files, **last;
    struct file *by_address[256];
};
extern struct page_state now;    // the page that's open

void page_open(const uint8_t *data, size_t size, const char *address);
struct file *page_file(const char *link, size_t length, int kind);  // one that's needed. NULL if it can't be an address
struct file *page_wants(void);   // the next one to download, or NULL
void page_take(struct file *file, uint8_t *data, size_t size);  // takes the data over. NULL if there's none
int page_waits(void);            // whether style sheets are still missing
void page_restyle(void);
void svg_copy(struct node *use);  // svg.c: gives a <use> what it shows
void pictures_close(void);
