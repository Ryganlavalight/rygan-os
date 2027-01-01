// Shapes: curves, thick lines, and which dots they cover.
#include "draw.h"

struct matrix matrix_then(struct matrix m, struct matrix n) {
    return (struct matrix){ m.a * n.a + m.b * n.c, m.a * n.b + m.b * n.d, m.c * n.a + m.d * n.c, m.c * n.b + m.d * n.d,
                            m.e * n.a + m.f * n.c + n.e, m.e * n.b + m.f * n.d + n.f };
}

struct matrix matrix_back(struct matrix m) {
    float size = m.a * m.d - m.b * m.c;
    if (fabsf(size) < 1e-12f)
        return (struct matrix){ 0, 0, 0, 0, 0, 0 };
    return (struct matrix){ m.d / size, -m.b / size, -m.c / size, m.a / size,
                            (m.c * m.f - m.d * m.e) / size, (m.b * m.e - m.a * m.f) / size };
}

static int whole(float number) {
    return number < -1e8f ? -100000000 : number > 1e8f ? 100000000 : (int)floorf(number + 0.5f);
}

struct dots dots_of(struct area area) {
    int x = whole(area.x), y = whole(area.y);
    return (struct dots){ x, y, whole(area.x + area.wide) - x, whole(area.y + area.high) - y };
}

struct dots dots_both(struct dots a, struct dots b) {
    int x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
    int right = a.x + a.wide < b.x + b.wide ? a.x + a.wide : b.x + b.wide;
    int bottom = a.y + a.high < b.y + b.high ? a.y + a.high : b.y + b.high;
    return (struct dots){ x, y, right > x ? right - x : 0, bottom > y ? bottom - y : 0 };
}

void shape_clear(struct shape *shape) {
    shape->points.count = shape->parts.count = 0;
}

void shape_free(struct shape *shape) {
    free(shape->points.items);
    free(shape->parts.items);
    *shape = (struct shape){ 0 };
}

void shape_move(struct shape *shape, float x, float y) {
    ADD(&shape->parts) = (struct part){ shape->points.count, 0 };
    ADD(&shape->points) = (struct point){ x, y };
}

void shape_line(struct shape *shape, float x, float y) {
    if (!shape->parts.count)
        shape_move(shape, 0, 0);
    ADD(&shape->points) = (struct point){ x, y };
}

static struct point last_of(struct shape *shape) {
    return shape->points.count ? shape->points.items[shape->points.count - 1] : (struct point){ 0, 0 };
}

// A curve that bends more needs more lines, so that nobody sees them. `bend` is how far it is from being straight.
static int lines_for(const struct shape *shape, float bend) {
    float count = ceilf(sqrtf(bend * (shape->detail ? shape->detail : 1) * 1.5f));
    return count >= 1 ? count < 100 ? count : 100 : 1;
}

void shape_curve(struct shape *shape, float cx, float cy, float x, float y) {
    const struct point from = last_of(shape);
    const int lines = lines_for(shape, hypotf(from.x - 2 * cx + x, from.y - 2 * cy + y));
    for (int i = 1; i <= lines; i++) {
        float t = (float)i / lines, s = 1 - t;
        shape_line(shape, s * s * from.x + 2 * s * t * cx + t * t * x, s * s * from.y + 2 * s * t * cy + t * t * y);
    }
}

void shape_cubic(struct shape *shape, float ax, float ay, float bx, float by, float x, float y) {
    const struct point from = last_of(shape);
    const float bend = hypotf(from.x - 2 * ax + bx, from.y - 2 * ay + by) + hypotf(ax - 2 * bx + x, ay - 2 * by + y);
    const int lines = lines_for(shape, bend * 1.5f);
    for (int i = 1; i <= lines; i++) {
        float t = (float)i / lines, s = 1 - t, p = s * s * s, q = 3 * s * s * t, r = 3 * s * t * t, u = t * t * t;
        shape_line(shape, p * from.x + q * ax + r * bx + u * x, p * from.y + q * ay + r * by + u * y);
    }
}

void shape_close(struct shape *shape) {
    if (!shape->parts.count)
        return;
    struct part *part = &shape->parts.items[shape->parts.count - 1];
    if (part->closed)
        return;
    part->closed = 1;
    const struct point start = shape->points.items[part->start];
    shape_move(shape, start.x, start.y);  // whatever comes next starts from there
}

// From the angle a on for the angle by, on an oval.
static void turn_around(struct shape *shape, float cx, float cy, float rx, float ry, float turn, float a, float by) {
    const float size = fmaxf(fabsf(rx), fabsf(ry)) * (shape->detail ? shape->detail : 1);
    int lines = ceilf(fabsf(by) * sqrtf(size) * 1.2f);
    lines = lines < 1 ? 1 : lines > 400 ? 400 : lines;
    for (int i = 1; i <= lines; i++) {
        float angle = a + by * i / lines, x = rx * cosf(angle), y = ry * sinf(angle);
        shape_line(shape, cx + x * cosf(turn) - y * sinf(turn), cy + x * sinf(turn) + y * cosf(turn));
    }
}

// SVG says where an arc starts and ends, and this finds the middle of its oval. The formulas are from the SVG standard.
void shape_arc(struct shape *shape, float rx, float ry, float turn, int large, int sweep, float x, float y) {
    const struct point from = last_of(shape);
    rx = fabsf(rx);
    ry = fabsf(ry);
    if (rx < 1e-6f || ry < 1e-6f || (from.x == x && from.y == y)) {
        shape_line(shape, x, y);
        return;
    }
    const float c = cosf(turn), s = sinf(turn), hx = (from.x - x) / 2, hy = (from.y - y) / 2;
    const float px = c * hx + s * hy, py = c * hy - s * hx;
    const float too_small = px * px / (rx * rx) + py * py / (ry * ry);
    if (too_small > 1) {
        rx *= sqrtf(too_small);
        ry *= sqrtf(too_small);
    }
    const float below = rx * rx * py * py + ry * ry * px * px;
    float factor = sqrtf(fmaxf(0, (rx * rx * ry * ry - below) / below)) * (large == sweep ? -1 : 1);
    const float qx = factor * rx * py / ry, qy = -factor * ry * px / rx;
    const float a = atan2f((py - qy) / ry, (px - qx) / rx), b = atan2f((-py - qy) / ry, (-px - qx) / rx);
    float by = b - a;
    if (sweep && by < 0)
        by += 2 * (float)M_PI;
    if (!sweep && by > 0)
        by -= 2 * (float)M_PI;
    turn_around(shape, c * qx - s * qy + (from.x + x) / 2, s * qx + c * qy + (from.y + y) / 2, rx, ry, turn, a, by);
}

void shape_oval(struct shape *shape, float cx, float cy, float rx, float ry) {
    shape_move(shape, cx + rx, cy);
    turn_around(shape, cx, cy, rx, ry, 0, 0, 2 * (float)M_PI);
    shape_close(shape);
}

void shape_round(struct shape *shape, struct area area, const float r[8]) {
    static const float none[8];
    const float quarter = (float)M_PI / 2, right = area.x + area.wide, bottom = area.y + area.high;
    r = r ? r : none;
    shape_move(shape, area.x, area.y + r[1]);
    turn_around(shape, area.x + r[0], area.y + r[1], r[0], r[1], 0, 2 * quarter, quarter);
    shape_line(shape, right - r[2], area.y);
    turn_around(shape, right - r[2], area.y + r[3], r[2], r[3], 0, 3 * quarter, quarter);
    shape_line(shape, right, bottom - r[5]);
    turn_around(shape, right - r[4], bottom - r[5], r[4], r[5], 0, 0, quarter);
    shape_line(shape, area.x + r[6], bottom);
    turn_around(shape, area.x + r[6], bottom - r[7], r[6], r[7], 0, quarter, quarter);
    shape_close(shape);
}

// Thick lines are many small shapes that may overlap: a box for each line, and something at each corner and end.
// All of them go around in the same direction, so that they add up instead of making holes.
static void add_piece(struct shape *to, const struct point *points, int count) {
    float size = 0;
    for (int i = 0; i < count; i++) {
        const struct point *a = &points[i], *b = &points[(i + 1) % count];
        size += a->x * b->y - b->x * a->y;
    }
    for (int i = 0; i < count; i++) {
        const struct point *p = &points[size > 0 ? i : count - 1 - i];
        (i ? shape_line : shape_move)(to, p->x, p->y);
    }
    to->parts.items[to->parts.count - 1].closed = 1;
}

static void add_slice(struct shape *to, struct point at, float r, float from, float by) {  // of a circle, like a slice of a cake
    struct point points[40] = { at };
    const float count = ceilf(fabsf(by) * sqrtf(r * (to->detail ? to->detail : 1)) * 1.2f);
    const int lines = count < 1 ? 1 : count > 38 ? 38 : count;
    for (int i = 0; i <= lines; i++)
        points[i + 1] = (struct point){ at.x + r * cosf(from + by * i / lines), at.y + r * sinf(from + by * i / lines) };
    add_piece(to, points, lines + 2);
}

static void add_corner(struct shape *to, struct point before, struct point at, struct point after, const struct stroke *s) {
    const float half = s->width / 2;
    float ax = at.x - before.x, ay = at.y - before.y, bx = after.x - at.x, by = after.y - at.y;
    const float a = hypotf(ax, ay), b = hypotf(bx, by);
    if (a < 1e-6f || b < 1e-6f)
        return;
    ax /= a, ay /= a, bx /= b, by /= b;
    const float cross = ax * by - ay * bx, along = ax * bx + ay * by, side = cross > 0 ? -1 : 1;
    if (s->join == W_round) {
        add_slice(to, at, half, atan2f(ax * side, -ay * side), atan2f(cross, along));
        return;
    }
    struct point corner[4] = { at, { at.x - ay * half * side, at.y + ax * half * side }, { 0, 0 },
                               { at.x - by * half * side, at.y + bx * half * side } };
    const float miter = sqrtf(2 / fmaxf(1 + along, 1e-6f));  // how long the tip is, compared to half of the width
    if (s->join == W_miter && miter <= s->miter) {
        float mx = -(ay + by) * side, my = (ax + bx) * side, m = hypotf(mx, my);
        corner[2] = (struct point){ at.x + mx / m * half * miter, at.y + my / m * half * miter };
        add_piece(to, corner, 4);
    } else {
        corner[2] = corner[3];
        add_piece(to, corner, 3);
    }
}

static void add_line(struct shape *to, const struct point *points, size_t count, int closed, const struct stroke *s) {
    const float half = s->width / 2;
    if (count == 1 || (count == 2 && points[0].x == points[1].x && points[0].y == points[1].y)) {
        if (s->cap == W_round) {
            shape_oval(to, points->x, points->y, half, half);
            to->parts.count--;  // without the start of a new part that closing leaves behind
            to->points.count--;
        } else if (s->cap == W_square) {
            const struct point p = *points;
            add_piece(to, (struct point[]){ { p.x - half, p.y - half }, { p.x + half, p.y - half }, { p.x + half, p.y + half },
                                            { p.x - half, p.y + half } }, 4);
        }
        return;
    }
    for (size_t i = 0; i + 1 < count + closed; i++) {
        struct point a = points[i], b = points[(i + 1) % count];
        float dx = b.x - a.x, dy = b.y - a.y, length = hypotf(dx, dy);
        if (length < 1e-6f)
            continue;
        dx *= half / length, dy *= half / length;
        if (!closed && s->cap == W_square && !i)
            a.x -= dx, a.y -= dy;
        if (!closed && s->cap == W_square && i + 2 == count)
            b.x += dx, b.y += dy;
        add_piece(to, (struct point[]){ { a.x - dy, a.y + dx }, { b.x - dy, b.y + dx }, { b.x + dy, b.y - dx },
                                        { a.x + dy, a.y - dx } }, 4);
        if (closed || i + 2 < count)
            add_corner(to, points[i], points[(i + 1) % count], points[(i + 2) % count], s);
        const float way = atan2f(dy, dx), half_turn = (float)M_PI;
        if (!closed && s->cap == W_round && !i)
            add_slice(to, points[0], half, way + half_turn / 2, half_turn);
        if (!closed && s->cap == W_round && i + 2 == count)
            add_slice(to, points[i + 1], half, way - half_turn / 2, half_turn);
    }
}

static void add_dashes(struct shape *to, const struct point *points, size_t count, int closed, const struct stroke *s) {
    float all = 0, left;
    int dash = 0;
    LIST(struct point) piece = { 0 };
    for (int i = 0; i < s->dash_count; i++)
        all += fmaxf(0, s->dashes[i]);
    if (all < 1e-3f) {
        add_line(to, points, count, closed, s);
        return;
    }
    left = fmodf(s->dash_start, all * 2);
    left += left < 0 ? all * 2 : 0;
    while (left >= s->dashes[dash % s->dash_count])
        left -= s->dashes[dash++ % s->dash_count];
    left = s->dashes[dash % s->dash_count] - left;
    ADD(&piece) = *points;
    for (size_t i = 0; i + 1 < count + closed; i++) {
        struct point a = points[i], b = points[(i + 1) % count];
        float length = hypotf(b.x - a.x, b.y - a.y), at = 0;
        while (at + left < length) {
            page_steps(1);
            at += left;
            struct point p = { a.x + (b.x - a.x) * at / length, a.y + (b.y - a.y) * at / length };
            ADD(&piece) = p;
            if (dash % 2 == 0)
                add_line(to, piece.items, piece.count, 0, s);
            piece.count = 0;
            ADD(&piece) = p;
            left = fmaxf(s->dashes[++dash % s->dash_count], 1e-3f);
        }
        left -= length - at;
        ADD(&piece) = b;
    }
    if (dash % 2 == 0 && piece.count > 1)
        add_line(to, piece.items, piece.count, 0, s);
    free(piece.items);
}

void shape_stroke(struct shape *to, const struct shape *from, const struct stroke *stroke) {
    to->detail = from->detail;
    for (size_t i = 0; i < from->parts.count; i++) {
        const struct part *part = &from->parts.items[i];
        size_t end = i + 1 < from->parts.count ? part[1].start : from->points.count, count = 0;
        struct point *points = malloc((end - part->start + 1) * sizeof *points);
        if (!points)
            page_failed("There isn't enough memory for that.");
        for (size_t at = part->start; at < end; at++) {  // without points that are in the same place as the one before
            struct point p = from->points.items[at];
            if (!count || fabsf(p.x - points[count - 1].x) + fabsf(p.y - points[count - 1].y) > 1e-5f)
                points[count++] = p;
        }
        if (part->closed && count > 1 && points[0].x == points[count - 1].x && points[0].y == points[count - 1].y)
            count--;
        // closing a part starts a new one, and that's no dot when nothing comes after it
        if (count > 1 || part->closed || (count && end - part->start > 1))
            (stroke->dash_count ? add_dashes : add_line)(to, points, count, part->closed && count > 1, stroke);
        free(points);
    }
}

// Which dots a shape covers. Each edge says how much more or less is covered to the right of it, and adding all of that up
// from left to right gives the cover of each dot. Font renderers do it like this, too.
struct edge { float x, y, low, slope, way; };

static int higher(const void *a, const void *b) {
    float d = ((const struct edge *)a)->y - ((const struct edge *)b)->y;
    return d < 0 ? -1 : d > 0;
}

static void add_edge(float *row, int wide, float xa, float xb, float d) {
    float left = xa < xb ? xa : xb, right = xa < xb ? xb : xa;
    if (right <= 0 || left >= wide) {  // that's outside, and what's right of it covers the whole row, or nothing of it
        row[0] += right <= 0 ? d : 0;
        return;
    }
    if (left < 0) {
        const float outside = d * left / (left - right);
        row[0] += outside, d -= outside, left = 0;
    }
    if (right > wide)
        d *= (wide - left) / (right - left), right = wide;
    const int first = left, last = ceilf(right);
    if (last <= first + 1) {
        const float middle = (left + right) / 2 - first;
        row[first] += d - d * middle;
        row[first + 1] += d * middle;
        return;
    }
    const float per_dot = 1 / (right - left), from = left - first, to = right - last + 1;
    const float a = 0.5f * per_dot * (1 - from) * (1 - from), z = 0.5f * per_dot * to * to;
    row[first] += d * a;
    if (last == first + 2) {
        row[first + 1] += d * (1 - a - z);
    } else {
        const float b = per_dot * (1.5f - from);
        row[first + 1] += d * (b - a);
        for (int x = first + 2; x < last - 1; x++)
            row[x] += d * per_dot;
        row[last - 1] += d * (1 - (b + (last - first - 3) * per_dot) - z);
    }
    row[last] += d * z;
}

struct crossing { const struct edge *edge; float x; };

static float x_at(const struct edge *e, float y) { return e->x + (y - e->y) * e->slope; }

static int by_size(const void *a, const void *b) {
    const float d = *(const float *)a - *(const float *)b;
    return d < 0 ? -1 : d > 0;
}

static int by_x(const void *a, const void *b) {
    const float d = ((const struct crossing *)a)->x - ((const struct crossing *)b)->x;
    return d < 0 ? -1 : d > 0;
}

#define MOST_CUTS 200

// From left to right. They nearly are, because the strip above had the same lines, so it's quick to move the few that aren't.
static void put_in_order(struct crossing *all, size_t count) {
    size_t left = 20 * count;    // and if there are too many, this takes longer than sorting them all
    for (size_t i = 1; i < count; i++) {
        const struct crossing one = all[i];
        size_t at = i;
        for (; at && all[at - 1].x > one.x && left; at--, left--)
            all[at] = all[at - 1];
        all[at] = one;
        if (!left) {
            qsort(all, count, sizeof *all, by_x);
            return;
        }
    }
}

// The same for lines that lie on or across each other. The row is cut into strips where lines start or end, and in a strip
// they only have to be put in order to find out where the shape starts and ends.
// shortcut: where lines cross inside of a strip, the cover isn't exact; strips are at most a quarter of a dot high. A row with a lot
// of lines gets 16 strips of the same height, or even 4, because nobody sees the difference there.
static void add_strips(float *row, int wide, int left, const struct edge *edges, size_t *active, size_t count, float above, int even_odd) {
    float *cuts = malloc((2 * count + 5) * sizeof *cuts);
    struct crossing *all = malloc((count + 1) * sizeof *all);
    size_t cut_count = 0;
    if (!cuts || !all)
        page_failed("There isn't enough memory for that.");
    for (int i = 0; i <= 4; i++)
        cuts[cut_count++] = above + i / 4.0f;
    for (size_t i = 0; i < count; i++) {
        const struct edge *e = &edges[active[i]];
        if (e->y > above)
            cuts[cut_count++] = e->y;
        if (e->low > above && e->low < above + 1)
            cuts[cut_count++] = e->low;
    }
    const size_t strips = cut_count > 10 * MOST_CUTS ? 4 : 16;
    if (cut_count > MOST_CUTS)
        for (cut_count = 0; cut_count <= strips; cut_count++)
            cuts[cut_count] = above + (float)cut_count / strips;
    else
        qsort(cuts, cut_count, sizeof *cuts, by_size);
    page_steps(cut_count * count / 16);
    for (size_t c = 0; c + 1 < cut_count; c++) {
        const float from = cuts[c], to = cuts[c + 1], middle = (from + to) / 2;
        size_t found = 0;
        if (to - from < 1e-4f)
            continue;
        for (size_t i = 0; i < count; i++) {
            const struct edge *e = &edges[active[i]];
            if (e->y >= middle || e->low <= middle)
                continue;
            all[found++] = (struct crossing){ e, x_at(e, middle) };
        }
        put_in_order(all, found);
        for (size_t i = 0, k = 0; k < found; i++)  // the next strip starts with this order
            if (edges[active[i]].y < middle && edges[active[i]].low > middle)
                active[i] = all[k++].edge - edges;
        int around = 0;  // how often the shape goes around the place
        for (size_t i = 0; i < found; i++) {
            const struct edge *e = all[i].edge;
            const int before = even_odd ? around & 1 : around != 0, after = even_odd ? !before : (around += e->way) != 0;
            around += even_odd;
            if (before != after)
                add_edge(row, wide, x_at(e, max2(from, e->y)) - left, x_at(e, min2(to, e->low)) - left, after ? to - from : from - to);
        }
    }
    free(cuts);
    free(all);
}

struct mask mask_of(const struct shape *shape, struct matrix m, enum filling filling, struct dots limit) {
    struct mask mask = { 0 };
    LIST(struct edge) edges = { 0 };
    float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
    for (size_t i = 0; i < shape->parts.count; i++) {
        const size_t start = shape->parts.items[i].start, end = i + 1 < shape->parts.count ? shape->parts.items[i + 1].start
                                                                                          : shape->points.count;
        for (size_t at = start; at < end && end - start > 2; at++) {
            const struct point *p = &shape->points.items[at], *q = &shape->points.items[at + 1 < end ? at + 1 : start];
            float ax = p->x * m.a + p->y * m.c + m.e, ay = p->x * m.b + p->y * m.d + m.f;
            float bx = q->x * m.a + q->y * m.c + m.e, by = q->x * m.b + q->y * m.d + m.f;
            if (!isfinite(ax + ay + bx + by) || fabsf(ax) + fabsf(ay) + fabsf(bx) + fabsf(by) > 1e8f)
                continue;
            left = min2(left, min2(ax, bx)), right = max2(right, max2(ax, bx));
            top = min2(top, min2(ay, by)), bottom = max2(bottom, max2(ay, by));
            if (ay != by && !draw_notes)
                ADD(&edges) = ay < by ? (struct edge){ ax, ay, by, (bx - ax) / (by - ay), 1 }
                                      : (struct edge){ bx, by, ay, (ax - bx) / (ay - by), -1 };
        }
    }
    if (bottom > top && right > left) {
        const int x = floorf(left), y = floorf(top);
        mask.at = dots_both(limit, (struct dots){ x, y, (int)ceilf(right) - x, (int)ceilf(bottom) - y });
    }
    if (!mask.at.wide || !mask.at.high) {
        free(edges.items);
        return mask;
    }
    if (draw_notes) {
        uint64_t what = hash_more(hash_more(filling, &m, sizeof m), shape->points.items, shape->points.count * sizeof *shape->points.items);
        for (size_t i = 0; i < shape->parts.count; i++)
            what = WHAT(what, uint64_t, shape->parts.items[i].start);
        return mask_noted(mask.at, what);
    }
    qsort(edges.items, edges.count, sizeof *edges.items, higher);
    const int wide = mask.at.wide;
    float *row = calloc(wide + 2, sizeof *row);
    size_t *active = malloc(edges.count * sizeof *active), active_count = 0, next = 0;
    int ends = 1;                // whether an edge ended in the row above
    mask.cover = calloc(wide, mask.at.high);
    if (!row || !active || !mask.cover)
        page_failed("There isn't enough memory for that.");
    for (int y = 0; y < mask.at.high; y++) {
        const float above = mask.at.y + y, below = above + 1;
        uint8_t *cover = mask.cover + (size_t)y * wide;
        int is_same = !ends;     // with nothing but the same straight edges, it looks like the row above
        for (; next < edges.count && edges.items[next].y < below; next++)
            active[active_count++] = next, is_same = 0;
        for (size_t i = 0; is_same && i < active_count; i++) {
            const struct edge *e = &edges.items[active[i]];
            is_same = !e->slope && e->y <= above - 1 && e->low >= below;
        }
        if (is_same) {
            memcpy(cover, cover - wide, wide);
            for (size_t i = 0; i < active_count; i++)
                ends |= edges.items[active[i]].low <= below;
            if (!ends)
                continue;
        }
        if (filling != SIMPLE)
            add_strips(row, wide, mask.at.x, edges.items, active, active_count, above, filling == EVEN_ODD);
        size_t kept = 0;
        for (size_t i = 0; i < active_count; i++) {
            const struct edge *e = &edges.items[active[i]];
            const float from = max2(e->y, above), to = min2(e->low, below);
            if (filling == SIMPLE && from < to)
                add_edge(row, wide, x_at(e, from) - mask.at.x, x_at(e, to) - mask.at.x, (to - from) * e->way);
            if (e->low > below)
                active[kept++] = active[i];
        }
        ends = kept != active_count;
        active_count = kept;
        float sum = 0;
        for (int x = 0; x < wide; x++) {
            sum += row[x];
            const float full = fabsf(sum);
            cover[x] = full >= 1 ? 255 : full * 255 + 0.5f;
        }
        memset(row, 0, (wide + 2) * sizeof *row);
    }
    free(row);
    free(active);
    free(edges.items);
    return mask;
}

// One step of a blur: each dot becomes the average of those around it.
static void blur_row(const uint8_t *from, uint8_t *to, int count, int size) {
    const int before = size / 2, after = size - before;
    uint32_t sum = 0, scale = (1u << 24) / size;
    for (int i = -before; i < count; i++) {
        if (i + before < count)
            sum += from[i + before];
        if (i - after >= 0)
            sum -= from[i - after];
        if (i >= 0)
            to[i] = (sum * (uint64_t)scale + (1 << 23)) >> 24;
    }
}

// The same for all columns. Going through the rows one after the other is much quicker than going down each column.
static void blur_rows(const uint8_t *from, uint8_t *to, int wide, int high, int size, uint32_t *sums) {
    const int before = size / 2, after = size - before;
    const uint32_t scale = (1u << 24) / size;
    memset(sums, 0, wide * sizeof *sums);
    for (int y = -before; y < high; y++) {
        const uint8_t *in = from + (size_t)(y + before) * wide, *out = from + (size_t)max2(y - after, 0) * wide;
        for (int x = 0; y + before < high && x < wide; x++)
            sums[x] += in[x];
        for (int x = 0; y >= after && x < wide; x++)
            sums[x] -= out[x];
        for (int x = 0; y >= 0 && x < wide; x++)
            to[(size_t)y * wide + x] = (sums[x] * (uint64_t)scale + (1 << 23)) >> 24;
    }
}

// How far something gets when it's blurred.
int blur_reach(float by) {
    by = min2(by, MOST_BLUR);
    const int shift = by >= 32 ? 3 : by >= 16 ? 2 : by >= 8 ? 1 : 0, size = (int)(by / (1 << shift) * 3 * sqrtf(2 * (float)M_PI) / 4 + 0.5f) | 1;
    return size < 2 ? 0 : ((size / 2 * 3 + 2) << shift) - 1;
}

// Nobody can tell that a strong blur was made from a smaller picture, and it's many times faster. Its squares are always in the same places
// of the window, so that a part of the picture looks like all of it.
static void blur_small(struct mask *mask, float across, float down, int shift) {
    const struct dots old = mask->at;
    const int by = 1 << shift, left = old.x & (by - 1), top = old.y & (by - 1);
    struct mask small = { .at = { 0, 0, (left + old.wide + by - 1) >> shift, (top + old.high + by - 1) >> shift } };
    uint32_t *sums = calloc((size_t)small.at.wide * small.at.high, sizeof *sums);
    small.cover = malloc((size_t)small.at.wide * small.at.high);
    if (!sums || !small.cover)
        page_failed("There isn't enough memory for that.");
    for (int y = 0; y < old.high; y++) {
        const uint8_t *from = mask->cover + (size_t)y * old.wide;
        uint32_t *to = sums + (size_t)((y + top) >> shift) * small.at.wide;
        for (int x = 0; x < old.wide; x++)
            to[(x + left) >> shift] += from[x];
    }
    for (size_t i = 0; i < (size_t)small.at.wide * small.at.high; i++)
        small.cover[i] = sums[i] >> 2 * shift;
    free(sums);
    free(mask->cover);
    mask_blur(&small, across / by, down / by);

    const int wide = small.at.wide;
    mask->at = (struct dots){ old.x - left + small.at.x * by, old.y - top + small.at.y * by, wide * by, small.at.high * by };
    mask->cover = malloc((size_t)mask->at.wide * mask->at.high);
    uint32_t *row = malloc((wide + 2) * sizeof *row);  // one between two rows of the small picture, with its ends twice
    if (!mask->cover || !row)
        page_failed("There isn't enough memory for that.");
    for (int y = 0; y < mask->at.high; y++) {
        const int down = 2 * y + 1 + by, y1 = down >> (shift + 1), low = (down & (2 * by - 1)) << 7 >> shift;
        const uint8_t *above = small.cover + (size_t)max2(y1 - 1, 0) * wide, *below = small.cover + (size_t)min2(y1, small.at.high - 1) * wide;
        for (int x = 0; x < wide; x++)
            row[x + 1] = above[x] * (256 - low) + below[x] * low;
        row[0] = row[1], row[wide + 1] = row[wide];
        uint8_t *to = mask->cover + (size_t)y * mask->at.wide;
        for (int x = 0; x < mask->at.wide; x++) {
            const int across = 2 * x + 1 + by, right = (across & (2 * by - 1)) << 7 >> shift;
            const uint32_t *at = row + (across >> (shift + 1));
            to[x] = (at[0] * (256 - right) + at[1] * right) >> 16;
        }
    }
    free(row);
    free(small.cover);
}

// Three of them in both directions look almost like the real thing. The radius is that of the bell curve.
void mask_blur(struct mask *mask, float across, float down) {
    across = min2(across, MOST_BLUR), down = min2(down, MOST_BLUR);
    const float radius = min2(across, down), by = 3 * sqrtf(2 * (float)M_PI) / 4;
    if (draw_notes && mask->cover) {
        const int more = blur_reach(across), more_down = blur_reach(down);
        mask->at = (struct dots){ mask->at.x - more, mask->at.y - more_down, mask->at.wide + 2 * more, mask->at.high + 2 * more_down };
        mask->what = WHAT(mask->what, float, across, down);
        return;
    }
    if (radius >= 8 && mask->cover) {
        blur_small(mask, across, down, radius >= 32 ? 3 : radius >= 16 ? 2 : 1);
        return;
    }
    const int size = (int)(across * by + 0.5f) | 1, size_down = (int)(down * by + 0.5f) | 1;  // an even one would move it by half a dot
    if ((size < 2 && size_down < 2) || !mask->cover)
        return;
    const int more = size / 2 * 3 + 1, more_down = size_down / 2 * 3 + 1, wide = mask->at.wide + 2 * more, high = mask->at.high + 2 * more_down;
    uint8_t *a = calloc(wide, high), *b = calloc(wide, high);
    uint32_t *sums = malloc(wide * sizeof *sums);
    if (!a || !b || !sums)
        page_failed("There isn't enough memory for that.");
    for (int y = 0; y < mask->at.high; y++)
        memcpy(a + (size_t)(y + more_down) * wide + more, mask->cover + (size_t)y * mask->at.wide, mask->at.wide);
    for (int round = 0; round < 3; round++) {
        for (int y = 0; y < high; y++)
            blur_row(a + (size_t)y * wide, b + (size_t)y * wide, wide, size);
        blur_rows(b, a, wide, high, size_down, sums);
    }
    free(sums);
    free(b);
    free(mask->cover);
    *mask = (struct mask){ .at = { mask->at.x - more, mask->at.y - more_down, wide, high }, .cover = a };
}
