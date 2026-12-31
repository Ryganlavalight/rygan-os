// Text that someone can change: the address at the top of the window, and what's in the fields of a page.
#include "dom.h"
#include "../programs/calls.h"

size_t count_letters(const char *text, size_t length) {
    size_t count = 0;
    for (size_t i = 0; i < length; i++)
        count += (text[i] & 0xc0) != 0x80;
    return count;
}

// Where the letter that starts here ends. Emojis can be several characters, and flags are two letters.
static size_t end_of_letter(const struct edit *e, size_t at) {
    const char *next = e->text + at, *end = e->text + e->length;
    uint32_t last = read_utf8(&next, end);
    int is_half = last - 0x1f1e6 < 26;
    for (const char *after = next; after < end; next = after) {
        const uint32_t c = read_utf8(&after, end);
        if (!is_added(c) && last != 0x200d && !(is_half && c - 0x1f1e6 < 26))
            break;
        is_half = 0;
        last = c;
    }
    return next - e->text;
}

// Returns where the next letter starts, or the one before.
static size_t next_place(const struct edit *e, size_t at, int back) {
    size_t from = at;
    if (!back)
        return at < e->length ? end_of_letter(e, at) : at;
    while (from && e->text[--from] & 0x80)  // up to one that's surely the start of a letter
        ;
    for (size_t next; from < at && (next = end_of_letter(e, from)) < at; from = next)
        ;
    return from;
}

size_t edit_from(const struct edit *e) { return e->cursor < e->mark ? e->cursor : e->mark; }
size_t edit_to(const struct edit *e) { return e->cursor < e->mark ? e->mark : e->cursor; }

void edit_move(struct edit *e, size_t to, int selects) {
    e->cursor = to;
    e->mark = selects ? e->mark : to;
    e->goal = 0;
}

void edit_put(struct edit *e, const char *text, size_t length) {
    const size_t from = edit_from(e), to = edit_to(e), kept = e->length - (to - from);
    size_t letters = count_letters(e->text, from) + count_letters(e->text + to, e->length - to) + count_letters(text, length);
    for (; length && ((e->most && letters > e->most) || (e->is_fixed && kept + length >= e->room)); letters--)  // what doesn't fit is left out
        while ((text[--length] & 0xc0) == 0x80)
            ;
    if (kept + length >= e->room) {
        const size_t room = (kept + length + 1) * 2;
        char *more = heap_take(room);
        memcpy(more, e->text, e->length + 1);
        heap_drop(e->text, e->room);
        e->text = more;
        e->room = room;
    }
    memmove(e->text + from + length, e->text + to, e->length + 1 - to);
    for (size_t i = 0; i < length; i++)
        e->text[from + i] = (uint8_t)text[i] < ' ' && !(e->has_lines && text[i] == '\n') ? ' ' : text[i];
    e->length = kept + length;
    e->is_new = 1;
    edit_move(e, from + length, 0);
}

int edit_key(struct edit *e, uint32_t key) {
    const uint32_t kind = key & ~KEY_SHIFT;
    const int selects = key & KEY_SHIFT, is_marked = e->cursor != e->mark && !selects;
    if (kind == '\b' || kind == KEY_DELETE) {
        if (e->cursor == e->mark)
            e->mark = next_place(e, e->cursor, kind == '\b');
        edit_put(e, "", 0);
    } else if (key >= ' ' && key < 127) {
        edit_put(e, &(char){ key }, 1);
    } else if (kind == KEY_LEFT) {
        edit_move(e, is_marked ? edit_from(e) : next_place(e, e->cursor, 1), selects);
    } else if (kind == KEY_RIGHT) {
        edit_move(e, is_marked ? edit_to(e) : next_place(e, e->cursor, 0), selects);
    } else if (kind == KEY_HOME || kind == KEY_END) {
        edit_move(e, kind == KEY_HOME ? 0 : e->length, selects);
    } else if (key == KEY_ALL) {
        e->mark = 0;
        e->cursor = e->length;
    } else {
        return 0;
    }
    return 1;
}
