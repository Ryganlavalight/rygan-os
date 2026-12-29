// Memory, names and growing lists.
#include "base.h"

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

void *pool_take(struct pool *pool, size_t size) {
    size = (size + 15) & ~(size_t)15;
    if (size > pool->left) {
        size_t room = size > BLOCK / 4 ? size : BLOCK;
        struct block *block = taken + room < MOST ? calloc(1, sizeof *block + room) : NULL;
        if (!block)
            page_failed("This page is too big for RYGAN.");
        block->size = room;
        taken += room;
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
    pool->left = 0;
    steps = 0;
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

word word_of(const char *text, size_t length) {
    if (!length)
        return W_NONE;
    const uint32_t hash = hash_of(text, length);
    uint32_t at = hash;
    for (word w; (w = places[at & (place_count - 1)]); at++)
        if (words[w].hash == hash && words[w].length == length && !memcmp(words[w].text, text, length))
            return w;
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
    if (word_count * 2 > place_count) {
        place_all(place_count * 2);
    }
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
