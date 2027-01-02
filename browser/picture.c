// Finds out which pictures a page needs, and reads them. stb_image and libwebp do the hard part.
#include "picture.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_TGA
#define STBI_ASSERT(x) ((void)0)
#define STBI_MAX_DIMENSIONS 16384
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#pragma GCC diagnostic pop
#include "webp/decode.h"

#define MOST_DOTS (48u << 20)    // bytes for pictures that are ready to draw. More are made again when they're needed

struct picture {
    int w, h;
    struct node *svg;
    int is_broken, is_webp;
    int way_up;                  // from 1 to 8, see way_up()
    uint32_t *dots;              // in the size that it was asked for last
    int dots_w, dots_h;
    unsigned used;               // when that was
};

// Pages can come as gzip files. What's in those is compressed like a PNG, so stb_image can read it.
uint8_t *unpack(const uint8_t *data, size_t size, size_t *length) {
    enum { HAS_CHECK = 2, HAS_MORE = 4, HAS_NAME = 8, HAS_COMMENT = 16 };  // these come before it
    size_t at = 10;
    if (size < 18 || data[0] != 0x1f || data[1] != 0x8b || data[2] != 8)
        return NULL;
    if (data[3] & HAS_MORE)
        at += 2 + data[10] + data[11] * 256;
    for (int part = HAS_NAME; part <= HAS_COMMENT; part *= 2)
        if (data[3] & part) {
            while (at < size && data[at])
                at++;
            at++;
        }
    at += data[3] & HAS_CHECK ? 2 : 0;
    int count = 0;
    char *plain = at < size ? stbi_zlib_decode_noheader_malloc((const char *)data + at, size - at, &count) : NULL;
    *length = count;
    return (uint8_t *)plain;
}

// "a.png 1x, b.png 2x" or "small.jpg 300w, big.jpg 900w": the smallest one that's sharp in `shown` dots.
// `usual` is the one to take if there are only sharper ones, or NULL.
static const char *best_source(const char *list, float shown, const char *usual, size_t *length) {
    const char *best = NULL;
    int has_widths = 0;
    float best_sharp = 0;
    while (*list) {
        while (is_blank(*list) || *list == ',')
            list++;
        const char *start = list;
        while (*list && !is_blank(*list))
            list++;
        size_t size = list - start;
        while (size && start[size - 1] == ',')
            size--;
        float sharp = 1;
        if (list[-1] != ',' || list == start) {
            while (is_blank(*list))
                list++;
            if (is_digit(*list) || *list == '.') {
                sharp = read_float(&list, list + strlen(list));
                has_widths |= *list == 'w';
                sharp = *list == 'w' ? sharp / max2(shown, 1) : sharp;
            }
            while (*list && *list != ',')
                list++;
        }
        if (size && (!best || (best_sharp < 1 ? sharp > best_sharp : sharp >= 1 && sharp < best_sharp))) {
            best = start;
            best_sharp = sharp;
            *length = size;
        }
    }
    if (best && usual && !has_widths && best_sharp > 1) {
        *length = strlen(usual);
        return usual;
    }
    return best;
}

// "(max-width: 600px) 480px, 50vw": how wide the picture will be.
static float shown_width(const struct node *n) {
    const char *sizes = node_value(n, W_sizes);
    struct tokens t = css_tokens(sizes ? sizes : "", sizes ? strlen(sizes) : 0);
    while (t.at < t.end) {
        struct tokens one = css_split(&t, ','), size = one;
        const struct context c = { 0 };
        struct length length;
        while (size.at < size.end && size.at->kind != SIZED && size.at->kind != FUNCTION)
            size.at += size.at->kind == OPEN_ ? size.at->length + 2 : 1;
        const struct tokens query = { one.at, size.at };
        if (size.at < size.end && (query.at >= query.end || css_media(query)) && read_length(&size, &c, 0, &length))
            return length_of(length, screen.wide);
    }
    return screen.wide;
}

// A <picture> can offer several versions. This finds the first one that's for this screen, or returns NULL.
static const struct node *version_of(const struct node *n, const char **best, size_t *length) {
    for (const struct node *s = node_is(n->parent, W_picture) ? n->parent->first : NULL; s && s != n; s = s->after) {
        const char *list = node_is(s, W_source) ? node_value(s, W_srcset) : NULL, *media = node_value(s, W_media), *type = node_value(s, W_type);
        if (list && (!type || is_picture_type(type, strlen(type))) && (!media || css_media(css_tokens(media, strlen(media))))
            && (*best = best_source(list, shown_width(s), NULL, length)))
            return s;
    }
    return NULL;
}

const struct node *picture_sizes(const struct node *n) {
    const char *link;
    size_t length;
    const struct node *version = version_of(n, &link, &length);
    return version && (node_has(version, W_width) || node_has(version, W_height)) ? version : n;
}

static const char *source_of(struct node *n, size_t *length) {
    static const word names[] = { W_src, W_data_src, 0 };
    const char *best = NULL, *list = node_value(n, W_srcset);
    if (version_of(n, &best, length) || (list && (best = best_source(list, shown_width(n), node_value(n, W_src), length))))
        return best;
    if (n->name == W_video) {
        const char *poster = node_value(n, W_poster);
        *length = poster ? strlen(poster) : 0;
        return poster;
    }
    for (const word *name = names; *name; name++) {
        const char *link = node_value(n, n->name == W_object ? W_data : *name);
        if (link && *link && (*name == W_src || screen.no_scripts)) {  // the others are for scripts that load them later
            *length = strlen(link);
            return link;
        }
    }
    return NULL;
}

struct file *picture_file(struct node *n) {
    size_t length = 0;
    if (n->name != W_img && n->name != W_video && n->name != W_input && n->name != W_object && n->name != W_embed)
        return NULL;
    if (!n->file) {
        const char *link = source_of(n, &length);
        n->file = link ? page_file(link, length, PICTURES) : NULL;
        const char *loading = node_value(n, W_loading);
        if (n->file && loading)
            n->file->can_wait = same(loading, strlen(loading), "lazy");
    }
    return n->file;
}

int is_picture(struct node *n) {
    if (n->space == SVG)
        return n->name == W_svg;
    if (n->space != HTML)
        return 0;
    float w, h, ratio;
    switch (n->name) {
    case W_video: case W_iframe: case W_canvas: case W_audio: case W_embed:
        return 1;
    case W_img: {
        const struct file *f = picture_file(n);
        const char *alt = node_value(n, W_alt);
        return f ? f->state != MISSING && (f->state != HERE || picture_size(n->file, &w, &h, &ratio)) : !alt || !*alt;
    }
    case W_object: {
        const struct file *f = picture_file(n);
        return f ? f->state != MISSING && (f->state != HERE || picture_size(n->file, &w, &h, &ratio)) : !n->first;
    }
    default:
        return 0;
    }
}

void svg_size(const struct node *svg, float *w, float *h, float *ratio) {
    const word names[] = { W_width, W_height };
    float *sizes[] = { w, h };
    *w = *h = NOTHING;
    *ratio = 0;
    for (int i = 0; i < 2; i++) {
        const char *value = node_value(svg, names[i]);
        struct tokens t = css_tokens(value ? value : "", value ? strlen(value) : 0);
        struct length length;
        const struct context c = { NULL, NULL, 1 };
        if (read_length(&t, &c, NOT_NEGATIVE, &length) && !length_has_part(length))
            *sizes[i] = length_of(length, 0);
    }
    const char *view = node_value(svg, W_viewbox);
    if (*w != NOTHING && *h != NOTHING && *h > 0) {
        *ratio = *w / *h;
    } else if (view) {
        float numbers[4] = { 0 };
        const char *end = view + strlen(view);
        for (int i = 0; i < 4 && view < end; i++) {
            while (view < end && (is_blank(*view) || *view == ','))
                view++;
            numbers[i] = read_float(&view, end);
        }
        if (numbers[2] > 0 && numbers[3] > 0)
            *ratio = numbers[2] / numbers[3];
    }
}

static uint32_t number_at(const uint8_t *at, int size, int is_little) {
    uint32_t number = 0;
    for (int i = 0; i < size; i++)
        number = number << 8 | at[is_little ? size - 1 - i : i];
    return number;
}

// Photos are stored the way the camera was held, with a note that says which way is up: a number from 1 to 8. 1 is right already,
// 2 to 4 have to be mirrored or turned around, and from 5 on, the rows of the file are the columns of the picture.
// shortcut: "image-orientation: none" is ignored, when a page needs that
static int way_up(const uint8_t *data, size_t size) {
    const uint8_t *note = NULL, *end = data + size;
    size_t at = 0;
    if (size > 12 && data[0] == 0xff && data[1] == 0xd8)
        for (at = 2; at + 4 < size && data[at] == 0xff && data[at + 1] != 0xda && !note; at += 2 + number_at(data + at + 2, 2, 0))
            note = data[at + 1] == 0xe1 && at + 18 < size && !memcmp(data + at + 4, "Exif\0", 6) ? data + at + 10 : NULL;
    else if (size > 12 && !memcmp(data, "RIFF", 4))
        for (at = 12; at + 16 < size && !note; at += 8 + ((size_t)number_at(data + at + 4, 4, 1) + 1) / 2 * 2)
            note = !memcmp(data + at, "EXIF", 4) ? data + at + 8 + (memcmp(data + at + 8, "Exif\0", 6) ? 0 : 6) : NULL;
    else if (size > 12 && !memcmp(data, "\x89PNG", 4))
        for (at = 8; at + 16 < size && !note; at += 12 + (size_t)number_at(data + at, 4, 0))
            note = !memcmp(data + at + 4, "eXIf", 4) ? data + at + 8 : NULL;
    if (!note || end - note < 14)
        return 1;
    const int is_little = *note == 'I';
    const uint32_t first = number_at(note + 4, 4, is_little);
    const uint8_t *list = first < (size_t)(end - note) - 2 ? note + first : NULL;
    for (int i = 0; list && i < (int)number_at(list, 2, is_little) && end - list >= 14 + 12 * i; i++)
        if (number_at(list + 2 + 12 * i, 2, is_little) == 0x112) {
            const int way = number_at(list + 10 + 12 * i, 2, is_little);
            return way > 1 && way <= 8 ? way : 1;
        }
    return 1;
}

static struct picture *open_picture(struct file *f) {
    if (!f || f->state != HERE)
        return NULL;
    if (f->picture)
        return f->picture->is_broken ? NULL : f->picture;
    struct picture *p = f->picture = pool_take(&page_pool, sizeof *p);
    int parts;
    p->is_webp = WebPGetInfo(f->data, f->size, &p->w, &p->h);
    if (p->is_webp || stbi_info_from_memory(f->data, f->size, &p->w, &p->h, &parts)) {
        p->way_up = way_up(f->data, f->size);
        if (p->way_up > 4) {
            const int w = p->w;
            p->w = p->h, p->h = w;
        }
        return p;
    }
    size_t length;
    const char *start = memmem(f->data, f->size, "<svg", 4);
    if (start) {  // it's a drawing, and it's written like a part of a page
        char *text = html_clean(f->data, f->size, encoding_of(f->data, f->size, "", 0, UTF8), &length);
        const struct page drawing = html_read(text, length, 0);
        for (struct node *n = drawing.root; n && !p->svg; n = node_next(n, NULL))
            p->svg = n->kind == ELEMENT && n->space == SVG && n->name == W_svg ? n : NULL;
    }
    p->is_broken = !p->svg;
    return p->is_broken ? NULL : p;
}

struct node *picture_drawing(struct file *f) {
    const struct picture *p = open_picture(f);
    return p ? p->svg : NULL;
}

int picture_size(struct file *f, float *w, float *h, float *ratio) {
    const struct picture *p = open_picture(f);
    if (!p)
        return 0;
    if (p->svg) {
        svg_size(p->svg, w, h, ratio);
        *w = *w == NOTHING ? *h != NOTHING && *ratio ? *h * *ratio : 0 : *w;
        *h = *h == NOTHING ? *w && *ratio ? *w / *ratio : 0 : *h;
        return 1;
    }
    *w = p->w;
    *h = p->h;
    *ratio = (float)p->w / p->h;
    return 1;
}

void picture_fill_in(float *w, float *h, float ratio, float wide, float high) {
    if (*w && *h)
        return;
    const int by_width = *w || (!*h && (!ratio || wide / ratio <= high));
    if (!*w)
        *w = !ratio ? wide : by_width ? wide : (*h ? *h : high) * ratio;
    if (!*h)
        *h = !ratio ? high : by_width ? *w / ratio : high;
}

// Makes a picture smaller or bigger. Every new dot is made of all the old ones that it covers.
static void scale(const uint32_t *from, int w, int h, uint32_t *to, int new_w, int new_h) {
    const float step_x = (float)w / new_w, step_y = (float)h / new_h;
    float (*row)[4] = malloc(new_w * sizeof *row);
    if (!row)
        page_failed("There isn't enough memory for that.");
    for (int y = 0; y < new_h; y++) {
        float top = y * step_y, bottom = top + step_y;
        if (step_y < 1) {  // it gets bigger: mix the two closest rows
            const float middle = max2(0, min2((y + 0.5f) * step_y - 0.5f, h - 1));
            top = middle, bottom = middle + 1;
        }
        memset(row, 0, new_w * sizeof *row);
        float sum_y = 0;
        for (int sy = top; sy < bottom && sy < h; sy++) {
            const float part_y = min2(bottom, sy + 1) - max2(top, sy);
            const uint32_t *line = from + (size_t)sy * w;
            sum_y += part_y;
            for (int x = 0; x < new_w; x++) {
                float left = x * step_x, right = left + step_x, sum[4] = { 0 }, all = 0;
                if (step_x < 1) {
                    const float middle = max2(0, min2((x + 0.5f) * step_x - 0.5f, w - 1));
                    left = middle, right = middle + 1;
                }
                for (int sx = left; sx < right && sx < w; sx++) {
                    const float part = min2(right, sx + 1) - max2(left, sx);
                    const uint32_t c = line[sx];
                    for (int i = 0; i < 4; i++)
                        sum[i] += (c >> 8 * i & 255) * part;
                    all += part;
                }
                for (int i = 0; i < 4 && all > 0; i++)
                    row[x][i] += sum[i] / all * part_y;
            }
        }
        for (int x = 0; x < new_w; x++) {
            uint32_t c = 0;
            for (int i = 0; i < 4 && sum_y > 0; i++)
                c |= (uint32_t)(row[x][i] / sum_y + 0.5f) << 8 * i;
            to[(size_t)y * new_w + x] = c;
        }
    }
    free(row);
}

static unsigned uses;
static size_t dots_size;

static void forget_dots(struct picture *p) {
    if (p->dots)
        dots_size -= (size_t)p->dots_w * p->dots_h * 4;
    free(p->dots);
    p->dots = NULL;
}

void pictures_close(void) {
    for (struct file *f = now.files; f; f = f->next)
        if (f->picture)
            forget_dots(f->picture);
}

// Turns a picture so that the right side is up. It may come back in another block of memory.
static uint32_t *turn(uint32_t *dots, int way, int *w, int *h) {
    const int from_right = way == 2 || way == 3 || way == 7 || way == 8, from_below = way == 3 || way == 4 || way == 6 || way == 7;
    if (!dots || way < 2)
        return dots;
    const int from_w = *w, from_h = *h, is_turned = way > 4;
    uint32_t *right = malloc((size_t)from_w * from_h * 4);
    for (int i = 0; right && i < from_h; i++)
        for (int k = 0; k < from_w; k++) {
            const int x = from_right ? from_w - 1 - k : k, y = from_below ? from_h - 1 - i : i;
            right[is_turned ? (size_t)x * from_h + y : (size_t)y * from_w + x] = dots[(size_t)i * from_w + k];
        }
    free(dots);
    *w = is_turned ? from_h : from_w, *h = is_turned ? from_w : from_h;
    return right;
}

static uint32_t *decode(const uint8_t *data, size_t size, int is_webp, int *w, int *h) {
    int parts;
    uint32_t *dots = (uint32_t *)(is_webp ? WebPDecodeRGBA(data, size, w, h) : stbi_load_from_memory(data, size, w, h, &parts, 4));
    for (size_t i = 0; dots && i < (size_t)*w * *h; i++) {  // red and blue change places, and the colors are multiplied by alpha
        const uint32_t c = dots[i];
        dots[i] = multiplied((c & 0xff00ff00) | (c & 255) << 16 | (c >> 16 & 255));
    }
    return dots;
}

static uint32_t *read_dots(const struct file *f, int *w, int *h) {
    return turn(decode(f->data, f->size, f->picture->is_webp, w, h), f->picture->way_up, w, h);
}

// A photo can be so big that there's only room for it once. So it's cut and made smaller first, and turned at the end.
uint32_t *picture_of_file(const uint8_t *data, size_t size, int *wide, int *high, int *real_w, int *real_h) {
    const int way = way_up(data, size), is_turned = way > 4;
    int w, h;
    uint32_t *all = decode(data, size, WebPGetInfo(data, size, &w, &h), &w, &h);
    if (all && real_w) {  // all of it should be there. If it's small, it stays as it is
        *real_w = is_turned ? h : w;
        *real_h = is_turned ? w : h;
        const int is_wide = (int64_t)*real_w * *high > (int64_t)*real_h * *wide, fits = *real_w <= *wide && *real_h <= *high;
        const int new_wide = fits ? *real_w : is_wide ? *wide : max2(1, (int64_t)*real_w * *high / *real_h);
        *high = fits ? *real_h : is_wide ? max2(1, (int64_t)*real_h * *wide / *real_w) : *high;
        *wide = new_wide;
    }
    int new_w = is_turned ? *high : *wide, new_h = is_turned ? *wide : *high;
    uint32_t *dots = all ? malloc((size_t)new_w * new_h * 4) : NULL;
    if (dots) {
        const int is_wide = (int64_t)w * new_h > (int64_t)h * new_w;  // for the screen, so its left and right edges go
        const int part_w = is_wide ? max2(1, (int64_t)h * new_w / new_h) : w, part_h = is_wide ? h : max2(1, (int64_t)w * new_h / new_w);
        for (int y = 0; y < part_h; y++)
            memmove(all + (size_t)y * part_w, all + (size_t)(y + (h - part_h) / 2) * w + (w - part_w) / 2, (size_t)part_w * 4);
        scale(all, part_w, part_h, dots, new_w, new_h);
    }
    free(all);
    return turn(dots, way, &new_w, &new_h);
}

static const uint32_t *picture_dots(struct file *f, int w, int h) {
    struct picture *p = open_picture(f);
    if (!p || w <= 0 || h <= 0 || (size_t)w * h * 4 > MOST_DOTS)
        return NULL;
    p->used = ++uses;
    if (p->dots && p->dots_w == w && p->dots_h == h)
        return p->dots;
    forget_dots(p);
    while (dots_size + (size_t)w * h * 4 > MOST_DOTS) {
        struct picture *oldest = NULL;
        for (struct file *o = now.files; o; o = o->next)
            if (o->picture && o->picture->dots && (!oldest || o->picture->used < oldest->used))
                oldest = o->picture;
        if (!oldest)
            break;
        forget_dots(oldest);
    }
    int real_w = w, real_h = h;
    uint32_t *all = p->svg ? svg_dots(p->svg, w, h) : read_dots(f, &real_w, &real_h), *dots = NULL;
    if (all) {
        dots = real_w == w && real_h == h ? all : malloc((size_t)w * h * 4);
        if (dots && dots != all)
            scale(all, real_w, real_h, dots, w, h);
        if (dots != all)
            free(all);
    }
    if (!dots) {
        p->is_broken = !all;
        return NULL;
    }
    p->dots = dots;
    p->dots_w = w;
    p->dots_h = h;
    dots_size += (size_t)w * h * 4;
    return dots;
}

struct paint picture_paint(struct file *f, int w, int h) {
    static const uint32_t some;
    const struct picture *p = open_picture(f);
    const uint32_t *dots = !draw_notes ? picture_dots(f, w, h) : p && w > 0 && h > 0 ? &some : NULL;
    return (struct paint){ .kind = PICTURE, .alpha = 1, .dots = dots, .what = (uintptr_t)f, .wide = w, .high = h };
}
