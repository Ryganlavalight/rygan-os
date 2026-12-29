// What all parts of the browser use: memory, names and growing lists.
#pragma once
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "words.h"

// base.c. Memory that's given back all at once, because a page has thousands of small parts.
struct pool {
    struct block *blocks;
    size_t left;                 // in the newest block
};
void *pool_take(struct pool *pool, size_t size);  // full of zeros. If there's none, it gives up through page_failed()
char *pool_copy(struct pool *pool, const char *text, size_t length);  // with a 0 at its end
void pool_empty(struct pool *pool);
_Noreturn void page_failed(const char *why);      // this page can't be shown. main.c or the test says what happens then
void page_steps(size_t count);                    // counts how much work the page was, and gives up when it never ends

// What only counts while something is being worked out, like how deep in the page it is. page_rescue() sets all of it to 0.
#define FLEETING __attribute__((section("fleeting")))

extern struct pool page_pool;    // for what lives as long as the page
extern struct pool style_pool;   // until its styles are worked out again
extern struct pool old_styles;   // and these until everything has a new place, because the old places go by them
extern struct pool drawing_pool; // the styles of drawings, as long as the page
extern struct pool layout_pool;  // until everything on the page gets a new place

// A list that grows: struct { type *items; size_t count, room; }
#define ADD(list) (*(typeof((list)->items))list_grow(&(list)->items, &(list)->count, &(list)->room, sizeof *(list)->items))
void *list_grow(void *items, size_t *count, size_t *room, size_t size);  // makes room for one more, and returns its place
#define LIST(type) struct { type *items; size_t count, room; }

// Every name has a number, so that comparing two of them is quick. The ones in words.h have constants, like W_div.
typedef uint32_t word;
enum {
    W_NONE,
#define X(name) W_##name,
    WORDS(X)
#undef X
    WORD_COUNT
};
void words_start(void);          // forgets all names that aren't in words.h
word word_of(const char *text, size_t length);
word word_small(const char *text, size_t length);  // the same, in small letters
const char *word_text(word w);
size_t word_length(word w);

static inline char small(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int is_letter(char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static inline int is_digit(char c) { return c >= '0' && c <= '9'; }
static inline int is_blank(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
int same(const char *a, size_t length, const char *b);  // whether a is b. Capitals don't matter
float read_float(const char **at, const char *end);     // a number like -1.5e3
uint32_t read_utf8(const char **at, const char *end);   // the next character
int write_utf8(char *to, uint32_t character);           // returns how many bytes it has

static inline float min2(float a, float b) { return a < b ? a : b; }
static inline float max2(float a, float b) { return a > b ? a : b; }
#define NOTHING (-FLT_MAX)       // instead of a number, where there is none
