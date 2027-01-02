// What every program written in Ry, RYGAN's own language, has in it: numbers, texts and lists, and all words that Ry knows, like
// say. compiler/ry.c translates Ry into C, and that C code includes this file.
//
// Ry looks after the memory itself. When there's a lot of new things, ry_clean() looks at everything that the program can still get at:
// its names and the stack. What nobody can find from there is given back. So nothing in here may hide a pointer anywhere else.
#pragma once
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <time.h>
#include <unistd.h>
#include "rygan.h"

enum { UNSET, NOTHING, TRUTH, NUMBER, TEXT, LIST };  // UNSET is for names that have no value yet, and for what's left out of a call

struct text {
    size_t length;  // in bytes. Letters like é have two
    const char *chars;
};

struct list;

typedef struct {
    int64_t kind;
    union {
        double number;  // also for a truth: 1 is yes
        struct text *text;
        struct list *list;
    };
} value;

struct list {
    size_t count, room;
    value *items;
};

// The translated program has these.
static const char ry_file[];
static value ry_shared[];          // what the names outside of functions stand for
static const size_t ry_shared_count;
static void ry_program(void);

static int ry_line;                // the one that's running
static const char *ry_top;         // where the stack starts
static int ry_has_window;
static char **ry_words;

// What goes wrong while the program runs. In a program with a window, that would close before anyone could read it, so it waits.
static _Noreturn void ry_fail(const char *what, ...) {
    char text[400];
    int size = snprintf(text, sizeof text, "%s, line %d: ", ry_file, ry_line);
    va_list more;
    va_start(more, what);
    vsnprintf(text + size, sizeof text - size, what, more);
    va_end(more);
    if (ry_has_window) {
        const int wide = columns();
        clear();
        for (int i = 0, row = 0, length = strlen(text); i < length && wide > 0; row++) {
            int end = i + wide < length ? i + wide : length;
            for (int at = end; end < length && at > i; at--)
                if (text[at] == ' ') {
                    end = at;
                    break;
                }
            char part[sizeof text] = "";
            memcpy(part, text + i, end - i);
            put_text(0, row, part, RED, BLACK);
            i = end + (text[end] == ' ');
        }
        while (wait_key() == KEY_DRAG)
            ;
    } else {
        fprintf(stderr, "%s\n", text);
    }
    exit(1);
}

// Everything that ry_clean() can give back starts with this.
struct thing {
    size_t size;
    int is_list, is_used;
};
static struct thing **ry_things;
static size_t ry_count, ry_room, ry_new, ry_limit = 4 << 20;  // ry_new is how many bytes came since the last time

static int ry_by_place(const void *a, const void *b) {
    const struct thing *const one = *(struct thing *const *)a, *const two = *(struct thing *const *)b;
    return one < two ? -1 : one > two;
}

static size_t ry_mark(uintptr_t place, struct thing **marked, size_t count) {
    size_t from = 0, to = ry_count;
    while (from < to) {
        const size_t middle = (from + to) / 2;
        if ((uintptr_t)ry_things[middle] <= place)
            from = middle + 1;
        else
            to = middle;
    }
    if (!from || place >= (uintptr_t)ry_things[from - 1] + ry_things[from - 1]->size || ry_things[from - 1]->is_used)
        return count;
    ry_things[from - 1]->is_used = 1;
    marked[count] = ry_things[from - 1];
    return count + 1;
}

static void ry_clean(void) {
    jmp_buf registers;
    size_t count = 0, kept = 0, size = 0;
    struct thing **marked = malloc((ry_count + 1) * sizeof *marked);
    if (!marked)
        return;
    setjmp(registers);
    qsort(ry_things, ry_count, sizeof *ry_things, ry_by_place);
    for (const uintptr_t *at = (const uintptr_t *)((uintptr_t)&registers / 8 * 8); (const char *)at < ry_top; at++)
        count = ry_mark(*at, marked, count);
    for (size_t i = 0; i < ry_shared_count; i++)
        count = ry_mark((uintptr_t)ry_shared[i].text, marked, count);
    while (count) {
        const struct thing *thing = marked[--count];
        const struct list *list = (const struct list *)(thing + 1);
        for (size_t i = 0; thing->is_list && i < list->count; i++)
            if (list->items[i].kind >= TEXT)
                count = ry_mark((uintptr_t)list->items[i].text, marked, count);
    }
    for (size_t i = 0; i < ry_count; i++) {
        struct thing *thing = ry_things[i];
        struct list *list = (struct list *)(thing + 1);
        if (thing->is_used) {
            thing->is_used = 0;
            size += thing->size + (thing->is_list ? list->room * sizeof(value) : 0);
            ry_things[kept++] = thing;
            continue;
        }
        if (thing->is_list)
            free(list->items);
        free(thing);
    }
    ry_count = kept;
    ry_new = 0;
    ry_limit = size > 4 << 20 ? size : 4 << 20;
    free(marked);
}

static _Noreturn void ry_full(void) {
    ry_fail("there isn't enough memory for this.");
}

static void *ry_take(size_t size, int is_list) {
    if (ry_new > ry_limit)
        ry_clean();
    if (ry_count == ry_room) {
        struct thing **more = realloc(ry_things, (ry_room * 2 + 1000) * sizeof *more);
        if (!more)
            ry_full();
        ry_things = more;
        ry_room = ry_room * 2 + 1000;
    }
    struct thing *thing = malloc(sizeof *thing + size);
    if (!thing) {
        ry_clean();
        thing = malloc(sizeof *thing + size);
    }
    if (!thing)
        ry_full();
    *thing = (struct thing){ .size = sizeof *thing + size, .is_list = is_list };
    ry_new += thing->size + 32;  // the C library needs some, too
    ry_things[ry_count++] = thing;
    return thing + 1;
}

static value ry_number(double number) {
    return (value){ .kind = NUMBER, .number = number };
}

static value ry_truth(int is) {
    return (value){ .kind = TRUTH, .number = is != 0 };
}

static value ry_nothing(void) {
    return (value){ .kind = NOTHING };
}

static value ry_constant(struct text *text) {
    return (value){ .kind = TEXT, .text = text };
}

// A new text with room for this many bytes, and where they go.
static value ry_room_for(size_t length, char **chars) {
    struct text *text = ry_take(sizeof *text + length + 1, 0);
    *chars = (char *)(text + 1);
    (*chars)[length] = 0;
    text->length = length;
    text->chars = *chars;
    return ry_constant(text);
}

static value ry_text(const char *from, size_t length) {
    char *chars;
    const value text = ry_room_for(length, &chars);
    memcpy(chars, from, length);
    return text;
}

static value ry_word(const char *from) {
    return ry_text(from, strlen(from));
}

static value ry_new_list(void) {
    struct list *list = ry_take(sizeof *list, 1);
    *list = (struct list){ 0 };
    return (value){ .kind = LIST, .list = list };
}

static void ry_push(value to, value item) {
    struct list *list = to.list;
    if (list->count == list->room) {
        const size_t room = list->room * 2 + 4;
        value *items = realloc(list->items, room * sizeof *items);
        if (!items)
            ry_full();
        ry_new += (room - list->room) * sizeof *items;
        list->items = items;
        list->room = room;
    }
    list->items[list->count++] = item;
}

static value ry_list(size_t count, const value *items) {
    const value list = ry_new_list();
    for (size_t i = 0; i < count; i++)
        ry_push(list, items[i]);
    return list;
}

static const char *ry_kind(value v) {
    static const char *const kinds[] = { "nothing", "nothing", "yes or no", "a number", "a text", "a list" };
    return kinds[v.kind];
}

// Turns anything into a text.
#define DEEPEST 20  // a list can be in itself
static value ry_join(value list, const char *between, size_t size, int depth);
static value ry_as_text(value v, int depth) {
    char text[40];
    switch (v.kind) {
    case TEXT:
        return v;
    case TRUTH:
        return ry_word(v.number ? "yes" : "no");
    case NUMBER:
        if (isnan(v.number) || isinf(v.number))
            return ry_word(isnan(v.number) ? "not a number" : v.number < 0 ? "-endless" : "endless");
        if (fabs(v.number) < 1e15 && v.number == (int64_t)v.number)  // much faster, and it knows no -0
            snprintf(text, sizeof text, "%lld", (long long)v.number);
        else
            snprintf(text, sizeof text, "%.10g", v.number);
        return ry_word(text);
    case LIST:
        return depth > DEEPEST ? ry_word("...") : ry_join(v, ", ", 2, depth + 1);
    default:
        return ry_word("nothing");
    }
}

static value ry_join(value list, const char *between, size_t size, int depth) {
    size_t length = 0;
    const value parts = ry_new_list();
    for (size_t i = 0; i < list.list->count; i++) {
        value part = ry_as_text(list.list->items[i], depth);
        if (depth && list.list->items[i].kind == LIST) {  // a list in a list
            char *chars;
            const value inner = part;
            part = ry_room_for(inner.text->length + 2, &chars);
            chars[0] = '[';
            memcpy(chars + 1, inner.text->chars, inner.text->length);
            chars[inner.text->length + 1] = ']';
        }
        ry_push(parts, part);
        length += part.text->length + (i ? size : 0);
        if (length > 1 << 30)
            ry_full();
    }
    char *chars;
    const value all = ry_room_for(length, &chars);
    for (size_t i = 0; i < parts.list->count; i++) {
        const struct text *part = parts.list->items[i].text;
        if (i) {
            memcpy(chars, between, size);
            chars += size;
        }
        memcpy(chars, part->chars, part->length);
        chars += part->length;
    }
    return all;
}

// A text with {names} in it.
static value ry_fill_in(size_t count, const value *parts) {
    return ry_join(ry_list(count, parts), "", 0, 0);
}

// What a value looks like in a message about a mistake: short, and a text has quotes.
static const char *ry_show(value v) {
    static char shown[2][60];
    static int next;
    char *to = shown[next = !next];
    const value text = ry_as_text(v, 0);
    int length = text.text->length > 30 ? 30 : text.text->length;
    while (length && (text.text->chars[length] & 0xc0) == 0x80)
        length--;
    snprintf(to, sizeof *shown, v.kind == TEXT ? "\"%.*s%s\"" : "%.*s%s", length, text.text->chars,
             (size_t)length < text.text->length ? "..." : "");
    return to;
}

static value ry_use(value v, const char *name) {
    if (v.kind == UNSET)
        ry_fail("%s has no value yet.", name);
    return v;
}

static double ry_get_number(value v, const char *what) {
    if (v.kind != NUMBER)
        ry_fail("%s needs a number, but this is %s: %s%s", what, ry_kind(v), ry_show(v), v.kind == TEXT ? ". number() makes one from it." : "");
    return v.number;
}

static int ry_get_whole(value v, const char *what) {
    const double number = ry_get_number(v, what);
    return number > 1e9 ? 1000000000 : number > -1e9 ? (int)floor(number) : -1000000000;
}

static struct text *ry_get_text(value v, const char *what) {
    if (v.kind == LIST || v.kind <= NOTHING)
        ry_fail("%s needs a text, but this is %s.", what, ry_kind(v));
    return ry_as_text(v, 0).text;
}

static struct list *ry_get_list(value v, const char *what) {
    if (v.kind != LIST)
        ry_fail("%s needs a list, but this is %s: %s", what, ry_kind(v), ry_show(v));
    return v.list;
}

static int ry_is(value v) {  // for if, while, and, or, not
    if (v.kind != TRUTH)
        ry_fail("this needs yes or no, but it's %s: %s", ry_kind(v), ry_show(v));
    return v.number != 0;
}

// Calculating
static value ry_add(value a, value b) {
    if (a.kind == NUMBER && b.kind == NUMBER)
        return ry_number(a.number + b.number);
    if (a.kind == LIST && b.kind == LIST) {
        const value both = ry_list(a.list->count, a.list->items);
        for (size_t i = 0, count = b.list->count; i < count; i++)
            ry_push(both, b.list->items[i]);
        return both;
    }
    if (a.kind != TEXT && b.kind != TEXT)
        ry_fail("+ doesn't work with %s and %s.", ry_kind(a), ry_kind(b));
    return ry_fill_in(2, (const value[]){ a, b });
}

static void ry_check(value a, value b, const char *what) {
    if (a.kind != NUMBER || b.kind != NUMBER) {
        const value wrong = a.kind == NUMBER ? b : a;
        ry_fail("%s only works with numbers, but this is %s: %s%s", what, ry_kind(wrong), ry_show(wrong),
                wrong.kind == TEXT ? ". number() makes one from it." : "");
    }
}

static value ry_subtract(value a, value b) {
    ry_check(a, b, "-");
    return ry_number(a.number - b.number);
}

static value ry_multiply(value a, value b) {
    ry_check(a, b, "*");
    return ry_number(a.number * b.number);
}

static value ry_divide(value a, value b) {
    ry_check(a, b, "/");
    if (!b.number)
        ry_fail("nobody can divide by 0.");
    return ry_number(a.number / b.number);
}

static value ry_mod(value a, value b) {
    ry_check(a, b, "mod");
    if (!b.number)
        ry_fail("nobody can divide by 0.");
    return ry_number(a.number - b.number * floor(a.number / b.number));
}

// Comparing. The text "5" is the same as the number 5, because that's what someone types.
static int ry_same(value a, value b, int depth) {
    if (a.kind == LIST && b.kind == LIST) {
        int is_same = a.list->count == b.list->count;
        for (size_t i = 0; is_same && a.list != b.list && i < a.list->count && depth < DEEPEST; i++)
            is_same = ry_same(a.list->items[i], b.list->items[i], depth + 1);
        return is_same;
    }
    if (a.kind == b.kind && a.kind != TEXT)
        return a.kind == NOTHING || a.number == b.number;
    if ((a.kind != TEXT && a.kind != NUMBER) || (b.kind != TEXT && b.kind != NUMBER))
        return 0;
    const struct text *one = ry_as_text(a, 0).text, *two = ry_as_text(b, 0).text;
    return one->length == two->length && !memcmp(one->chars, two->chars, one->length);
}

static value ry_equal(value a, value b) {
    return ry_truth(ry_same(a, b, 0));
}

static int ry_order(value a, value b) {  // below 0 if a comes first
    if (a.kind == NUMBER && b.kind == NUMBER)
        return (a.number > b.number) - (a.number < b.number);
    const struct text *one = a.text, *two = b.text;
    const size_t length = one->length < two->length ? one->length : two->length;
    for (size_t i = 0; i < length; i++) {  // capitals don't matter, unless that's the only difference
        const int difference = tolower((unsigned char)one->chars[i]) - tolower((unsigned char)two->chars[i]);
        if (difference)
            return difference;
    }
    const int difference = memcmp(one->chars, two->chars, length);
    return one->length == two->length ? difference : one->length < two->length ? -1 : 1;
}

static int ry_compare(value a, value b, const char *what) {
    if (a.kind != b.kind || (a.kind != NUMBER && a.kind != TEXT))
        ry_fail("%s can't compare %s with %s.%s", what, ry_kind(a), ry_kind(b),
                (a.kind == NUMBER && b.kind == TEXT) || (a.kind == TEXT && b.kind == NUMBER) ? " number() makes a number from a text." : "");
    return ry_order(a, b);
}

// Lists, and the letters of texts
static size_t ry_length_of(const struct text *text) {
    size_t count = 0;
    for (size_t i = 0; i < text->length; i++)
        count += (text->chars[i] & 0xc0) != 0x80;
    return count;
}

static size_t ry_place_of(const struct text *text, size_t number) {  // where this letter starts. They count from 0 here
    size_t at = 0;
    while (at < text->length && (number || (text->chars[at] & 0xc0) == 0x80))
        number -= (text->chars[at++] & 0xc0) != 0x80 && number;
    return at;
}

static value ry_length(value v) {
    return ry_number(v.kind == LIST ? v.list->count : ry_length_of(ry_get_text(v, "length()")));
}

static size_t ry_find_place(size_t count, value number, const char *what) {  // from 0 on
    const double at = ry_get_number(number, "the place in [ ]");
    if (at != floor(at))
        ry_fail("there's no number %s in %s. It has to be a whole number.", ry_show(number), what);
    if (at < 1)
        ry_fail("there's no number %s in %s. The first one is number 1.", ry_show(number), what);
    if (!count)
        ry_fail("there's no number %s in %s, because it's empty.", ry_show(number), what);
    if (at > count)
        ry_fail("there's no number %s in %s, because it only has %zu.", ry_show(number), what, count);
    return at - 1;
}

static value ry_part(value v, value from, value to);
static value ry_at(value v, value number) {
    if (v.kind == LIST)
        return v.list->items[ry_find_place(v.list->count, number, "this list")];
    if (v.kind != TEXT)
        ry_fail("[ ] only works with a list or a text, but this is %s: %s", ry_kind(v), ry_show(v));
    ry_find_place(ry_length_of(v.text), number, "this text");
    return ry_part(v, number, number);
}

static void ry_set(value v, value number, value to) {
    if (v.kind != LIST)
        ry_fail("only a list can change like that, but this is %s: %s", ry_kind(v), ry_show(v));
    v.list->items[ry_find_place(v.list->count, number, "this list")] = to;
}

static void ry_add_to(value item, value list) {
    ry_get_list(list, "add");
    ry_push(list, item);
}

static void ry_remove_from(value number, value v) {
    struct list *list = ry_get_list(v, "remove");
    const size_t at = ry_find_place(list->count, number, "this list");
    memmove(list->items + at, list->items + at + 1, (list->count - at - 1) * sizeof *list->items);
    list->count--;
}

static value ry_part(value v, value from, value to) {
    const int first = ry_get_whole(from, "part()"), last = to.kind == UNSET ? 1000000000 : ry_get_whole(to, "part()");
    const size_t start = first < 1 ? 0 : first - 1, end = last < 1 ? 0 : last;
    if (v.kind == LIST) {
        const size_t most = end < v.list->count ? end : v.list->count;
        return start < most ? ry_list(most - start, v.list->items + start) : ry_new_list();
    }
    const struct text *text = ry_get_text(v, "part()");
    const size_t at = ry_place_of(text, start), stop = ry_place_of(text, end);
    return ry_text(text->chars + at, stop > at ? stop - at : 0);
}

static value ry_letters(value v) {  // what "for each" goes through
    if (v.kind == LIST)
        return v;
    if (v.kind != TEXT)
        ry_fail("for each needs a list or a text, but this is %s: %s", ry_kind(v), ry_show(v));
    const value list = ry_new_list();
    for (size_t at = 0, next; at < v.text->length; at = next) {
        for (next = at + 1; next < v.text->length && (v.text->chars[next] & 0xc0) == 0x80;)
            next++;
        ry_push(list, ry_text(v.text->chars + at, next - at));
    }
    return list;
}

static const char *ry_search(const struct text *in, size_t at, const struct text *what) {
    return at <= in->length ? memmem(in->chars + at, in->length - at, what->chars, what->length) : NULL;
}

static value ry_find(value in, value what) {  // the first place, or 0
    if (in.kind == LIST) {
        for (size_t i = 0; i < in.list->count; i++)
            if (ry_same(in.list->items[i], what, 0))
                return ry_number(i + 1);
        return ry_number(0);
    }
    const struct text *text = ry_get_text(in, "find()"), *wanted = ry_get_text(what, "find()");
    const char *found = ry_search(text, 0, wanted);
    return ry_number(found ? ry_length_of(&(struct text){ found - text->chars, text->chars }) + 1 : 0);
}

static value ry_in(value what, value in) {
    return ry_truth(ry_find(in, what).number);
}

static value ry_copy(value v) {
    return v.kind == LIST ? ry_list(v.list->count, v.list->items) : v;
}

static int ry_for_sort(const void *a, const void *b) {
    return ry_order(*(const value *)a, *(const value *)b);
}

static value ry_sort(value v) {
    const struct list *list = ry_get_list(v, "sort()");
    for (size_t i = 0; i < list->count; i++)
        if (list->items[i].kind != list->items[0].kind || (list->items[i].kind != NUMBER && list->items[i].kind != TEXT))
            ry_fail("sort() needs only numbers or only texts in the list.");
    const value sorted = ry_copy(v);
    if (list->count)
        qsort(sorted.list->items, sorted.list->count, sizeof(value), ry_for_sort);
    return sorted;
}

static value ry_reverse(value v) {
    const value from = ry_letters(v), to = ry_new_list();
    for (size_t i = from.list->count; i; i--)
        ry_push(to, from.list->items[i - 1]);
    return v.kind == LIST ? to : ry_join(to, "", 0, 0);
}

// Texts
static value ry_to_text(value v) {
    return ry_as_text(v, 0);
}

static value ry_to_number(value v) {  // nothing if it isn't one
    if (v.kind == NUMBER)
        return v;
    if (v.kind != TEXT)
        return ry_nothing();
    const char *at = v.text->chars, *const end = at + v.text->length;
    while (at < end && isspace((unsigned char)*at))
        at++;
    char *after;
    const char *digits = at + (at < end && (*at == '-' || *at == '+'));
    if (digits == end || (!isdigit((unsigned char)*digits) && *digits != '.') || tolower((unsigned char)digits[1]) == 'x')
        return ry_nothing();
    const double number = strtod(at, &after);
    const int is_number = after > at;
    while (after < end && isspace((unsigned char)*after))
        after++;
    return is_number && after == end ? ry_number(number) : ry_nothing();
}

static value ry_change(value v, const char *what, int (*change)(int)) {
    const struct text *text = ry_get_text(v, what);
    char *chars;
    const value changed = ry_room_for(text->length, &chars);
    for (size_t i = 0; i < text->length; i++)
        chars[i] = text->chars[i] & 0x80 ? text->chars[i] : change(text->chars[i]);
    return changed;
}

static value ry_upper(value v) {
    return ry_change(v, "upper()", toupper);
}

static value ry_lower(value v) {
    return ry_change(v, "lower()", tolower);
}

static value ry_trim(value v) {
    const struct text *text = ry_get_text(v, "trim()");
    size_t from = 0, to = text->length;
    while (from < to && isspace((unsigned char)text->chars[from]))
        from++;
    while (to > from && isspace((unsigned char)text->chars[to - 1]))
        to--;
    return ry_text(text->chars + from, to - from);
}

static value ry_split(value v, value by) {
    const struct text *text = ry_get_text(v, "split()"), *between = by.kind == UNSET ? &(struct text){ 1, " " } : ry_get_text(by, "split()");
    const value parts = ry_new_list();
    size_t at = 0;
    if (!between->length)
        return ry_letters(ry_to_text(v));
    for (const char *found; (found = ry_search(text, at, between)); at = found - text->chars + between->length)
        ry_push(parts, ry_text(text->chars + at, found - text->chars - at));
    ry_push(parts, ry_text(text->chars + at, text->length - at));
    return parts;
}

static value ry_join_list(value v, value between) {
    const struct text *text = between.kind == UNSET ? &(struct text){ 0, "" } : ry_get_text(between, "join()");
    ry_get_list(v, "join()");
    return ry_join(v, text->chars, text->length, 0);
}

static value ry_replace(value v, value what, value with) {
    ry_get_text(v, "replace()");
    if (!ry_get_text(what, "replace()")->length)
        return v;
    return ry_join_list(ry_split(v, what), ry_to_text(with));
}

// Numbers
static value ry_round(value v, value digits) {
    const double number = ry_get_number(v, "round()");
    int places = digits.kind == UNSET ? 0 : ry_get_whole(digits, "round()");
    places = places < 0 ? 0 : places > 10 ? 10 : places;
    const double scale = pow(10, places);
    return ry_number(fabs(number) < 1e15 ? round(number * scale) / scale : number);
}

static value ry_decimals(value v, value digits) {  // a text with exactly so many digits behind the point, like 7.50
    const int places = ry_get_whole(digits, "decimals()");
    char text[400];
    snprintf(text, sizeof text, "%.*f", places < 0 ? 0 : places > 10 ? 10 : places, ry_get_number(v, "decimals()"));
    return ry_word(text);
}

static value ry_round_down(value v) {
    return ry_number(floor(ry_get_number(v, "round_down()")));
}

static value ry_round_up(value v) {
    return ry_number(ceil(ry_get_number(v, "round_up()")));
}

static value ry_abs(value v) {
    return ry_number(fabs(ry_get_number(v, "abs()")));
}

static value ry_root(value v) {
    if (ry_get_number(v, "root()") < 0)
        ry_fail("there's no root of a number below 0.");
    return ry_number(sqrt(v.number));
}

static value ry_power(value v, value by) {
    return ry_number(pow(ry_get_number(v, "power()"), ry_get_number(by, "power()")));
}

static value ry_sin(value v) {  // of degrees
    return ry_number(sin(ry_get_number(v, "sin()") * M_PI / 180));
}

static value ry_cos(value v) {
    return ry_number(cos(ry_get_number(v, "cos()") * M_PI / 180));
}

static value ry_best(value a, value b, const char *what, int is_max) {  // of two numbers, or of a list
    const value list = b.kind == UNSET ? a : ry_list(2, (const value[]){ a, b });
    if (!ry_get_list(list, what)->count)
        ry_fail("%s needs at least one number.", what);
    double best = ry_get_number(list.list->items[0], what);
    for (size_t i = 1; i < list.list->count; i++) {
        const double next = ry_get_number(list.list->items[i], what);
        best = (next > best) == is_max ? next : best;
    }
    return ry_number(best);
}

static value ry_min(value a, value b) {
    return ry_best(a, b, "min()", 0);
}

static value ry_max(value a, value b) {
    return ry_best(a, b, "max()", 1);
}

static value ry_random(value from, value to) {  // a whole number, both ends count. Or something from a list
    if (to.kind == UNSET && from.kind == LIST) {
        if (!from.list->count)
            ry_fail("random() can't take anything from an empty list.");
        return from.list->items[(size_t)(random() / (RAND_MAX + 1.0) * from.list->count)];
    }
    const double first = to.kind == UNSET ? 1 : ceil(ry_get_number(from, "random()"));
    const double last = floor(ry_get_number(to.kind == UNSET ? from : to, "random()"));
    if (first > last)
        ry_fail("random() needs the smaller number first.");
    return ry_number(first + floor((random() + random() / (RAND_MAX + 1.0)) / (RAND_MAX + 1.0) * (last - first + 1)));
}

// Talking
static value ry_say(value list) {
    const value text = ry_join(list, " ", 1, 0);
    fwrite(text.text->chars, 1, text.text->length, stdout);
    putchar('\n');
    fflush(stdout);
    return ry_nothing();
}

static value ry_ask(value question) {
    char *line = NULL;
    size_t room = 0;
    if (question.kind != UNSET) {
        const struct text *text = ry_get_text(question, "ask()");
        fwrite(text->chars, 1, text->length, stdout);
        fflush(stdout);
    }
    ssize_t length = getline(&line, &room, stdin);
    if (length < 0)  // nobody is there to answer
        exit(0);
    while (length && (line[length - 1] == '\n' || line[length - 1] == '\r'))
        length--;
    const value answer = ry_text(line, length);
    free(line);
    return answer;
}

static value ry_ask_number(value question) {
    for (;;) {
        const value number = ry_to_number(ry_ask(question));
        if (number.kind == NUMBER)
            return number;
        printf("Please type a number.\n");
    }
}

static value ry_get_words(void) {
    const value words = ry_new_list();
    for (char **word = ry_words; *word; word++)
        ry_push(words, ry_word(*word));
    return words;
}

// Time
static value ry_wait(value seconds) {
    const double time = ry_get_number(seconds, "wait");
    if (time > 0)
        nanosleep(&(struct timespec){ time < 1e9 ? time : 1e9, time < 1e9 ? (time - floor(time)) * 999999999 : 0 }, NULL);
    return ry_nothing();
}

static value ry_seconds(void) {  // for measuring how long something takes
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return ry_number(time.tv_sec + time.tv_nsec / 1e9);
}

static value ry_clock(const char *how) {
    char text[40];
    const time_t now = time(NULL);
    return ry_text(text, strftime(text, sizeof text, how, localtime(&now)));
}

static value ry_time(void) {
    return ry_clock("%H:%M:%S");
}

static value ry_date(void) {
    return ry_clock("%Y-%m-%d");
}

static value ry_weekday(void) {
    return ry_clock("%A");
}

// Files. RYGAN only lets a program at those that someone names behind it or types in its window, and at a folder of its own.
static _Noreturn void ry_no_file(const struct text *name, const char *what) {
    const char *const program = strrchr(ry_file, '/') ? strrchr(ry_file, '/') + 1 : ry_file;
    const char *const file = strrchr(name->chars, '/') ? strrchr(name->chars, '/') + 1 : name->chars;
    ry_fail("I can't %s %.60s. Name it when you start the program (run %.40s %.60s), or take the program's own folder (saves/%.*s/%.40s).",
            what, name->chars, ry_file, name->chars, (int)strlen(program) - 3, program, file);
}

static value ry_read_file(value name) {  // nothing if there's no such file
    const struct text *file = ry_get_text(name, "read_file()");
    char *text = NULL;
    size_t size = 0, got;
    FILE *from = fopen(file->chars, "r");
    if (!from && errno == ENOENT)
        return ry_nothing();
    if (!from)
        ry_no_file(file, "read");
    do {
        char *more = realloc(text, size + (1 << 16));
        if (!more)
            ry_full();
        text = more;
        got = fread(text + size, 1, 1 << 16, from);
        size += got;
    } while (got);
    fclose(from);
    const value all = ry_text(text, size);
    free(text);
    return all;
}

static value ry_save(value name, value content, const char *what, const char *how) {
    const struct text *file = ry_get_text(name, what), *text = ry_to_text(content).text;
    FILE *to = fopen(file->chars, how);
    if (!to)
        ry_no_file(file, "write into");
    const int is_short = fwrite(text->chars, 1, text->length, to) < text->length;
    if (fclose(to) || is_short)
        ry_fail("%.60s can't be saved. The disk may be full.", file->chars);
    return ry_nothing();
}

static value ry_write_file(value name, value content) {
    return ry_save(name, content, "write_file", "w");
}

static value ry_add_to_file(value name, value content) {
    return ry_save(name, content, "add_to_file", "a");
}

// Windows. Places count from 1 here, like in lists.
static struct {
    int column, row;
    char text[60];
} ry_buttons[sizeof rygan_buttons / sizeof *rygan_buttons];

static void ry_check_window(const char *what) {
    if (!ry_has_window)
        ry_fail("%s needs a window. Open one first, like: window \"My app\", 40, 12", what);
}

static int ry_within(value v, const char *what) {  // a place. Far outside of the window is as good as just outside
    const int at = ry_get_whole(v, what);
    return at < -1000 ? -1000 : at > 1000 ? 1000 : at;
}

static uint32_t ry_get_color(value v, const char *what, uint32_t usual) {
    return v.kind == UNSET ? usual : (uint32_t)ry_get_number(v, what) & 0xffffff;
}

static value ry_window(value name, value wide, value high) {
    const int columns = ry_within(wide, "window"), rows = ry_within(high, "window");
    if (columns < 1 || rows < 1)
        ry_fail("a window has to be at least 1 wide and 1 high.");
    window(ry_get_text(name, "window")->chars, columns, rows);
    ry_has_window = 1;
    return ry_nothing();
}

static value ry_columns(void) {
    return ry_number(columns());
}

static value ry_rows(void) {
    return ry_number(rows());
}

static value ry_clear(void) {
    clear();
    return ry_nothing();
}

static value ry_put(value column, value row, value text, value color, value behind) {
    ry_check_window("put");
    const int x = ry_within(column, "put") - 1, y = ry_within(row, "put") - 1;
    const struct text *what = ry_to_text(text).text;
    const size_t cut = x < 0 ? ry_place_of(what, -x) : 0;  // what's left of the window
    if (y >= 0)
        put_text(x < 0 ? 0 : x, y, what->chars + cut, ry_get_color(color, "put", WHITE), ry_get_color(behind, "put", BLACK));
    return ry_nothing();
}

static value ry_fill(value column, value row, value wide, value high, value color) {
    ry_check_window("fill");
    int x = ry_within(column, "fill") - 1, y = ry_within(row, "fill") - 1;
    int right = x + ry_within(wide, "fill"), below = y + ry_within(high, "fill");
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    right = right < columns() ? right : columns();
    below = below < rows() ? below : rows();
    fill(x, y, right - x, below - y, ry_get_color(color, "fill", BLACK));
    return ry_nothing();
}

static value ry_button(value column, value row, value wide, value high, value text, value color) {
    ry_check_window("button");
    const int x = ry_within(column, "button") - 1, y = ry_within(row, "button") - 1;
    const int across = ry_within(wide, "button"), down = ry_within(high, "button");
    const struct text *what = ry_get_text(text, "button");
    if (x < 0 || y < 0 || across < 1 || down < 1)
        ry_fail("a button has to be inside of the window.");
    if (what->length >= sizeof ry_buttons->text)
        ry_fail("this is too long for a button: %s", ry_show(text));
    button(x, y, across, down, what->chars, 1, ry_get_color(color, "button", DARK));
    for (int i = 0; i < rygan_button_count; i++)
        if (rygan_buttons[i].column == x && rygan_buttons[i].row == y)
            memcpy(ry_buttons[i].text, what->chars, what->length + 1);
    return ry_nothing();
}

static const struct {
    unsigned char key;
    const char *name;
} ry_keys[] = {
    { KEY_UP, "up" }, { KEY_DOWN, "down" }, { KEY_LEFT, "left" }, { KEY_RIGHT, "right" }, { '\n', "enter" }, { ' ', "space" },
    { '\b', "backspace" }, { '\t', "tab" }, { KEY_ESCAPE, "esc" }, { KEY_DELETE, "delete" }, { KEY_HOME, "home" }, { KEY_END, "end" },
    { KEY_PAGE_UP, "page up" }, { KEY_PAGE_DOWN, "page down" }, { KEY_CLICK, "click" }, { KEY_DRAG, "drag" },
    { KEY_WHEEL_UP, "wheel up" }, { KEY_WHEEL_DOWN, "wheel down" }, { KEY_F5, "f5" },
    { HELD_SHIFT, "shift" }, { HELD_CONTROL, "ctrl" }, { HELD_ALT, "alt" },  // only for held()
};
#define RY_KEYS (sizeof ry_keys / sizeof *ry_keys)

// The next key, or the words on the button that someone has clicked on. Nothing if there's none.
static value ry_key(void) {
    const int was_pressed = rygan_pressed;
    rygan_pressed = 0;
    unsigned char key_now = key();
    if (rygan_pressed)
        for (int i = 0; i < rygan_button_count; i++)
            if (mouse_column >= rygan_buttons[i].column && mouse_column < rygan_buttons[i].column + rygan_buttons[i].wide
                && mouse_row >= rygan_buttons[i].row && mouse_row < rygan_buttons[i].row + rygan_buttons[i].high)
                return ry_word(ry_buttons[i].text);
    if (key_now != KEY_CLICK)
        rygan_pressed = was_pressed;  // until the next click, the mouse only drags what began on a button
    if (!key_now || (key_now == KEY_DRAG && was_pressed))
        return ry_nothing();
    if (key_now > KEY_SHIFT && key_now < KEY_SHIFT + ' ')  // the arrows together with Shift
        key_now -= KEY_SHIFT;
    for (size_t i = 0; i < RY_KEYS; i++)
        if (ry_keys[i].key == key_now)
            return ry_word(ry_keys[i].name);
    return key_now > ' ' && key_now < 0x7f ? ry_text((const char *)&key_now, 1) : ry_nothing();
}

static value ry_wait_key(void) {
    value next;
    while ((next = ry_key()).kind == NOTHING)
        ask(ASK_SLEEP, 1, 0, 0, 0);
    return next;
}

static value ry_held(value name) {
    const struct text *text = ry_get_text(name, "held()");
    for (size_t i = 0; i < RY_KEYS; i++)
        if (!strcmp(ry_keys[i].name, text->chars))
            return ry_truth(is_held(ry_keys[i].key));
    if (text->length != 1 || text->chars[0] & 0x80)
        ry_fail("there's no key with the name %s.", ry_show(name));
    return ry_truth(is_held(tolower((unsigned char)*text->chars)));
}

static value ry_mouse_column(void) {
    return ry_number(mouse_column + 1);
}

static value ry_mouse_row(void) {
    return ry_number(mouse_row + 1);
}

static value ry_color(value red, value green, value blue) {
    uint32_t color = 0;
    const value parts[] = { red, green, blue };
    for (int i = 0; i < 3; i++) {
        const int part = ry_get_whole(parts[i], "color()");
        color = color << 8 | (part < 0 ? 0 : part > 255 ? 255 : part);
    }
    return ry_number(color);
}

static value ry_sound(value tone, value seconds) {  // the tone is how often it swings in a second: 440 is an A
    int16_t samples[2 * 1024];
    const double swings = ry_get_number(tone, "sound"), time = ry_get_number(seconds, "sound");
    const int total = time > 0 ? (time < 60 ? time : 60) * SOUND_RATE : 0;
    for (int at = 0, taken; at < total; at += taken) {
        int count = 0;
        for (; count < 1024 && at + count < total; count++) {
            const int left = total - at - count, edge = at + count < left ? at + count : left;  // it starts and ends softly, or it clicks
            samples[2 * count] = samples[2 * count + 1] =
                sin(2 * M_PI * fmod((at + count) * swings / SOUND_RATE, 1)) * 8000 * (edge < 200 ? edge / 200.0 : 1);
        }
        taken = play_sound(samples, count);
        if (taken < 0)  // no sound card
            break;
        if (taken < count)
            ask(ASK_SLEEP, 1, 0, 0, 0);
    }
    return ry_nothing();
}

// Called at the start of every function. It returns the line that goes on afterwards.
static int ry_enter(void) {
    const int line = ry_line;
    if (ry_top - (const char *)&line > 700000)
        ry_fail("this function calls itself again and again, without an end.");
    return line;
}

static value ry_leave(int line, value v) {
    ry_line = line;
    return v;
}

int main(int count, char **words) {
    const char here = 0;
    ry_top = &here;
    ry_words = words + (count > 0);
    srandom(*(const unsigned *)getauxval(AT_RANDOM) ^ time(NULL));
    ry_program();
    return 0;
}
