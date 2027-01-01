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
    size_t size;                 // of all blocks
    size_t step;                 // how big they usually are, or 0 if that doesn't matter
};
void *pool_take(struct pool *pool, size_t size);  // full of zeros. If there's none, it gives up through page_failed()
char *pool_copy(struct pool *pool, const char *text, size_t length);  // with a 0 at its end
void pool_empty(struct pool *pool);

// Some things go long before the page does, like a style sheet that changes, or a bit of HTML that a script puts there for a
// second. They get memory of their own. Old styles and places can still point into it, so it stays until chunks_clean().
struct chunk { struct pool pool; struct chunk *before, *next; int users; };
struct chunk *chunk_new(size_t size);             // with one user. It can get bigger than that
void chunk_leave(struct chunk *chunk);            // one user less. NULL is fine, too
void chunk_drop(struct chunk *chunk);             // the only user knows that nothing points into it, so it goes right now
void chunks_clean(void);                          // now nothing points into those without users any more
void chunks_empty(void);                          // or into any of them
struct chunk *read_into(struct chunk *chunk);     // where everything that's read goes from now on. NULL is the page's memory, which is
                                                  // as old as the page. Returns what it was before, for putting that back
struct chunk *read_chunk(void);
struct pool *read_pool(void);

// And this is for what comes and goes one by one, like the texts that scripts write. All of it goes with the page, too.
void *heap_take(size_t size);                     // full of zeros
int heap_has(size_t size);                        // whether there's still room for that much
void heap_give_back(void *memory, size_t size);   // the same size as before. NULL is fine, too
void heap_drop(const void *memory, size_t size);  // the same, but only with the next heap_clean(), as someone may still look at it
void heap_clean(void);
void heap_empty(void);
void *large_take(size_t size);                    // for the JavaScript engine. NULL if there's none, and not full of zeros
void *large_change(void *memory, size_t size);
void large_give_back(void *memory);
size_t large_size(const void *memory);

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

uint64_t hash_more(uint64_t hash, const void *data, size_t size);  // a number for all that data and what came before it. Another one means other data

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
word word_known(const char *text, size_t length);  // or W_NONE if nobody has used that name yet
const char *word_text(word w);
size_t word_length(word w);

static inline char small(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int is_letter(char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static inline int is_digit(char c) { return c >= '0' && c <= '9'; }
static inline int is_blank(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
int same(const char *a, size_t length, const char *b);  // whether a is b. Capitals don't matter
int is_listed(const char *names, const char *name);      // whether it's one of these: "a b c"
float read_float(const char **at, const char *end);     // a number like -1.5e3
uint32_t read_utf8(const char **at, const char *end);   // the next character
int write_utf8(char *to, uint32_t character);           // returns how many bytes it has
int is_added(uint32_t character);                       // it only changes the one before, like the skin tone of an emoji

static inline float min2(float a, float b) { return a < b ? a : b; }
static inline float max2(float a, float b) { return a > b ? a : b; }
#define NOTHING (-FLT_MAX)       // instead of a number, where there is none
