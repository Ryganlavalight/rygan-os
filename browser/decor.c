// What boxes look like: shadows, backgrounds, borders and outlines. All places are in the window.
#include "paint.h"

static struct area area_of(struct dots d) {
    return (struct area){ d.x, d.y, d.wide, d.high };
}

static struct area smaller(struct area a, const float by[4]) {
    return (struct area){ a.x + by[LEFT], a.y + by[TOP], max2(0, a.wide - by[LEFT] - by[RIGHT]), max2(0, a.high - by[TOP] - by[BOTTOM]) };
}

// The corners of a box that's smaller on all sides, or bigger if that's negative.
static void smaller_radii(const float radii[8], const float by[4], float to[8]) {
    for (int corner = 0; corner < 4; corner++) {
        const float side = by[corner == 0 || corner == 3 ? LEFT : RIGHT], end = by[corner < 2 ? TOP : BOTTOM];
        const int sharp = radii[2 * corner] <= 0 || radii[2 * corner + 1] <= 0;
        to[2 * corner] = sharp ? 0 : max2(0, radii[2 * corner] - side);
        to[2 * corner + 1] = sharp ? 0 : max2(0, radii[2 * corner + 1] - end);
    }
}

void fit_radii(float r[8], struct area area) {  // all corners get smaller, not only the two that don't fit
    const float sums[] = { r[0] + r[2], r[3] + r[5], r[4] + r[6], r[7] + r[1] };
    float less = 1;
    for (int side = 0; side < 4; side++)
        if (sums[side] > 0)
            less = min2(less, (side % 2 ? area.high : area.wide) / sums[side]);
    for (int i = 0; i < 8; i++)
        r[i] *= less;
}

struct look look_of(const struct style *s, struct area outer, const float border[4], const float padding[4]) {
    struct look look = { .style = s, .outer = area_of(dots_of(outer)) };
    memcpy(look.border, border, sizeof look.border);
    look.inner = smaller(look.outer, border);
    look.content = smaller(smaller(outer, border), padding);
    float *r = look.radii;
    for (int i = 0; i < 8; i++)
        r[i] = s->radius[i].px || s->radius[i].part || s->radius[i].kind == SUM ? max2(0, length_of(s->radius[i], i % 2 ? outer.high : outer.wide)) : 0;
    if (!is_round(r))
        return look;
    fit_radii(r, look.outer);
    smaller_radii(r, border, look.inner_radii);
    return look;
}

// Colors that run into each other.
static float at_of(const struct gradient_stop *stop, float whole, int is_round_about) {
    return is_round_about ? length_of(stop->at, 1) : whole > 0 ? length_of(stop->at, whole) / whole : 0;
}

void mix_shades(const struct shade *stops, int count, int by_alpha, uint32_t shades[SHADES]) {
    const float first = stops[0].at, whole = max2(stops[count - 1].at - first, 1e-5f);
    for (int i = 0, now = 0; i < SHADES; i++) {
        const float at = first + whole * i / (SHADES - 1);
        while (now < count - 2 && at >= stops[now + 1].at)
            now++;
        const struct shade *next = &stops[now + (count > 1)];
        const float wide = next->at - stops[now].at, by = wide > 0 ? max2(0, min2(1, (at - stops[now].at) / wide)) : 1;
        const uint32_t a = by_alpha ? multiplied(stops[now].color) : stops[now].color, b = by_alpha ? multiplied(next->color) : next->color;
        uint32_t color = 0;
        for (int part = 0; part < 32; part += 8)
            color |= (uint32_t)((a >> part & 255) * (1 - by) + (b >> part & 255) * by + 0.5f) << part;
        shades[i] = by_alpha ? color : multiplied(color);
    }
}

static void fill_shades(const struct gradient *g, float whole, uint32_t shades[SHADES], float *first, float *last) {
    struct shade stops[257] = { 0 };
    const int count = g->count < 256 ? g->count : 256;
    for (int i = 0; i < count; i++) {
        stops[i].color = g->stops[i].color;
        stops[i].at = g->stops[i].has_place ? at_of(&g->stops[i], whole, g->kind == CONIC) : i == 0 ? 0 : i == count - 1 ? 1 : NOTHING;
    }
    float most = stops[0].at;
    for (int i = 1; i < count; i++) {
        if (stops[i].at != NOTHING) {
            stops[i].at = most = max2(stops[i].at, most);  // they never go back
            continue;
        }
        int next = i;
        while (stops[next].at == NOTHING)
            next++;
        stops[i].at = most += (max2(stops[next].at, most) - most) / (next - i + 1);
    }
    *first = stops[0].at;
    *last = max2(stops[count - 1].at, *first + 1e-5f);
    mix_shades(stops, count, 1, shades);
    if (!g->repeats)
        shades[0] = multiplied(stops[0].color);  // everything in front of the first one has its color, even if the next ones are at the same place
}

static struct paint gradient_paint(const struct gradient *g, float w, float h, uint32_t shades[SHADES]) {
    struct paint paint = { .kind = g->kind, .alpha = 1, .colors = shades, .repeats = g->repeats };
    struct matrix m = same_place;  // from the box to the gradient, where the colors go from 0 to 1
    float whole = 1, first, last;
    if (g->kind == LINEAR) {
        float x = sinf(g->angle), y = -cosf(g->angle);
        if (g->to_x || g->to_y) {
            // In the direction of a corner, the color in the middle goes from one of the other corners to the other.
            x = g->to_x * (g->to_y ? h : 1), y = g->to_y * (g->to_x ? w : 1);
            const float size = sqrtf(x * x + y * y);
            x /= max2(size, 1e-6f), y /= max2(size, 1e-6f);
        }
        whole = max2(fabsf(w * x) + fabsf(h * y), 1e-3f);
        m = (struct matrix){ x / whole, 0, y / whole, 1, 0.5f - (w / 2 * x + h / 2 * y) / whole, 0 };
    } else {
        const float x = length_of(g->x, w), y = length_of(g->y, h);
        if (g->kind == RADIAL) {
            const float left = fabsf(x), right = fabsf(w - x), up = fabsf(y), down = fabsf(h - y);
            const int is_far = g->reach == W_farthest_corner || g->reach == W_farthest_side || !g->reach;
            float rx = is_far ? max2(left, right) : min2(left, right), ry = is_far ? max2(up, down) : min2(up, down);
            if (!g->reach) {
                rx = length_of(g->wide, w), ry = g->circle ? rx : length_of(g->high, h);
            } else if (g->reach == W_farthest_corner || g->reach == W_closest_corner) {
                if (g->circle)
                    rx = ry = sqrtf(rx * rx + ry * ry);
                else
                    rx *= sqrtf(2), ry *= sqrtf(2);
            } else if (g->circle) {
                rx = ry = is_far ? max2(rx, ry) : min2(rx, ry);
            }
            whole = max2(rx, 1e-3f);
            m = (struct matrix){ 1 / whole, 0, 0, 1 / max2(ry, 1e-3f), -x / whole, -y / max2(ry, 1e-3f) };
        } else {
            m = matrix_then((struct matrix){ 1, 0, 0, 1, -x, -y }, (struct matrix){ cosf(g->angle), -sinf(g->angle), sinf(g->angle), cosf(g->angle), 0, 0 });
        }
    }
    fill_shades(g, whole, shades, &first, &last);
    // The shades only go from the first color to the last one.
    paint.first = first;
    paint.last = last;
    paint.from_window = m;
    return paint;
}

// A picture of the background: how big one of them is, and where the first one goes.
struct tile { float w, h, x, y, step_x, step_y; };  // the steps are 0 if it doesn't repeat

static void repeat(word way, float room, float *size, float *at, float *step) {  // a round one has the right size already
    *step = 0;
    if (way == W_repeat || way == W_round) {
        *step = *size;
    } else if (way == W_space) {
        const float count = floorf(room / *size);
        if (count > 1)
            *step = *size + (room - count * *size) / (count - 1), *at = 0;
    }
}

static float rounded_size(float size, float room) {  // so that it fits a whole number of times
    return size > 0 ? room / max2(1, roundf(room / size)) : 0;
}

static struct tile tile_of(const struct image *image, struct file *file, struct area area, struct picture_size size, struct position at, struct repeats repeats) {
    float w = 0, h = 0, ratio = 0;
    if (image->kind == FROM_ADDRESS)
        picture_size(file, &w, &h, &ratio);
    w /= image->sharp ? image->sharp : 1, h /= image->sharp ? image->sharp : 1;
    float wide = size.fit ? NOTHING : length_of(size.wide, area.wide), high = size.fit ? NOTHING : length_of(size.high, area.high);
    const int is_free_w = wide == NOTHING && !size.fit, is_free_h = high == NOTHING && !size.fit;
    if (wide == NOTHING && high == NOTHING) {
        if (ratio && size.fit) {
            const int by_width = (area.wide / ratio <= area.high) != (size.fit == W_cover);
            wide = by_width ? area.wide : area.high * ratio;
            high = by_width ? area.wide / ratio : area.high;
        } else {
            wide = size.fit ? area.wide : w, high = size.fit ? area.high : h;
            picture_fill_in(&wide, &high, ratio, area.wide, area.high);
        }
    } else if (wide == NOTHING) {
        wide = ratio ? high * ratio : w ? w : area.wide;
    } else if (high == NOTHING) {
        high = ratio ? wide / ratio : h ? h : area.high;
    }
    if (repeats.x == W_round) {
        const float before = wide;
        wide = rounded_size(wide, area.wide);
        high = is_free_h && repeats.y != W_round && before > 0 ? high * wide / before : high;
    }
    if (repeats.y == W_round) {
        const float before = high;
        high = rounded_size(high, area.high);
        wide = is_free_w && repeats.x != W_round && before > 0 ? wide * high / before : wide;
    }
    struct tile t = { wide > 1e-9f ? max2(1, repeats.x == W_round ? wide : roundf(wide)) : 0, high > 1e-9f ? max2(1, repeats.y == W_round ? high : roundf(high)) : 0, 0, 0, 0, 0 };
    if (t.w <= 0 || t.h <= 0)
        return t;
    t.x = length_of(at.x, area.wide - t.w);
    t.y = length_of(at.y, area.high - t.h);
    repeat(repeats.x, area.wide, &t.w, &t.x, &t.step_x);
    repeat(repeats.y, area.high, &t.h, &t.y, &t.step_y);
    t.x = roundf(area.x + t.x);
    t.y = roundf(area.y + t.y);
    return t;
}

void paint_image(const struct image *image, struct area area, struct picture_size size, struct position position, struct repeats repeats,
                 struct area clip, const float radii[8]) {
    if (image->kind == NO_IMAGE)
        return;
    struct file *file = image->kind == FROM_ADDRESS ? page_file(image->address, image->length, PICTURES) : NULL;
    if (image->kind == FROM_ADDRESS && (!file || file->state != HERE))
        return;
    struct tile t = tile_of(image, file, area, size, position, repeats);
    if (t.w <= 0 || t.h <= 0 || t.w > 30000 || t.h > 30000)
        return;
    struct dots at = dots_of(clip);
    const struct dots one = { t.x, t.y, ceilf(t.w), ceilf(t.h) };
    const struct dots wanted = { t.step_x ? at.x : one.x, t.step_y ? at.y : one.y, t.step_x ? at.wide : one.wide, t.step_y ? at.high : one.high };
    at = dots_both(at, wanted);
    if (!dots_both(at, layer->clip).wide || !dots_both(at, layer->clip).high)
        return;
    static uint32_t shades[SHADES];
    struct paint paint;
    struct layer tile = { 0 };
    if (file) {
        paint = (struct paint){ .kind = PICTURE, .alpha = 1, .dots = picture_dots(file, one.wide, one.high), .wide = one.wide, .high = one.high };
        if (!paint.dots)
            return;
    } else {
        paint = gradient_paint(image->gradient, t.w, t.h, shades);
        if (at.wide > one.wide || at.high > one.high) {  // it repeats, so it's a picture now
            const struct dots own = { 0, 0, one.wide, one.high };
            layer_start(&tile, own);
            draw_area(own, NULL, &paint);
            layer = tile.below;
            paint = (struct paint){ .kind = PICTURE, .alpha = 1, .dots = tile.dots, .wide = own.wide, .high = own.high };
        }
    }
    const struct matrix back = { 1, 0, 0, 1, -t.x, -t.y };
    paint.from_window = paint.kind == PICTURE ? back : matrix_then(back, paint.from_window);
    paint.repeats_x = paint.kind == PICTURE && t.step_x, paint.step_x = t.step_x;
    paint.repeats_y = paint.kind == PICTURE && t.step_y, paint.step_y = t.step_y;
    if (is_round(radii) && at.wide == dots_of(clip).wide && at.high == dots_of(clip).high) {
        draw_round(clip, radii, &paint);
    } else {
        const struct clip before = clip_to(clip, radii);
        draw_area(at, NULL, &paint);
        clip_back(before);
    }
    free(tile.dots);
}

struct area box_by_word(const struct look *look, word box, float radii[8]) {
    const int is_content = box == W_content_box || box == W_fill_box, is_outer = !is_content && box != W_padding_box;
    memcpy(radii, is_outer ? look->radii : look->inner_radii, 8 * sizeof *radii);
    if (is_content) {
        const float padding[4] = { look->content.y - look->inner.y, look->inner.x + look->inner.wide - look->content.x - look->content.wide,
                                   look->inner.y + look->inner.high - look->content.y - look->content.high, look->content.x - look->inner.x };
        smaller_radii(look->inner_radii, padding, radii);
    }
    return is_outer ? look->outer : is_content ? look->content : look->inner;
}

// The same box, but as big as everything that's in it, and moved along when that's scrolled.
static struct look all_inside(const struct look *look) {
    struct look all = *look;
    const float border[4] = { -look->border[TOP], -look->border[RIGHT], -look->border[BOTTOM], -look->border[LEFT] };
    all.outer = smaller(look->reach, border);
    all.content = (struct area){ look->reach.x + look->content.x - look->inner.x, look->reach.y + look->content.y - look->inner.y,
                                 look->reach.wide - (look->inner.wide - look->content.wide), look->reach.high - (look->inner.high - look->content.high) };
    all.inner = look->reach;
    memset(all.radii, 0, sizeof all.radii);
    memset(all.inner_radii, 0, sizeof all.inner_radii);
    return all;
}

// One of the pictures. `usual` is the box whose corner it starts at. With `all`, it covers all of that.
static void paint_layer(const struct layers *l, int i, const struct look *look, word usual, const struct dots *all) {
    float radii[8];
    const word origin = l->origin_count ? l->origins[i % l->origin_count] : usual, clip = l->clip_count ? l->clips[i % l->clip_count] : W_border_box;
    const struct picture_size size = l->size_count ? l->sizes[i % l->size_count] : (struct picture_size){ 0, { .kind = AUTO }, { .kind = AUTO } };
    const struct position at = l->position_count ? l->positions[i % l->position_count] : (struct position){ 0 };
    const struct repeats repeats = l->repeat_count ? l->repeats[i % l->repeat_count] : (struct repeats){ W_repeat, W_repeat };
    struct area from = box_by_word(look->whole ? look->whole : look, origin, radii), to = box_by_word(look, clip, radii);
    if (l->attachment_count && l->attachments[i % l->attachment_count] == W_fixed)
        from = area_of(paint_view);
    if (all || clip == W_no_clip)
        to = area_of(all ? *all : layer->clip), memset(radii, 0, sizeof radii);
    paint_image(&l->images[i], from, size, at, repeats, to, radii);
}

struct mask mask_by_pictures(const struct node *n, const struct look *look, struct dots at) {
    const struct layers *m = look->style->mask;
    struct mask mask = { 0 };
    for (int i = m->image_count - 1; i >= 0; i--) {  // the first one is on top
        const struct image *image = &m->images[i];
        struct layer drawn;
        struct mask one;
        layer_start(&drawn, at);
        if (image->kind != FROM_ADDRESS || !svg_cut(n, image->address, image->length, W_mask, look->outer, &one)) {
            paint_layer(m, i, look, W_border_box, NULL);
            one = mask_of_layer(&drawn, m->attachment_count && m->attachments[i % m->attachment_count] == W_luminance);
        }
        free(drawn.dots);
        layer = drawn.below;
        const word how = m->blend_count ? m->blends[i % m->blend_count] : W_add;
        for (size_t k = 0; mask.cover && k < (size_t)at.wide * at.high; k++) {
            const int a = one.cover[k], b = mask.cover[k];
            one.cover[k] = (how == W_intersect ? a * b : how == W_subtract ? a * (255 - b) : how == W_exclude ? a * (255 - b) + b * (255 - a) : 255 * a + b * (255 - a)) / 255;
        }
        free(mask.cover);
        mask = one;
    }
    return mask;
}

static void paint_backgrounds(const struct look *still, struct dots *all) {
    const struct style *s = still->style;
    const int last = s->back.image_count ? s->back.image_count - 1 : 0;
    const struct look moving = still->reach.wide ? all_inside(still) : *still;
    float radii[8];
    for (int i = s->back.image_count; i >= 0; i--) {  // the first one is on top, and the color is behind all of them
        const int is_color = i == s->back.image_count, k = is_color ? last : i;
        const word attachment = s->back.attachment_count ? s->back.attachments[k % s->back.attachment_count] : W_scroll;
        const word clip = s->back.clip_count ? s->back.clips[k % s->back.clip_count] : W_border_box;
        const struct look *look = attachment == W_local ? &moving : still;
        const int is_inside = look == &moving && still->reach.wide;
        const struct clip before = is_inside ? clip_to(still->inner, still->inner_radii) : (struct clip){ 0 };
        if (is_color) {
            const struct paint paint = plain(s->background_color);
            if (all)
                draw_area(*all, NULL, &paint);
            else if (s->background_color >> 24)
                draw_round(box_by_word(look, clip, radii), radii, &paint);
            if (is_inside)
                clip_back(before);
            continue;
        }
        const word blend = s->back.blend_count ? s->back.blends[i % s->back.blend_count] : W_normal;
        layer->blend = blend == W_normal ? 0 : blend;  // shortcut: with what's behind the box, too, if its own background is see-through
        paint_layer(&s->back, i, look, W_padding_box, all);
        layer->blend = 0;
        if (is_inside)
            clip_back(before);
    }
}

void paint_background(const struct look *look, struct dots all) {
    paint_backgrounds(look, &all);
}

// Borders.
static float light_of(uint32_t color) {  // how bright it looks, from 0 to 1
    static const float parts[3] = { 0.0722f, 0.7152f, 0.2126f };
    float sum = 0;
    for (int i = 0; i < 3; i++) {
        const float c = (color >> 8 * i & 255) / 255.0f;
        sum += parts[i] * (c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f));
    }
    return sum;
}

static uint32_t brighter(uint32_t color, float more) {  // or darker, if that's negative
    const float r = (color >> 16 & 255) / 255.0f, g = (color >> 8 & 255) / 255.0f, b = (color & 255) / 255.0f, most = max2(r, max2(g, b));
    const float by = most > 0 ? max2(0, min2(1, most + more)) / most * 255.99f : 0;
    if (most == 0)
        return (color & 0xff000000) | (more > 0 ? 0x545454 : 0);
    return (color & 0xff000000) | (uint32_t)(r * by) << 16 | (uint32_t)(g * by) << 8 | (uint32_t)(b * by);
}

static uint32_t shaded(uint32_t color, int is_dark) {  // for borders that look like they stick out
    const int is_deep = light_of(color) <= light_of(0x202020);  // that doesn't get any darker, so both are brighter
    color = is_deep ? brighter(color, 0.33f) : color;
    return is_dark ? is_deep ? color : brighter(color, -0.33f) : light_of(color) > light_of(0xebebeb) ? color : brighter(color, 0.33f);
}

static uint32_t side_color(word style, uint32_t color, int side) {
    if (style != W_inset && style != W_outset)
        return color;
    return shaded(color, (side == TOP || side == LEFT) == (style == W_inset));
}

// As many dashes as fit best, with one at each end, or all around something. Returns how far they are apart.
static float best_gap(float length, float dash, float gap, int is_around) {
    const float count = floorf((length + (is_around ? 0 : gap)) / (dash + gap)), gaps = is_around ? count : count - 1;
    const float wide = gaps > 0 ? (length - count * dash) / gaps : length, narrow = (length - (count + 1) * dash) / max2(gaps + 1, 1);
    return narrow <= 0 || fabsf(wide - gap) < fabsf(narrow - gap) ? wide : narrow;
}

static float usual_dash(word style, float wide, float *gap) {
    *gap = style == W_dotted || wide >= 3 ? wide : 2 * wide;
    return style == W_dotted ? wide : wide >= 3 ? 2 * wide : 3 * wide;
}

static void paint_line(float x, float y, float to_x, float to_y, float wide, word style, uint32_t color) {
    const float length = fabsf(to_x - x) + fabsf(to_y - y), half = wide / 2;
    const int is_level = y == to_y, is_dotted = style == W_dotted;
    const struct paint paint = plain(color);
    struct shape shape = { 0 };
    float gap, dash = usual_dash(style, wide, &gap), at = 0;
    if (length <= 0 || wide <= 0)
        return;
    if (length <= 2 * dash)
        dash = length;
    else if (length <= 2 * dash + gap)
        gap *= length / (2 * dash + gap), dash *= length / (2 * dash + gap);
    else if (!is_dotted || wide > 3)
        gap = best_gap(length, dash, gap, 0);
    else
        at = -1;                     // small dots don't get another gap, and the first one is a bit outside
    for (; at < length - 0.01f && shape.parts.count < 10000; at += dash + gap) {
        const float from = max2(at, 0), to = min2(at + dash, length);
        if (is_dotted && wide > 3)
            shape_oval(&shape, is_level ? x + at + half : x, is_level ? y : y + at + half, half, half);
        else if (to > from)
            shape_round(&shape, is_level ? (struct area){ x + from, y - half, to - from, wide } : (struct area){ x - half, y + from, wide, to - from }, NULL);
    }
    draw_shape(&shape, same_place, SIMPLE, &paint);
    shape_free(&shape);
}

void paint_edge(struct area a, int side, word style, uint32_t color) {
    const int is_level = side == TOP || side == BOTTOM;
    const float wide = is_level ? a.high : a.wide;
    if (style == W_dashed || style == W_dotted) {
        if (is_level)
            paint_line(a.x, a.y + wide / 2, a.x + a.wide, a.y + wide / 2, wide, style, color);
        else
            paint_line(a.x + wide / 2, a.y, a.x + wide / 2, a.y + a.high, wide, style, color);
    } else if (style == W_double && wide >= 3) {
        const float line = roundf(wide / 3);
        draw_box((struct area){ a.x, a.y, is_level ? a.wide : line, is_level ? line : a.high }, color);
        draw_box((struct area){ is_level ? a.x : a.x + a.wide - line, is_level ? a.y + a.high - line : a.y, is_level ? a.wide : line, is_level ? line : a.high }, color);
    } else if ((style == W_groove || style == W_ridge) && wide >= 2) {
        const float half = roundf(wide / 2);
        draw_box((struct area){ a.x, a.y, is_level ? a.wide : half, is_level ? half : a.high }, shaded(color, style == W_groove));
        draw_box((struct area){ is_level ? a.x : a.x + half, is_level ? a.y + half : a.y, is_level ? a.wide : wide - half, is_level ? wide - half : a.high },
                 shaded(color, style == W_ridge));
    } else if (style != W_none && style != W_hidden) {
        draw_box(a, side_color(style, color, side));
    }
}

// The part of the border that belongs to one side, with the corners cut off.
static void side_shape(const struct look *l, int side, struct shape *shape) {
    const struct area o = l->outer, i = l->inner;
    const struct point out[4] = { { o.x, o.y }, { o.x + o.wide, o.y }, { o.x + o.wide, o.y + o.high }, { o.x, o.y + o.high } };
    struct point in[4] = { { i.x, i.y }, { i.x + i.wide, i.y }, { i.x + i.wide, i.y + i.high }, { i.x, i.y + i.high } };
    const int a = side, b = (side + 1) % 4;  // the corners at its ends
    for (int k = 0; k < 2 && is_round(l->radii); k++) {  // round corners reach further into the box
        const int corner = k ? b : a;
        const float bx = corner == 0 || corner == 3 ? l->border[LEFT] : l->border[RIGHT], by = corner < 2 ? l->border[TOP] : l->border[BOTTOM];
        const float rx = max2(l->radii[2 * corner], bx), ry = max2(l->radii[2 * corner + 1], by), more = bx > 0 && by > 0 ? max2(rx / bx, ry / by) : 1;
        in[corner].x = out[corner].x + (corner == 0 || corner == 3 ? 1 : -1) * (bx > 0 && by > 0 ? min2(bx * more, o.wide / 2) : bx > 0 ? bx : rx);
        in[corner].y = out[corner].y + (corner < 2 ? 1 : -1) * (bx > 0 && by > 0 ? min2(by * more, o.high / 2) : by > 0 ? by : ry);
    }
    shape_move(shape, out[a].x, out[a].y);
    shape_line(shape, out[b].x, out[b].y);
    shape_line(shape, in[b].x, in[b].y);
    shape_line(shape, in[a].x, in[a].y);
    shape_close(shape);
}

static void ring(struct shape *shape, const struct look *l, float from, float to) {  // a part of the border's width, like 0 to 0.33
    for (int k = 0; k < 2; k++) {
        float by[4], radii[8];
        for (int side = 0; side < 4; side++)
            by[side] = roundf(l->border[side] * (k ? to : from));
        smaller_radii(l->radii, by, radii);
        const size_t start = shape->points.count;
        shape_round(shape, smaller(l->outer, by), radii);
        // The inner one goes around in the other direction, so that nothing is left where both are in the same place.
        for (size_t a = start, z = shape->points.count - 2; k && a < z; a++, z--) {
            const struct point p = shape->points.items[a];
            shape->points.items[a] = shape->points.items[z];
            shape->points.items[z] = p;
        }
    }
}

static word used_style(const struct look *l, int side) {  // nothing can be carved into a line that's only one dot wide
    const word style = l->style->border_style[side];
    return (style == W_groove || style == W_ridge) && l->border[side] < 2 ? W_solid : style;
}

static void paint_border(const struct look *l) {
    const struct style *s = l->style;
    const float *w = l->border;
    uint32_t colors[4];
    int count = 0, is_same = 1, is_plain = 1, first = -1;
    for (int side = 0; side < 4; side++) {
        const word style = used_style(l, side);
        colors[side] = w[side] > 0 && style != W_none && style != W_hidden ? side_color(style, s->border_color[side], side) : 0;
        if (!(colors[side] >> 24))
            colors[side] = 0;
        count += colors[side] != 0;
        first = first < 0 && colors[side] ? side : first;
    }
    if (!count)
        return;
    for (int side = 0; side < 4; side++) {
        const word style = used_style(l, side);
        if (w[side] > 0)
            is_same &= colors[side] == colors[first] && style == used_style(l, first);
        if (colors[side])
            is_plain &= style == W_solid || style == W_inset || style == W_outset || (style == W_double && w[side] < 3);
    }
    const struct area o = l->outer, i = l->inner;
    if (!is_round(l->radii) && is_plain && (is_same || colors[first] >> 24 == 255)) {
        // Straight lines. Where two of different colors meet, the corner is cut from one end to the other.
        int needs_corners = 0;
        for (int side = 0; side < 4 && !is_same; side++)
            needs_corners |= w[side] > 0 && w[(side + 1) % 4] > 0 && colors[side] != colors[(side + 1) % 4];
        if (!needs_corners) {
            if (colors[TOP])
                draw_box((struct area){ o.x, o.y, o.wide, w[TOP] }, colors[TOP]);
            if (colors[BOTTOM])
                draw_box((struct area){ o.x, i.y + i.high, o.wide, w[BOTTOM] }, colors[BOTTOM]);
            if (colors[LEFT])
                draw_box((struct area){ o.x, i.y, w[LEFT], i.high }, colors[LEFT]);
            if (colors[RIGHT])
                draw_box((struct area){ i.x + i.wide, i.y, w[RIGHT], i.high }, colors[RIGHT]);
            return;
        }
    }
    const int is_double = s->border_style[first] == W_double && w[first] >= 3;
    if (is_same && (is_plain || is_double)) {
        struct shape shape = { 0 };
        const struct paint paint = plain(colors[first]);
        ring(&shape, l, 0, is_double ? 1 / 3.0f : 1);
        if (is_double)
            ring(&shape, l, 2 / 3.0f, 1);
        draw_shape(&shape, same_place, SIMPLE, &paint);
        shape_free(&shape);
        return;
    }
    for (int side = 0; side < 4; side++) {
        const word style = used_style(l, side);
        if (!colors[side])
            continue;
        if ((style == W_dashed || style == W_dotted) && !is_round(l->radii)) {
            paint_edge(side == TOP ? (struct area){ o.x, o.y, o.wide, w[TOP] } : side == BOTTOM ? (struct area){ o.x, i.y + i.high, o.wide, w[BOTTOM] }
                       : side == LEFT ? (struct area){ o.x, o.y, w[LEFT], o.high } : (struct area){ i.x + i.wide, o.y, w[RIGHT], o.high }, side, style, colors[side]);
            continue;
        }
        struct shape cut = { 0 }, shape = { 0 };
        side_shape(l, side, &cut);
        const struct paint paint = plain(colors[side]);
        if (style == W_dashed || style == W_dotted) {  // a thick line in the middle of the border
            float half[4], radii[8];
            for (int k = 0; k < 4; k++)
                half[k] = w[k] / 2;
            struct shape line = { 0 };
            smaller_radii(l->radii, half, radii);
            shape_round(&line, smaller(o, half), radii);
            const int is_dots = style == W_dotted && w[side] > 3;
            float length = 0, gap, dash = usual_dash(style, w[side], &gap);
            for (size_t k = 1; k + 1 < line.points.count; k++)
                length += hypotf(line.points.items[k].x - line.points.items[k - 1].x, line.points.items[k].y - line.points.items[k - 1].y);
            if (style == W_dashed || is_dots)
                gap = best_gap(length, dash, gap, 1);
            const float dashes[2] = { is_dots ? 0.01f : dash, is_dots ? dash + gap - 0.01f : gap };
            const struct stroke stroke = { .width = w[side], .miter = 4, .cap = is_dots ? W_round : W_butt, .join = W_miter, .dashes = dashes, .dash_count = 2 };
            shape_stroke(&shape, &line, &stroke);
            shape_free(&line);
        } else if (style == W_groove || style == W_ridge) {
            ring(&shape, l, 0, 0.5f);
        } else if (style == W_double && w[side] >= 3) {
            ring(&shape, l, 0, 1 / 3.0f);
            ring(&shape, l, 2 / 3.0f, 1);
        } else if (is_round(l->radii)) {
            ring(&shape, l, 0, 1);
        }
        struct mask mask = mask_of(&cut, same_place, SIMPLE, layer->clip);
        if (!mask.cover) {
            shape_free(&cut);
            shape_free(&shape);
            continue;
        }
        if (!shape.points.count) {
            draw_area(mask.at, &mask, &paint);
            free(mask.cover);
        } else {
            const struct clip before = clip_to_mask(mask);
            const int is_carved = style == W_groove || style == W_ridge;
            const int is_dark = (side == TOP || side == LEFT) == (style == W_groove);
            const struct paint outside = plain(is_carved ? shaded(s->border_color[side], is_dark) : colors[side]);
            draw_shape(&shape, same_place, SIMPLE, &outside);
            if (is_carved) {
                shape_clear(&shape);
                ring(&shape, l, 0.5f, 1);
                const struct paint inside = plain(shaded(s->border_color[side], !is_dark));
                draw_shape(&shape, same_place, SIMPLE, &inside);
            }
            clip_back(before);
        }
        shape_free(&cut);
        shape_free(&shape);
    }
}

static void paint_shadows(const struct look *look, int inside) {
    const struct shadow *list[32];
    int count = 0;
    for (const struct shadow *i = look->style->shadow; i && count < 32; i = i->next)
        if (i->inside == inside)
            list[count++] = i;
    while (count--) {                // the first one is on top
        const struct shadow *i = list[count];
        const float by = inside ? i->spread : -i->spread, all[4] = { by, by, by, by };
        struct area area = smaller(inside ? look->inner : look->outer, all);
        float radii[8];
        const float *before = inside ? look->inner_radii : look->radii;
        smaller_radii(before, all, radii);
        for (int k = 0; k < 8; k++)
            if (radii[k] > 0 && -by > before[k]) {  // nearly sharp corners have to stay that way in a much bigger shadow, but not round boxes
                const struct area own = inside ? look->inner : look->outer;
                const float less = 1 + before[k] / by, round = min2(1, 2 * min2(before[k & ~1] / own.wide, before[k | 1] / own.high));
                radii[k] = before[k] - by * (1 - less * less * less * (1 - round * round * round));
            }
        area.x += i->x, area.y += i->y;
        if (inside)
            draw_inner_shadow(look->inner, look->inner_radii, area, radii, i->blur, i->color);
        else
            draw_shadow(area, radii, i->blur, i->color, look->outer, look->radii);
    }
}

// Only the letters let the background through.
static void paint_through_text(const struct look *look, const struct box *b) {
    const struct dots at = dots_both(dots_of(look->outer), layer->clip);
    if (!at.wide || !at.high || !b)
        return;
    struct layer letters, back;
    layer_start(&letters, at);
    paint_text_as = 0xff000000;
    paint_text_of(b);
    paint_text_as = 0;
    layer = letters.below;
    struct mask mask = { at, malloc((size_t)at.wide * at.high + 1) };
    if (!mask.cover)
        page_failed("There isn't enough memory for that.");
    for (size_t i = 0; i < (size_t)at.wide * at.high; i++)
        mask.cover[i] = letters.dots[i] >> 24;
    free(letters.dots);
    layer_start(&back, at);
    paint_backgrounds(look, NULL);
    layer_end_masked(1, &mask);
    free(mask.cover);
}

void paint_look(const struct look *look, const struct box *b) {
    const struct style *s = look->style;
    if (s->shadow)
        paint_shadows(look, 0);
    if (!look->has_no_background && (s->background_color >> 24 || s->back.image_count)) {
        if (s->back.clip_count && s->back.clips[0] == W_text)
            paint_through_text(look, b);
        else
            paint_backgrounds(look, NULL);
    }
    if (s->shadow)
        paint_shadows(look, 1);
    paint_border(look);
}

static void paint_ring(const struct look *look, float out, float width, word style, uint32_t color) {  // out: how far it reaches from the box
    const float x = max2(out, width - look->outer.wide / 2), y = max2(out, width - look->outer.high / 2);  // it never gets thinner than that
    const float all[4] = { -y, -x, -y, -x };
    struct style as_border = *look->style;
    struct look around = { .style = &as_border, .outer = smaller(look->outer, all) };
    for (int side = 0; side < 4; side++) {
        around.border[side] = width;
        as_border.border_style[side] = style;
        as_border.border_color[side] = color;
    }
    around.inner = smaller(around.outer, around.border);
    smaller_radii(look->radii, all, around.radii);
    smaller_radii(around.radii, around.border, around.inner_radii);
    paint_border(&around);
}

void paint_outline(const struct look *look) {
    const struct style *s = look->style;
    if (outline_width_of(s) <= 0 || !(s->outline_color >> 24) || s->visibility != W_visible)
        return;
    if (s->outline_style != W_auto) {
        paint_ring(look, s->outline_offset + s->outline_width, s->outline_width, s->outline_style, s->outline_color);
        return;
    }
    // A dark line and a bright one, so that you see it on every page. It shows what gets the keys. Its place goes by
    // whether there's a border all around.
    struct look round = *look;
    const float *b = look->border, out = s->outline_offset + (min2(min2(b[TOP], b[BOTTOM]), min2(b[LEFT], b[RIGHT])) < 1);
    for (int i = 0; i < 8; i++)
        round.radii[i] = max2(2, look->radii[i]);
    paint_ring(&round, out + 1, 1, W_solid, 0xffffffff);
    paint_ring(&round, out, 2, W_solid, s->outline_color);
}
