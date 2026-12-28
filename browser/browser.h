// RYGAN's own web browser: text, links and pictures, but no modern web apps. This is what its parts offer each other.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../programs/address.h"
#include "../programs/ask.h"

#define LETTER_W 8           // the size of a letter, in dots
#define LETTER_H 16
#define LINE_H   20          // letters on two lines don't touch
#define BLACK  0x000000
#define SHADE  0x222222
#define DARK   0x444444
#define GREY   0xaaaaaa
#define WHITE  0xffffff
#define GREEN  0x44cc44
#define FAINT  0x2e8b2e

// html.c. A list of names has a space before and after each one.
struct tag {                 // like <a href="/page">, or </a>
    const char *name, *end;  // its attributes, like href, are between the name and the end
    size_t length;           // of the name, or 0 for a comment
    int closes;
};
const char *tag_read(const char *at, struct tag *tag);  // returns where the page goes on after it, or NULL if it isn't one
int tag_is(const struct tag *tag, const char *list);
const char *tag_find(const struct tag *tag, const char *name, size_t *length);  // the value of an attribute, or NULL
int tag_says(const struct tag *tag, const char *name, const char *text);  // whether an attribute has this text in it
int tag_number(const struct tag *tag, const char *name, int usual, int most);  // or `usual`, if it isn't a plain number
int is_in(const char *list, const char *name, size_t length);
const char *read_character(const char *from, uint32_t *character, int has_codes);  // returns where the next one starts.
                             // Codes are what pages have for special characters, like &amp;
void read_text(char *to, size_t room, const char *from, size_t length);  // copies text, and replaces these codes
char plain(uint32_t character);  // the letter that's closest to it, for RYGAN's other windows. They only know simple ones

// draw.c
struct picture;
void draw_start(int wide, int high);  // the size of the window
void draw_from(int row);              // from now on, everything above this row of dots stays as it is
void draw_box(int x, int y, int wide, int high, uint32_t color);
void draw_letters(int x, int y, const uint16_t *letters, size_t count, int scale, int slanted, uint32_t ink);
void draw_picture(int x, int y, int wide, int high, const struct picture *picture);
void draw_show(void);
uint16_t letter_of(uint32_t character);  // its place in the font
uint32_t character_of(uint16_t letter);
uint32_t *picture_read(const uint8_t *data, size_t size, int most, int *wide, int *high);  // makes a picture out of a file.
                             // *wide and *high say how big it should be, or 0 for the size in the file. It never gets wider
                             // than `most`. Returns NULL if the file isn't a picture

// page.c
enum { NEW, ORDERED, READY, BROKEN };
struct picture {
    const char *source;      // its address, in the page
    size_t length;
    int asked_wide, asked_high;  // the size that the page wants, or 0
    int wide, high;          // the real one, or 0 while we don't know it
    int top, bottom;         // from where to where it's on the page. Both are 0 if it isn't
    int state;
    uint32_t *dots;
};
struct link {
    const char *address;     // in the page, or NULL if it opens or closes a menu
    size_t length;
    size_t menu;             // the number of that menu
};
extern struct picture *pictures;
extern size_t picture_count;
extern char page_title[];
extern int page_height;
extern const char *page_base;  // the address that its links go by, if that's not its own, or NULL
extern size_t page_base_length;
void page_load(char *text, size_t length, int is_html);  // a new one. The text has a 0 at the end, and gets given back here
int page_lay_out(int wide, const char *part, int scroll);  // finds a place for everything. Returns where the part with this
                                          // name is now, or else what was at the height `scroll` before
void page_draw(int x, int y, int high);   // at this place in the window, if so much of the page is above the window's edge
const struct link *page_link(int x, int y);  // the one at this place on the page, or NULL
int page_letter(int x, int y);            // the number of the letter that's closest to this place
void page_select(int from, int to);       // these letters, and those in between. Nothing if they're the same
#define ALL (1 << 30)                     // a number that's behind the last letter
size_t page_copy(char *to, size_t room);  // the text that's selected. Returns how long it is
void page_menu(size_t number);            // opens or closes it
size_t page_picture(int from, int to);    // the first new one between these heights, or picture_count if there is none
