// Pictures that a page shows, and the fields of forms, which are small pictures of their own.
#pragma once
#include "layout.h"

struct file *picture_file(struct node *n);  // the best one for an <img>, <video> and so on. NULL if it has none
int is_picture(struct node *n);             // whether the part is shown as one box without anything in it
int picture_size(struct file *file, float *w, float *h, float *ratio);  // returns 0 if it isn't here, or can't be read. 0 is unknown
struct node *picture_drawing(struct file *file);   // the <svg> in it, or NULL
const uint32_t *picture_dots(struct file *file, int w, int h);  // in this size. NULL if that doesn't work
void svg_size(const struct node *svg, float *w, float *h, float *ratio);   // NOTHING if it doesn't say

// fields.c
enum { NO_FIELD, TEXT_FIELD, AREA_FIELD, CHECK_FIELD, RADIO_FIELD, BUTTON_FIELD, IMAGE_FIELD, FILE_FIELD, RANGE_FIELD, COLOR_FIELD, DATE_FIELD,
       CHOICE_FIELD, LIST_FIELD, BAR_FIELD };
int field_kind(const struct node *n);
struct box *field_box(struct node *n);      // for a field of a form, or NULL if it's a box like any other
void field_lines(struct box *b);            // finds out where the text in it stands
const char *field_label(const struct node *n);  // what's on a button
size_t option_text(const struct node *option, char *to, size_t room);
