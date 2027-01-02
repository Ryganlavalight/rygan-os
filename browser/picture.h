// Pictures that a page shows, and the fields of forms, which are small pictures of their own.
#pragma once
#include "layout.h"

uint8_t *unpack(const uint8_t *data, size_t size, size_t *length);  // a gzip file. NULL if it's broken. Free it later

struct file *picture_file(struct node *n);  // the best one for an <img>, <video> and so on. NULL if it has none
int is_picture(struct node *n);             // whether the part is shown as one box without anything in it
int picture_size(struct file *file, float *w, float *h, float *ratio);  // returns 0 if it isn't here, or can't be read. 0 is unknown
void picture_fill_in(float *w, float *h, float ratio, float wide, float high);  // what's unknown, in a room that is this big
struct node *picture_drawing(struct file *file);   // the <svg> in it, or NULL
struct paint picture_paint(struct file *file, int w, int h);  // for drawing it in this size. Its dots are NULL if that doesn't work
uint32_t *picture_of_file(const uint8_t *data, size_t size, int *wide, int *high, int *real_w, int *real_h);  // one from someone's
                                 // disk, or NULL if it can't be read. It fills this size, and what doesn't fit is cut off. With
                                 // places for its real size, all of it is there, and wide and high get what it needs. Free it later
void svg_size(const struct node *svg, float *w, float *h, float *ratio);   // NOTHING if it doesn't say

// viewer.c
_Noreturn void view_pictures(const char *name);

// svg.c
uint32_t *svg_dots(struct node *svg, int w, int h);  // a file as a picture in this size. Free it later

// fields.c
enum { NO_FIELD, TEXT_FIELD, AREA_FIELD, CHECK_FIELD, RADIO_FIELD, BUTTON_FIELD, IMAGE_FIELD, FILE_FIELD, RANGE_FIELD, COLOR_FIELD, DATE_FIELD,
       CHOICE_FIELD, LIST_FIELD, BAR_FIELD };
#define CHECK_SIZE 13            // of a box to check, if the page doesn't say it
int field_kind(const struct node *n);
struct box *field_box(struct node *n);      // for a field of a form, or NULL if it's a box like any other
int is_check(const struct node *n);         // whether it's one to check
int is_field_box(const struct box *b);      // whether it can be stretched, unlike a picture
void field_lines(struct box *b);            // finds out where the text in it stands
const char *field_label(const struct node *n);  // what's on a button
struct node *chosen_option(const struct node *select);  // the first one, or NULL
struct node *next_choice(const struct node *select, const struct node *before);  // the next line in its list. NULL for the first or last one
size_t option_text(const struct node *option, char *to, size_t room);
int number_in(const struct node *n, word name, int usual);  // what an attribute says, or the usual if it isn't a number above 0
size_t option_label(const struct node *option, char *to, size_t room);  // what the list shows for it
const char *option_value(const struct node *option, char *to, size_t room);  // what the website gets. It may be put into `to`
float list_row(const struct style *style);  // how high a line in a list is
