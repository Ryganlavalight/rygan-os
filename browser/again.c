// Finds out which parts of the window look different now. Only these have to be painted again.
#include "draw.h"

#define WALK 50000               // about so many dots can be painted while something goes through the whole page once more

static struct dots around(struct dots a, struct dots b) {
    const int x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y;
    const int right = a.x + a.wide > b.x + b.wide ? a.x + a.wide : b.x + b.wide, bottom = a.y + a.high > b.y + b.high ? a.y + a.high : b.y + b.high;
    return (struct dots){ x, y, right - x, bottom - y };
}

static int64_t dots_in(struct dots a) { return (int64_t)a.wide * a.high; }

void parts_add(struct parts *p, struct dots at) {
    if (!at.wide || !at.high)
        return;
    int best = -1;
    int64_t least = p->count < MOST_PARTS ? WALK : INT64_MAX;
    for (int i = 0; i < p->count; i++) {  // the one that gets the fewest dots that didn't have to be in it
        const int64_t more = dots_in(around(p->items[i], at)) - dots_in(p->items[i]) - dots_in(at);
        if (more <= least)
            best = i, least = more;
    }
    if (best < 0) {
        p->items[p->count++] = at;
        return;
    }
    const struct dots both = around(p->items[best], at);
    p->items[best] = p->items[--p->count];
    parts_add(p, both);              // it may be close to others now
}

int parts_join(struct parts *p, struct dots at) {
    struct dots all = at, one = at;
    int count = 0;
    for (int i = 0; i < p->count; i++) {
        const struct dots both = dots_both(p->items[i], all);
        if (!both.wide || !both.high)
            continue;
        count++;
        one = p->items[i];
        all = around(all, one);
        p->items[i] = p->items[--p->count];
        i = -1;                      // it could touch others now
    }
    if (count)
        parts_add(p, all);
    return count > 1 || (count && memcmp(&all, &one, sizeof all));
}

static int is_same(const struct note *a, const struct note *b) {
    return a->what == b->what && !memcmp(&a->at, &b->at, sizeof a->at);
}

// The longest row of notes that are in both lists in the same order stands for what's still the same.
void notes_compare(const note_list *old, const note_list *new, struct parts *parts) {
    size_t first = 0, old_end = old->count, new_end = new->count;
    while (first < old_end && first < new_end && is_same(&old->items[first], &new->items[first]))
        first++;
    while (old_end > first && new_end > first && is_same(&old->items[old_end - 1], &new->items[new_end - 1]))
        old_end--, new_end--;
    const uint32_t old_count = old_end - first, new_count = new_end - first;
    const struct note *a = old->items + first, *b = new->items + first;
    uint32_t size = 16;
    while (size < 2 * old_count)
        size *= 2;
    // Where to look for a note: the first old one for each place in a table, and the next one with the same place. All of these start with 1.
    uint32_t *const starts = calloc(size + 2 * (size_t)old_count + 4 * (size_t)new_count + 4, sizeof *starts);
    if (!starts)
        page_failed("There isn't enough memory for that.");
    uint32_t *const next = starts + size, *const stays = next + old_count + 1, *const same = stays + old_count + 1;
    uint32_t *const before = same + new_count + 1, *const ends = before + new_count + 1, longest = 0;
    for (uint32_t i = old_count; i; i--) {
        uint32_t *start = &starts[(a[i - 1].what ^ a[i - 1].at.x ^ a[i - 1].at.y << 8) & (size - 1)];
        next[i] = *start, *start = i;
    }
    for (uint32_t i = 1; i <= new_count; i++) {
        uint32_t *old_one = &starts[(b[i - 1].what ^ b[i - 1].at.x ^ b[i - 1].at.y << 8) & (size - 1)];
        while (*old_one && !is_same(&a[*old_one - 1], &b[i - 1]))
            old_one = &next[*old_one];
        if (!(same[i] = *old_one))
            continue;
        *old_one = next[*old_one];   // each one only stands for one of the new ones
        // `ends` has the last note of the best row of each length. This one makes one of these rows longer.
        uint32_t low = 0, high = longest;
        while (low < high) {
            const uint32_t middle = (low + high) / 2;
            if (same[ends[middle]] < same[i])
                low = middle + 1;
            else
                high = middle;
        }
        before[i] = low ? ends[low - 1] : 0;
        ends[low] = i;
        longest += low == longest;
    }
    for (uint32_t i = longest ? ends[longest - 1] : 0; i; i = before[i])
        stays[same[i]] = 1, same[i] = UINT32_MAX;
    for (uint32_t i = 1; i <= new_count; i++)
        if (same[i] != UINT32_MAX)
            parts_add(parts, b[i - 1].at);
    for (uint32_t i = 1; i <= old_count; i++)
        if (!stays[i])
            parts_add(parts, a[i - 1].at);
    free(starts);
}
