// Fonts that can have any weight. They have one outline for each letter, and for each axis, like the weight, how far the points
// move until its end. Each version of such a font is somewhere between -1 and 1 on every axis, and 0 is the outline as it is.
#include "font.h"

static float part(const struct font *f, uint32_t at) { return s16(f, at) / 16384.0f; }
static float fixed(const struct font *f, uint32_t at) { return (int32_t)u32(f, at) / 65536.0f; }

void vary_read(struct font *f) {
    const uint32_t axes = font_table(f, "fvar");
    f->axis_count = axes && font_table(f, "gvar") && u16(f, axes + 10) == 20 && u16(f, axes + 8) <= MOST_AXES ? u16(f, axes + 8) : 0;
}

int vary_has(const struct font *f, uint32_t name) {
    const uint32_t axes = font_table(f, "fvar"), first = axes + u16(f, axes + 4);
    for (int i = 0; i < f->axis_count; i++)
        if (u32(f, first + 20 * i) == name)
            return 1;
    return 0;
}

// Some fonts bend their axes: half of the way in numbers isn't half of the way for the points.
static float bent(const struct font *f, int axis, float place) {
    uint32_t at = font_table(f, "avar");
    if (!at)
        return place;
    for (at += 8; axis--; at += 2 + 4 * u16(f, at))
        ;
    const uint32_t count = u16(f, at);
    for (uint32_t i = 0; i < count; i++) {
        const float from = part(f, at + 2 + 4 * i), to = part(f, at + 4 + 4 * i);
        if (place > from)
            continue;
        if (!i || place == from)
            return to + (place - from);
        const float last = part(f, at + 4 * i - 2), last_to = part(f, at + 4 * i);
        return from > last ? last_to + (place - last) / (from - last) * (to - last_to) : to;
    }
    return place;
}

void vary_set(struct font *f, uint32_t name, float value) {
    const uint32_t axes = font_table(f, "fvar"), first = axes + u16(f, axes + 4);
    for (int i = 0; i < f->axis_count; i++) {
        const uint32_t at = first + 20 * i;
        const float least = fixed(f, at + 4), usual = fixed(f, at + 8), most = fixed(f, at + 12);
        if (u32(f, at) != name)
            continue;
        value = max2(least, min2(value, most));
        const float place = value < usual ? (value - usual) / (usual - least) : value > usual ? (value - usual) / (most - usual) : 0;
        f->places[i] = roundf(bent(f, i, place) * 16384) / 16384;
    }
}

// How much of a change counts here. It starts somewhere on the axis, is all there at its peak, and ends somewhere else.
static float share_of(float place, float start, float peak, float end) {
    if (!peak || place == peak || start > peak || peak > end || (start < 0 && end > 0))
        return 1;
    if (place <= start || place >= end)
        return 0;
    return place < peak ? (place - start) / (peak - start) : (end - place) / (end - peak);
}

// Numbers that change: there's a list of regions on the axes, and a row for each number says how much it changes in some of them.
static float change_in(const struct font *f, uint32_t store, uint32_t outer, uint32_t inner) {
    const uint32_t regions = store + u32(f, store + 2), data = store + u32(f, store + 8 + 4 * outer), count = u16(f, data + 4);
    const uint32_t wide = u16(f, data + 2) & 0x7fff, size = u16(f, data + 2) & 0x8000 ? 2 : 1, axes = u16(f, regions);
    if (outer >= u16(f, store + 6) || inner >= u16(f, data))
        return 0;
    float sum = 0;
    uint32_t at = data + 6 + 2 * count + size * (count + wide) * inner;
    page_steps(count);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t bytes = i < wide ? 2 * size : size, region = regions + 4 + 6 * axes * u16(f, data + 6 + 2 * i);
        float by = bytes == 4 ? (int32_t)u32(f, at) : bytes == 2 ? s16(f, at) : (int8_t)u8(f, at);
        at += bytes;
        for (uint32_t a = 0; by && a < axes && a < (uint32_t)f->axis_count; a++) {
            const float start = part(f, region + 6 * a), peak = part(f, region + 6 * a + 2), end = part(f, region + 6 * a + 4);
            by *= share_of(f->places[a], start, peak, end);
        }
        sum += by;
    }
    return sum;
}

float vary_pair(const struct font *f, uint32_t outer, uint32_t inner) {
    const uint32_t gdef = font_table(f, "GDEF");
    return gdef && u16(f, gdef + 2) >= 3 && u32(f, gdef + 14) ? change_in(f, gdef + u32(f, gdef + 14), outer, inner) : 0;
}

float vary_height(const struct font *f, uint32_t name) {
    const uint32_t mvar = font_table(f, "MVAR"), size = u16(f, mvar + 6), count = mvar && size >= 8 ? u16(f, mvar + 8) : 0;
    for (uint32_t i = 0, at = mvar + 12; i < count; i++, at += size)
        if (u32(f, at) == name)
            return roundf(change_in(f, mvar + u16(f, mvar + 10), u16(f, at + 4), u16(f, at + 6)));
    return 0;
}

static uint32_t take_count(const struct font *f, uint32_t *at) {
    const uint32_t count = u8(f, (*at)++);
    return count & 128 ? (count & 127) << 8 | u8(f, (*at)++) : count;
}

struct shift { float x, y; int touched; };

// Which points move. Returns how many they are, or 0 if it's all of them.
static uint32_t take_points(const struct font *f, uint32_t *at, uint16_t **points) {
    const uint32_t count = take_count(f, at);
    uint32_t number = 0;
    *points = malloc(count * sizeof **points + 1);
    if (!*points)
        page_failed("There isn't enough memory for that.");
    for (uint32_t i = 0; i < count;) {
        const uint32_t run = u8(f, (*at)++);
        for (uint32_t left = (run & 127) + 1; left && i < count; left--) {
            number += run & 128 ? u16(f, *at) : u8(f, *at);
            *at += run & 128 ? 2 : 1;
            (*points)[i++] = number;
        }
    }
    return count;
}

static void take_shifts(const struct font *f, uint32_t *at, float *to, uint32_t count) {
    for (uint32_t i = 0; i < count;) {
        const uint32_t run = u8(f, (*at)++);
        for (uint32_t left = (run & 63) + 1; left && i < count; left--) {
            to[i++] = run & 128 ? 0 : run & 64 ? s16(f, *at) : (int8_t)u8(f, *at);
            *at += run & 128 ? 0 : run & 64 ? 2 : 1;
        }
    }
}

static float between(float at, float a, float z, float by_a, float by_z) {
    if (a == z)
        return by_a == by_z ? by_a : 0;
    if (a > z)
        return between(at, z, a, by_z, by_a);
    return at <= a ? by_a : at >= z ? by_z : by_a + (at - a) * (by_z - by_a) / (z - a);
}

// The points of a contour that nobody said anything about move along with those next to them.
static void move_along(const struct point *points, struct shift *shifts, int first, int last) {
    int start = first;
    while (start <= last && !shifts[start].touched)
        start++;
    if (start > last)
        return;
    const int count = last - first + 1;
    for (int from = start, done = 0; done < count;) {
        int steps = 1;
        while (!shifts[first + (from - first + steps) % count].touched)
            steps++;
        const int to = first + (from - first + steps) % count;
        for (int i = 1; i < steps; i++) {
            const int at = first + (from - first + i) % count;
            shifts[at].x = between(points[at].x, points[from].x, points[to].x, shifts[from].x, shifts[to].x);
            shifts[at].y = between(points[at].y, points[from].y, points[to].y, shifts[from].y, shifts[to].y);
        }
        done += steps;
        from = to;
    }
}

// Moves the points of a glyph. Behind them, there have to be four more: how far those move says how much wider it gets.
void vary_points(const struct font *f, int glyph, struct point *points, int count, const uint16_t *ends, int contours) {
    const uint32_t gvar = font_table(f, "gvar"), axes = u16(f, gvar + 4), places = gvar + 20, is_long = u16(f, gvar + 14) & 1;
    const uint32_t from = is_long ? u32(f, places + 4 * glyph) : 2 * u16(f, places + 2 * glyph);
    const uint32_t end = is_long ? u32(f, places + 4 * glyph + 4) : 2 * u16(f, places + 2 * glyph + 2);
    const uint32_t start = gvar + u32(f, gvar + 16) + from, tuples = u16(f, start) & 0xfff, all = count + 4;
    if (end <= from || glyph >= (int)u16(f, gvar + 12) || axes != (uint32_t)f->axis_count)
        return;
    uint32_t header = start + 4, data = start + u16(f, start + 2), shared_count = 0;
    uint16_t *shared = NULL;
    struct point *moved = malloc(all * sizeof *moved);
    struct shift *shifts = malloc(all * sizeof *shifts);
    if (!moved || !shifts)
        page_failed("There isn't enough memory for that.");
    memcpy(moved, points, all * sizeof *moved);
    if (u16(f, start) & 0x8000)
        shared_count = take_points(f, &data, &shared);
    for (uint32_t i = 0; i < tuples; i++) {
        const uint32_t size = u16(f, header), bits = u16(f, header + 2), own = header + 4;
        const uint32_t peaks = bits & 0x8000 ? own : gvar + u32(f, gvar + 8) + 2 * axes * (bits & 0xfff), middle = own + (bits & 0x8000 ? 2 * axes : 0);
        float share = 1;
        for (uint32_t a = 0; a < axes && share; a++) {
            const float peak = part(f, peaks + 2 * a), place = f->places[a];
            if (!peak || place == peak)
                continue;
            if (bits & 0x4000)
                share *= share_of(place, part(f, middle + 2 * a), peak, part(f, middle + 2 * (axes + a)));
            else
                share *= place / peak <= 0 || place / peak > 1 ? 0 : place / peak;
        }
        header = middle + (bits & 0x4000 ? 4 * axes : 0);
        uint32_t at = data;
        data += size;
        page_steps(1 + (share ? all : 0));
        if (!share)
            continue;
        uint16_t *own_points = NULL;
        const uint32_t own_count = bits & 0x2000 ? take_points(f, &at, &own_points) : shared_count, moves = own_count ? own_count : all;
        const uint16_t *numbers = bits & 0x2000 ? own_points : shared;
        float *by = malloc(2 * moves * sizeof *by);
        if (!by)
            page_failed("There isn't enough memory for that.");
        take_shifts(f, &at, by, moves);
        take_shifts(f, &at, by + moves, moves);
        memset(shifts, 0, all * sizeof *shifts);
        for (uint32_t k = 0; k < moves; k++)
            if (!own_count || numbers[k] < all)
                shifts[own_count ? numbers[k] : k] = (struct shift){ by[k], by[moves + k], 1 };
        for (int c = 0, first = 0; c < contours && own_count; first = ends[c++] + 1)
            move_along(points, shifts, first, ends[c]);
        for (uint32_t k = 0; k < all; k++)
            moved[k].x += share * shifts[k].x, moved[k].y += share * shifts[k].y;
        free(by);
        free(own_points);
    }
    memcpy(points, moved, all * sizeof *moved);
    free(shared);
    free(moved);
    free(shifts);
}

float vary_advance(const struct font *f, int glyph) {
    const uint32_t hvar = font_table(f, "HVAR"), map = hvar && u32(f, hvar + 8) ? hvar + u32(f, hvar + 8) : 0;
    if (!hvar)
        return font_widening(f, glyph);
    if (!map)
        return change_in(f, hvar + u32(f, hvar + 4), 0, glyph);
    const uint32_t is_long = u8(f, map), how = u8(f, map + 1), count = is_long ? u32(f, map + 2) : u16(f, map + 2), bytes = (how >> 4 & 3) + 1;
    uint32_t entry = 0, at = map + (is_long ? 6 : 4) + bytes * ((uint32_t)glyph < count ? (uint32_t)glyph : count - 1);
    for (uint32_t i = 0; i < bytes; i++)
        entry = entry << 8 | u8(f, at++);
    return change_in(f, hvar + u32(f, hvar + 4), entry >> ((how & 15) + 1), entry & ((1u << ((how & 15) + 1)) - 1));
}
