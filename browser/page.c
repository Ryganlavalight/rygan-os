// Keeps track of what a page needs from the web, and puts its style sheets into the right order.
#include "picture.h"

struct page_state now;

// Makes the address of something on the page whole. What's in a style sheet goes by the address of that.
const char *css_address(const char *link, size_t *length) {
    char address[ADDRESS_ROOM], copy[ADDRESS_ROOM];
    if (*length >= sizeof copy || !*length || *link == '#' || (*length > 5 && same(link, 5, "data:")))
        return link;
    memcpy(copy, link, *length);
    copy[*length] = 0;
    memcpy(address, now.base, sizeof address);
    if (!follow_link(address, copy))
        return link;
    *length = strlen(address);
    return pool_copy(&page_pool, address, *length);
}

static int digit_of(char c) {
    return is_digit(c) ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

// "data:image/png;base64,..." has the whole file in the address.
static void read_data(struct file *f, const char *link, size_t length) {
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const char *end = link + length, *at = memchr(link, ',', length);
    uint8_t *data = malloc(length + 1);
    size_t size = 0;
    f->state = MISSING;
    if (!at || !data) {
        free(data);
        return;
    }
    const int is_base64 = at - link >= 7 && same(at - 7, 7, ";base64");
    uint32_t bits = 0;
    int count = 0;
    for (at++; at < end; at++) {
        int c = (uint8_t)*at;
        if (c == '%' && end - at > 2 && digit_of(at[1]) >= 0 && digit_of(at[2]) >= 0) {
            c = digit_of(at[1]) << 4 | digit_of(at[2]);
            at += 2;
        }
        if (!is_base64) {
            data[size++] = c;
            continue;
        }
        const char *place = c ? strchr(letters, c) : NULL;
        if (!place)
            continue;
        bits = bits << 6 | (place - letters);
        count += 6;
        if (count >= 8)
            data[size++] = bits >> (count -= 8);
    }
    page_take(f, data, size);
}

struct file *page_file(const char *link, size_t length, int kind) {
    uint32_t place = kind;
    while (length && is_blank(*link))
        link++, length--;
    link = css_address(link, &length);
    if (!length)
        return NULL;
    for (size_t i = 0; i < length; i++)
        place = place * 31 + (uint8_t)link[i];
    for (struct file *f = now.by_address[place % 256]; f; f = f->same_place)
        if (f->kind == (typeof(f->kind))kind && !strncmp(f->address, link, length) && !f->address[length])
            return f;
    const int is_data = length > 5 && same(link, 5, "data:");
    if (!is_data && !scheme_of(link))
        return NULL;
    struct file *file = pool_take(&page_pool, sizeof *file);
    file->address = pool_copy(&page_pool, link, length);
    file->kind = kind;
    file->same_place = now.by_address[place % 256];
    now.by_address[place % 256] = file;
    *now.last = file;
    now.last = &file->next;
    if (is_data)
        read_data(file, link, length);
    return file;
}

struct file *page_wants(float top, float bottom) {
    struct file *best = NULL;
    float shortest = INFINITY;
    for (struct file *f = now.files; f; f = f->next) {
        if (f->state == WANTED && f->kind == STYLES)
            return f;
        const float distance = f->y ? max2(0, max2(top - f->y, f->y - bottom)) : 0;
        if (f->state == WANTED && distance < shortest && !(f->can_wait && distance > 2 * (bottom - top)))
            best = f, shortest = distance;
    }
    return best;
}

int page_waits(void) {
    for (struct file *f = now.files; f; f = f->next)
        if (f->kind == STYLES && (f->state == WANTED || f->state == ORDERED))
            return 1;
    return 0;
}

void page_take(struct file *file, uint8_t *data, size_t size) {
    file->data = data;
    file->size = size;
    file->state = data ? HERE : MISSING;
}

static void close_page(void) {
    pictures_close();
    for (struct file *f = now.files; f; f = f->next)
        free(f->data);
    now = (struct page_state){ 0 };
    now.last = &now.files;
    layout_forget();
    pool_empty(&style_pool);
    pool_empty(&drawing_pool);
    pool_empty(&page_pool);
}

static int has_word(const char *list, const char *name) {
    const size_t length = strlen(name);
    for (; list && *list; list++) {
        size_t size = 0;
        while (list[size] && !is_blank(list[size]))
            size++;
        if (size == length && same(list, size, name))
            return 1;
        list += size - (list[size] == 0);
    }
    return 0;
}

static int for_this_screen(const struct node *n) {
    const char *media = node_value(n, W_media);
    return !media || css_media(css_tokens(media, strlen(media)));
}

// A style sheet can begin with others. Their rules come before its own.
static void add_sheet(const char *text, size_t length, const char *address, int depth) {
    char base[ADDRESS_ROOM];
    memcpy(base, now.base, sizeof base);
    if (address)
        memcpy(now.base, address, strlen(address) + 1);
    css_look_for_imports(text, length);
    const size_t count = css_imports.count;
    struct tokens *imports = pool_take(&page_pool, count * sizeof *imports + 1);
    if (count)
        memcpy(imports, css_imports.items, count * sizeof *imports);
    for (size_t i = 0; i < count && depth < 8; i++) {
        struct file *f = page_file(imports[i].at->text, imports[i].at->length, STYLES);
        if (f && f->state == HERE)
            add_sheet((const char *)f->data, f->size, f->address, depth + 1);
    }
    css_add(text, length, FROM_PAGE);
    memcpy(now.base, base, sizeof base);
}

static void add_sheets(void) {
    for (struct node *n = now.page.root; n; n = node_next(n, NULL)) {
        if (n->kind != ELEMENT || (n->name != W_style && n->name != W_link))
            continue;
        const char *href = node_value(n, W_href), *rel = node_value(n, W_rel);
        if (n->name == W_style && n->first && for_this_screen(n)) {
            size_t length = 0;
            for (const struct node *t = n->first; t; t = t->after)
                length += t->length;
            char *text = pool_take(&page_pool, length + 1);
            node_text(n, text, length + 1);
            add_sheet(text, length, NULL, 0);
        }
        if (n->name == W_link && href && n->space == HTML && has_word(rel, "stylesheet") && !has_word(rel, "alternate") && !node_has(n, W_disabled)
            && for_this_screen(n)) {
            struct file *f = page_file(href, strlen(href), STYLES);
            if (f && f->state == HERE)
                add_sheet((const char *)f->data, f->size, f->address, 0);
        }
    }
}

// Puts all rules together again. What's still missing gets onto the list of files.
void page_restyle(void) {
    style_start();
    add_sheets();
    style_page(&now.page);
}

void page_open(const uint8_t *data, size_t size, const char *address) {
    close_page();
    words_start();
    memcpy(now.address, address, strlen(address) + 1);
    memcpy(now.base, address, strlen(address) + 1);
    size_t length;
    char *text = html_clean(data, size, &length);
    now.page = html_read(text, length, 0);
    if (now.page.base)
        follow_link(now.base, now.page.base);
    page_restyle();
}

void page_rescue(void) {
    extern char __start_fleeting[], __stop_fleeting[];
    style_rescue();
    memset(__start_fleeting, 0, __stop_fleeting - __start_fleeting);
    close_page();
}

const char *page_link(const struct node *on) {
    while (on && !(on->kind == ELEMENT && on->name == W_a && node_has(on, W_href)))
        on = on->parent;
    return on ? node_value(on, W_href) : NULL;
}

// Only parts with rules for the mouse matter here, with what's next to them and in them.
int page_hover(struct node *on) {
    struct node *highest[2] = { 0 }, *both = on, *top;
    if (on == now.hovered)
        return 0;
    for (; both && !(both->state & HOVERED); both = both->parent) {
        both->state |= HOVERED;
        highest[0] = both->state & HOVER_MATTERS ? both : highest[0];
    }
    for (struct node *n = now.hovered; n != both; n = n->parent) {
        n->state &= ~HOVERED;
        highest[1] = n->state & HOVER_MATTERS ? n : highest[1];
    }
    now.hovered = on;
    top = highest[0] && highest[1] ? both : highest[0] ? highest[0]->parent : highest[1] ? highest[1]->parent : NULL;
    if (!top || !now.page.html->style)
        return 0;
    if (++now.hover_count % 200 && top->kind == ELEMENT && top->parent->style)
        style_again(top);
    else
        style_page(&now.page);  // the old styles only go away when all of them do
    return 1;
}

// The field that a label is for.
static struct node *labeled(struct node *label) {
    const char *name = node_value(label, W_for);
    if (name)
        return node_by_id(label, name, strlen(name));
    for (struct node *n = label->first; n; n = node_next(n, label))
        if (field_kind(n))
            return n;
    return NULL;
}

int page_click(struct node *on) {
    for (struct node *n = on; n; n = n->parent) {
        if (node_is(n, W_summary) && node_is(n->parent, W_details)) {
            node_set(n->parent, W_open, node_has(n->parent, W_open) ? NULL : "", 0);
            style_page(&now.page);
            return 1;
        }
        struct node *field = node_is(n, W_label) ? labeled(n) : n;
        const int kind = field ? field_kind(field) : NO_FIELD;
        if (kind != CHECK_FIELD && kind != RADIO_FIELD) {
            if (kind || node_is(n, W_button) || node_is(n, W_a))
                return 0;
            continue;
        }
        if (node_has(field, W_disabled) || (kind == RADIO_FIELD && field->state & CHECKED))
            return 0;
        const char *name = node_value(field, W_name);
        for (struct node *other = kind == RADIO_FIELD && name ? now.page.root : NULL; other; other = node_next(other, NULL))  // only one of them
            if (field_kind(other) == RADIO_FIELD && node_value(other, W_name) && !strcmp(node_value(other, W_name), name))
                other->state &= ~CHECKED;
        field->state ^= CHECKED;
        style_page(&now.page);
        return 1;
    }
    return 0;
}

static int moves(float *place, float by, float most) {
    const float before = *place;
    *place = max2(0, min2(max2(most, 0), before + by));
    return *place != before;
}

int page_scroll(struct node *on, float right, float down) {
    for (struct node *n = on; n; n = n->parent) {
        const struct style *s = n->box && n->kind == ELEMENT ? n->style : NULL;
        float most_right, most_down;
        if (!s || n == now.page.html || n == now.page.body)
            continue;
        scroll_room(n->box, &most_right, &most_down);
        if ((right && (s->overflow_x == W_auto || s->overflow_x == W_scroll) && moves(&n->scroll_x, right, most_right))
            || (down && (s->overflow_y == W_auto || s->overflow_y == W_scroll) && moves(&n->scroll_y, down, most_down)))
            return 1;
    }
    return 0;
}
