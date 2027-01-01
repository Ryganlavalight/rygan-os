// Memory, names and growing lists.
#include "base.h"
#include <stddef.h>

#define BLOCK      (64 << 10)
#define MOST       (100u << 20)  // of memory for one page
#define MOST_STEPS 400000000     // that's more than half a minute of work

struct block {
    struct block *next;
    size_t size;
    _Alignas(16) char data[];
};
struct pool page_pool, style_pool, old_styles, drawing_pool, layout_pool;
static size_t taken, steps;

static int is_there(size_t room) { return room < MOST && taken + room < MOST; }

void *pool_take(struct pool *pool, size_t size) {
    size = (size + 15) & ~(size_t)15;
    if (size > pool->left) {
        const size_t step = pool->step ? (pool->step + 15) & ~(size_t)15 : BLOCK, room = size > step / 4 ? size : step;
        struct block *block = is_there(room) ? calloc(1, sizeof *block + room) : NULL;
        if (!block)
            page_failed("This page is too big for RYGAN.");
        block->size = room;
        taken += room;
        pool->size += room;
        if (room == size && pool->blocks) {  // the newest one still has room for more
            block->next = pool->blocks->next;
            pool->blocks->next = block;
            return block->data;
        }
        block->next = pool->blocks;
        pool->blocks = block;
        pool->left = room;
    }
    pool->left -= size;
    return pool->blocks->data + pool->left;
}

char *pool_copy(struct pool *pool, const char *text, size_t length) {
    char *copy = pool_take(pool, length + 1);
    memcpy(copy, text, length);
    return copy;
}

void pool_empty(struct pool *pool) {
    while (pool->blocks) {
        struct block *next = pool->blocks->next;
        taken -= pool->blocks->size;
        free(pool->blocks);
        pool->blocks = next;
    }
    pool->left = pool->size = 0;
    steps = 0;
}

static struct chunk *chunks, *unused_chunks;

static void put_chunk(struct chunk **list, struct chunk *c) {
    c->before = NULL;
    c->next = *list;
    if (*list)
        (*list)->before = c;
    *list = c;
}

struct chunk *chunk_new(size_t size) {
    struct chunk *c = calloc(1, sizeof *c);
    if (!c)
        page_failed("There isn't enough memory for that.");
    c->pool.step = size < 256 ? 256 : size > BLOCK ? BLOCK : size;
    c->users = 1;
    put_chunk(&chunks, c);
    return c;
}

void chunk_leave(struct chunk *c) {
    if (!c || --c->users)
        return;
    *(c->before ? &c->before->next : &chunks) = c->next;
    if (c->next)
        c->next->before = c->before;
    put_chunk(&unused_chunks, c);
}

void chunk_drop(struct chunk *c) {
    chunk_leave(c);
    unused_chunks = c->next;
    if (c->next)
        c->next->before = NULL;
    const size_t before = steps;
    pool_empty(&c->pool);
    steps = before;
    free(c);
}

static void empty_list(struct chunk **list) {
    for (struct chunk *c = *list, *next; c; c = next) {
        next = c->next;
        pool_empty(&c->pool);
        free(c);
    }
    *list = NULL;
}

static FLEETING struct chunk *reads_into;

struct chunk *read_into(struct chunk *chunk) {
    struct chunk *before = reads_into;
    reads_into = chunk;
    return before;
}

struct chunk *read_chunk(void) { return reads_into; }
struct pool *read_pool(void) { return reads_into ? &reads_into->pool : &page_pool; }

void chunks_clean(void) { empty_list(&unused_chunks); }

void chunks_empty(void) {
    empty_list(&unused_chunks);
    empty_list(&chunks);
}

// Small pieces of the heap come from lists, one for each size, and big ones from malloc().
#define SMALL 1024
static struct free_piece { struct free_piece *next; } *free_pieces[SMALL / 16 + 1];
static struct large { struct large *before, *next; size_t size; _Alignas(16) char data[]; } *larges;
static struct pool heap_pool;

static struct large *large_of(const void *memory) { return (struct large *)((char *)memory - offsetof(struct large, data)); }

static void *keep_large(struct large *l, size_t size) {  // puts it onto the list, or back
    l->size = size;
    l->before = NULL;
    l->next = larges;
    if (larges)
        larges->before = l;
    larges = l;
    taken += size;
    return l->data;
}

static struct large *let_go(void *memory) {
    struct large *l = large_of(memory);
    *(l->before ? &l->before->next : &larges) = l->next;
    if (l->next)
        l->next->before = l->before;
    taken -= l->size;
    return l;
}

void *large_take(size_t size) {
    struct large *l = is_there(size) ? malloc(sizeof *l + size) : NULL;
    return l ? keep_large(l, size) : NULL;
}

void *large_change(void *memory, size_t size) {
    const size_t before = large_size(memory);
    struct large *l = let_go(memory), *new = is_there(size) ? realloc(l, sizeof *l + size) : NULL;
    if (new)
        return keep_large(new, size);
    keep_large(l, before);
    return NULL;
}

void large_give_back(void *memory) { free(let_go(memory)); }

size_t large_size(const void *memory) { return large_of(memory)->size; }

int heap_has(size_t size) { return is_there(size); }

void *heap_take(size_t size) {
    struct free_piece **list = &free_pieces[(size + 15) / 16 <= SMALL / 16 ? (size + 15) / 16 : 0], *piece = *list;
    if (size > SMALL) {
        void *memory = large_take(size);
        if (!memory)
            page_failed("This page is too big for RYGAN.");
        return memset(memory, 0, size);
    }
    if (!piece)
        return pool_take(&heap_pool, size ? size : 1);
    *list = piece->next;
    return memset(piece, 0, (size + 15) / 16 * 16);
}

void heap_give_back(void *memory, size_t size) {
    struct free_piece *piece = memory, **list = &free_pieces[size > SMALL ? 0 : (size + 15) / 16];
    if (size > SMALL && memory)
        large_give_back(memory);
    if (size > SMALL || !memory || !size)
        return;
    piece->next = *list;
    *list = piece;
}

static LIST(struct { void *memory; size_t size; }) dropped;

void heap_drop(const void *memory, size_t size) {
    if (memory && size)
        ADD(&dropped) = (typeof(*dropped.items)){ (void *)memory, size };
}

void heap_clean(void) {
    steps = 0;                   // nothing is being worked out now
    for (size_t i = 0; i < dropped.count; i++)
        heap_give_back(dropped.items[i].memory, dropped.items[i].size);
    dropped.count = 0;
}

void heap_empty(void) {
    dropped.count = 0;
    while (larges)
        large_give_back(larges->data);
    memset(free_pieces, 0, sizeof free_pieces);
    pool_empty(&heap_pool);
}

void page_steps(size_t count) {
    steps += count;
    if (steps > MOST_STEPS)
        page_failed("This page is too complicated for RYGAN.");
}

void *list_grow(void *items, size_t *count, size_t *room, size_t size) {
    char **list = items;
    if (*count == *room) {
        size_t more = *room ? *room * 2 : 16;
        char *bigger = more * size < MOST ? realloc(*list, more * size) : NULL;
        if (!bigger)
            page_failed("This page is too big for RYGAN.");
        *list = bigger;
        *room = more;
    }
    char *new = *list + size * (*count)++;
    memset(new, 0, size);
    return new;
}

uint64_t hash_more(uint64_t hash, const void *data, size_t size) {
    const uint8_t *at = data;
    uint64_t part;
    for (; size >= sizeof part; at += sizeof part, size -= sizeof part) {
        memcpy(&part, at, sizeof part);
        hash = (hash ^ part) * 0x9e3779b97f4a7c15, hash ^= hash >> 32;
    }
    for (; size; at++, size--)
        hash = (hash ^ *at) * 0x9e3779b97f4a7c15, hash ^= hash >> 32;
    return hash;
}

// All names: a table where a name's place comes from its letters.
static struct { const char *text; uint32_t length, hash; } *words;
static uint32_t *places, place_count, word_count, word_room;
static struct pool word_pool;

static uint32_t hash_of(const char *text, size_t length) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; i++)
        hash = (hash ^ (uint8_t)text[i]) * 16777619u;
    return hash;
}

static void place_all(uint32_t count) {
    free(places);
    places = calloc(count, sizeof *places);
    place_count = count;
    if (!places)
        page_failed("There isn't enough memory for that.");
    for (uint32_t w = 1; w < word_count; w++) {
        uint32_t at = words[w].hash;
        while (places[at & (count - 1)])
            at++;
        places[at & (count - 1)] = w;
    }
}

// Returns its number, or W_NONE and the free place that it could have.
static word find_word(const char *text, size_t length, uint32_t hash, uint32_t *at) {
    word w;
    for (*at = hash; (w = places[*at & (place_count - 1)]); ++*at)
        if (words[w].hash == hash && words[w].length == length && !memcmp(words[w].text, text, length))
            break;
    return w;
}

word word_known(const char *text, size_t length) {
    uint32_t at;
    return length ? find_word(text, length, hash_of(text, length), &at) : W_NONE;
}

word word_of(const char *text, size_t length) {
    if (!length)
        return W_NONE;
    const uint32_t hash = hash_of(text, length);
    uint32_t at;
    const word known = find_word(text, length, hash, &at);
    if (known)
        return known;
    if (word_count >= word_room) {
        word_room = word_room ? word_room * 2 : 4096;
        void *more = realloc(words, word_room * sizeof *words);
        if (!more)
            page_failed("There isn't enough memory for that.");
        words = more;
    }
    words[word_count].text = pool_copy(&word_pool, text, length);
    words[word_count].length = length;
    words[word_count].hash = hash;
    places[at & (place_count - 1)] = word_count++;
    if (word_count * 2 > place_count)
        place_all(place_count * 2);
    return word_count - 1;
}

word word_small(const char *text, size_t length) {
    char letters[64], *to = length < sizeof letters ? letters : pool_take(&word_pool, length + 1);
    for (size_t i = 0; i < length; i++)
        to[i] = small(text[i]);
    return word_of(to, length);
}

const char *word_text(word w) {
    return w ? words[w].text : "";
}

size_t word_length(word w) {
    return w ? words[w].length : 0;
}

void words_start(void) {
    static const char *const known[] = {
#define X(name) #name,
        WORDS(X)
#undef X
    };
    pool_empty(&word_pool);
    word_count = 1;
    place_all(8192);
    for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
        char name[64];
        size_t length = strlen(known[i]);
        for (size_t letter = 0; letter < length; letter++)
            name[letter] = known[i][letter] == '_' ? '-' : known[i][letter];
        word_of(name, length);
    }
}

int same(const char *a, size_t length, const char *b) {
    for (size_t i = 0; i < length; i++)
        if (!b[i] || small(a[i]) != small(b[i]))
            return 0;
    return !b[length];
}

int is_listed(const char *names, const char *name) {
    const size_t length = strlen(name);
    for (const char *at = names; length && (at = strstr(at, name)); at += length)
        if ((at == names || at[-1] == ' ') && (at[length] == ' ' || !at[length]))
            return 1;
    return 0;
}

float read_float(const char **from, const char *end) {
    const char *at = *from;
    double number = 0, unit = 1;
    int minus = at < end && *at == '-', digits = 0;
    at += at < end && (*at == '-' || *at == '+');
    for (; at < end && is_digit(*at); at++, digits++)
        number = number * 10 + (*at - '0');
    if (at + 1 < end && *at == '.' && is_digit(at[1]))
        for (at++; at < end && is_digit(*at); at++, digits++)
            number += (*at - '0') * (unit /= 10);
    if (!digits)
        return 0;
    if (at + 1 < end && (*at | 32) == 'e' && (is_digit(at[1]) || (at + 2 < end && (at[1] == '-' || at[1] == '+') && is_digit(at[2])))) {
        int less = *++at == '-', power = 0;
        at += *at == '-' || *at == '+';
        for (; at < end && is_digit(*at); at++)
            power = power < 100 ? power * 10 + *at - '0' : power;
        number *= pow(10, less ? -power : power);
    }
    *from = at;
    number = number > 1e30 ? 1e30 : number;
    return minus ? -number : number;
}

uint32_t read_utf8(const char **from, const char *end) {
    const uint8_t *at = (const uint8_t *)*from;
    const int more = *at < 0xc0 ? 0 : *at < 0xe0 ? 1 : *at < 0xf0 ? 2 : 3;
    uint32_t character = more ? *at & (0x3f >> more) : *at;
    if (end - *from <= more) {
        *from = end;
        return 0xfffd;
    }
    for (int i = 1; i <= more; i++)
        character = character << 6 | (at[i] & 0x3f);
    *from += more + 1;
    return character;
}

// Some emojis are several characters: a family is its people with a sign between them that joins them, and some hearts only are
// one because of the sign behind them.
int is_added(uint32_t c) {
    return c == 0x200d || c == 0x20e3 || c == 0xfe0e || c == 0xfe0f || (c >= 0x1f3fb && c <= 0x1f3ff) || (c >= 0xe0020 && c <= 0xe007f);
}

int write_utf8(char *to, uint32_t c) {
    if (c < 0x80) {
        *to = c;
        return 1;
    }
    const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    to[0] = (0xff00 >> (more + 1) & 0xff) | (c >> 6 * more & (0x3f >> more));  // the first byte says how many there are
    for (int i = 1; i <= more; i++)
        to[i] = 0x80 | (c >> 6 * (more - i) & 0x3f);
    return more + 1;
}
