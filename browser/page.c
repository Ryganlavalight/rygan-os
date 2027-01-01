// Keeps track of what a page needs from the web, and puts its style sheets into the right order.
#define _GNU_SOURCE
#include "script.h"
#include "font.h"

struct page_state now;
int news;

// Links on pages that aren't written in UTF-8 have other numbers for their letters behind the question mark.
int page_follow(char address[ADDRESS_ROOM], const char *link) {
    char copy[ADDRESS_ROOM];
    const char *at = strchr(link, '?'), *end = link + strlen(link);
    size_t length = at ? at - link : 0;
    if (now.encoding < NO_TEXT || !at || length >= sizeof copy - 20)  // UTF-16 also uses the numbers of UTF-8
        return follow_link(address, link);
    for (memcpy(copy, link, length); at < end && length < sizeof copy - 20;) {
        const uint32_t letter = read_utf8(&at, end);
        const int byte = encoding_byte(now.encoding, letter);
        length += sprintf(copy + length, letter < 0x80 ? "%c" : byte < 0 ? "%%26%%23%d%%3B" : "%%%02X", letter < 0x80 || byte < 0 ? (int)letter : byte);
    }
    copy[length] = 0;
    return follow_link(address, copy);
}

// Makes the address of something on the page whole. What's in a style sheet goes by the address of that.
static void order_imports(const char *text, size_t length, const char *address);

static const char *whole_address(const char *link, size_t *length, char address[ADDRESS_ROOM]) {
    char copy[ADDRESS_ROOM];
    if (*length >= sizeof copy || !*length || *link == '#' || (*length > 5 && same(link, 5, "data:")))
        return link;
    memcpy(copy, link, *length);
    copy[*length] = 0;
    memcpy(address, now.base, ADDRESS_ROOM);
    if (!page_follow(address, copy))
        return link;
    *length = strlen(address);
    return address;
}

int css_links_stay;

const char *css_address(const char *link, size_t *length) {
    if (css_links_stay)
        return link;
    char address[ADDRESS_ROOM];
    const char *whole = whole_address(link, length, address);
    return whole == address ? pool_copy(read_pool(), address, *length) : link;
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

// Files that scripts have made.
static struct made { struct made *next; char *address; uint8_t *data; size_t size; } *made;

void page_keep(const char *address, const uint8_t *data, size_t size, int is_there) {
    for (struct made **at = &made, *m; (m = *at); at = &m->next)
        if (!strcmp(m->address, address)) {
            *at = m->next;
            heap_give_back(m->address, strlen(address) + 1);
            heap_give_back(m->data, m->size + 1);
            heap_give_back(m, sizeof *m);
            break;
        }
    if (!is_there || !heap_has(size))  // something that big can't be opened, but the page goes on
        return;
    struct made *new = heap_take(sizeof *new);
    *new = (struct made){ made, heap_take(strlen(address) + 1), heap_take(size + 1), size };
    strcpy(new->address, address);
    memcpy(new->data, data ? data : (const uint8_t *)"", size);
    made = new;
}

static void read_made(struct file *f) {
    const struct made *m = made;
    while (m && strcmp(m->address, f->address))
        m = m->next;
    uint8_t *data = m ? malloc(m->size + 1) : NULL;
    if (data)
        memcpy(data, m->data, m->size + 1);
    page_take(f, data, data ? m->size : 0);
}

static struct file *file_for(const char *link, size_t length, int kind, int is_wanted) {
    char address[ADDRESS_ROOM];
    uint32_t place = kind;
    while (length && is_blank(*link))
        link++, length--;
    link = whole_address(link, &length, address);
    if (!length)
        return NULL;
    for (size_t i = 0; i < length; i++)
        place = place * 31 + (uint8_t)link[i];
    for (struct file *f = now.by_address[place % 256]; f; f = f->same_place)
        if (f->kind == (typeof(f->kind))kind && !strncmp(f->address, link, length) && !f->address[length])
            return f;
    const int is_data = length > 5 && same(link, 5, "data:"), is_made = length > 5 && same(link, 5, "blob:");
    if (!is_data && !is_made && (!is_wanted || !scheme_of(link)))
        return NULL;
    struct file *file = pool_take(&page_pool, sizeof *file);
    file->address = pool_copy(&page_pool, link, length);
    file->kind = kind;
    fonts_news += kind == FONTS;
    file->same_place = now.by_address[place % 256];
    now.by_address[place % 256] = file;
    *now.last = file;
    now.last = &file->next;
    // Everyone on the way can change what comes without https, so a page with https can't use a script like that.
    if (kind != PICTURES && starts(now.address, "https://") && starts(link, "http://"))
        file->state = MISSING;
    if (is_data)
        read_data(file, link, length);
    if (is_made)
        read_made(file);
    return file;
}

struct file *page_file(const char *link, size_t length, int kind) { return file_for(link, length, kind, 1); }
struct file *page_known(const char *link, size_t length, int kind) { return file_for(link, length, kind, 0); }

const uint8_t *page_bytes(const char *link, size_t *size) {
    link += strspn(link, " \t\n");
    for (const struct made *m = made; m; m = m->next)
        if (!strcmp(m->address, link)) {
            *size = m->size;
            return m->data;
        }
    const struct file *f = strncasecmp(link, "data:", 5) ? NULL : page_known(link, strlen(link), PICTURES);
    *size = f ? f->size : 0;
    return f ? f->data : NULL;
}

struct file *page_wants(float top, float bottom) {
    struct file *best = NULL;
    float shortest = INFINITY;
    for (struct file *f = now.files; f; f = f->next) {
        if (f->state == WANTED && (f->kind == STYLES || f->kind == SCRIPTS))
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

int page_is_loading(void) {
    for (struct file *f = now.files; f; f = f->next)
        if (f->state == ORDERED || (f->state == WANTED && !f->can_wait))
            return 1;
    return 0;
}

uint32_t page_moves;

void page_take(struct file *file, uint8_t *data, size_t size) {
    file->data = data;
    file->size = size;
    file->state = data ? HERE : MISSING;
    if (file->kind == STYLES && data)
        order_imports((const char *)data, size, file->address);
    if (file->kind == FONTS) {
        news |= fonts_arrived(file);
        page_moves++;            // scripts can wait for it, even if the page doesn't use it
    }
}

static void close_page(void) {
    scripts_stop();
    uploads_forget();
    pictures_close();
    glass_forget();
    fonts_forget();
    filters_forget();
    for (struct file *f = now.files; f; f = f->next) {
        free(f->data);
        font_free(f->font);
    }
    now = (struct page_state){ 0 };
    now.last = &now.files;
    scrolled.count = 0;
    page_above.count = 0;
    made = NULL;
    layout_forget();
    styles_empty();
    pool_empty(&drawing_pool);
    nodes_forget();
    css_forget();
    chunks_empty();
    heap_empty();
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

static LIST(struct sheet *) sheets;  // those that count, in their order

// A style sheet can begin with others. Their rules come before its own, and all of them can be in a layer of the one that wants them.
static void add_sheet(const char *text, size_t length, const char *address, int stays, int depth, const struct import *in) {
    char base[ADDRESS_ROOM];
    memcpy(base, now.base, sizeof base);
    if (address)
        memcpy(now.base, address, strlen(address) + 1);
    const size_t start = css_look_for_imports(text, length), count = css_imports.count;
    struct import *imports = pool_take(read_pool(), count * sizeof *imports + 1);
    if (count)
        memcpy(imports, css_imports.items, count * sizeof *imports);
    if (count && memmem(text, start, "@layer", 6))
        ADD(&sheets) = css_sheet(text, start, now.base, stays);
    for (size_t i = 0; i < count && depth < 8; i++) {
        struct file *f = page_file(imports[i].address->text, imports[i].address->length, STYLES);
        if (f && f->state == HERE)
            add_sheet((const char *)f->data, f->size, f->address, 1, depth + 1, &imports[i]);
    }
    if (in && in->has_layer) {       // shortcut: those that this one begins with aren't in that layer, when a page needs it
        chars all = { 0 };
        static const char start[] = "@layer ";
        for (const char *c = start; *c; c++)
            ADD(&all) = *c;
        for (const struct token *a = in->layer.at; a < in->layer.end; a++)
            for (size_t i = 0; i < (a->kind == NAME ? a->length : 1); i++)
                ADD(&all) = a->kind == NAME ? a->text[i] : (char)a->name;
        ADD(&all) = '{';
        for (size_t i = 0; i < length; i++)
            ADD(&all) = text[i];
        ADD(&all) = '}';
        ADD(&sheets) = css_sheet(all.items, all.count, now.base, 0);
        free(all.items);
    } else {
        ADD(&sheets) = css_sheet(text, length, now.base, stays);
    }
    memcpy(now.base, base, sizeof base);
}

struct file *page_sheet(const struct node *n) {
    const char *href = node_value(n, W_href), *rel = node_value(n, W_rel);
    if (!href || n->space != HTML || !has_word(rel, "stylesheet") || has_word(rel, "alternate") || node_has(n, W_disabled) || !for_this_screen(n))
        return NULL;
    return page_file(href, strlen(href), STYLES);
}

// Orders what a style sheet begins with, so that nobody goes on before all of its rules are here.
static void order_imports(const char *text, size_t length, const char *address) {
    if (!memmem(text, length, "@import", 7))
        return;
    char base[ADDRESS_ROOM];
    memcpy(base, now.base, sizeof base);
    memmove(now.base, address, strlen(address) + 1);
    struct chunk *moment = chunk_new(4096), *before = read_into(moment);
    css_look_for_imports(text, length);
    for (size_t i = 0; i < css_imports.count; i++)
        page_file(css_imports.items[i].address->text, css_imports.items[i].address->length, STYLES);
    read_into(before);
    chunk_leave(moment);
    memcpy(now.base, base, sizeof base);
}

void page_look_for_sheets(void) {
    for (const struct node *n = now.page.root; n; n = node_next_whole(n, NULL))
        if (n->kind == ELEMENT && n->name == W_link)
            page_sheet(n);
        else if (n->kind == ELEMENT && n->name == W_style && n->first && for_this_screen(n))
            order_imports(n->first->text, n->first->length, now.base);
}

static void add_sheets(struct node *top) {
    const char *text;
    size_t size;
    for (struct node *n = top; n; n = node_next_seen(n, top)) {
        const int is_link = n->kind == ELEMENT && n->name == W_link;
        if (n->state & OWN_RULES && scripts) {
            text = !is_link || page_sheet(n) ? script_sheet(n, 0, &size) : NULL;
            if (text && for_this_screen(n))
                add_sheet(text, size, is_link ? page_sheet(n)->address : NULL, 0, 0, NULL);
            continue;
        }
        if (n->kind == ELEMENT && n->name == W_style && n->first && for_this_screen(n)) {
            const size_t length = node_text_length(n);
            char *text = pool_take(read_pool(), length + 1);
            node_text(n, text, length + 1);
            add_sheet(text, length, NULL, 0, 0, NULL);
        }
        const struct file *f = is_link ? page_sheet(n) : NULL;
        if (f && f->state == HERE)
            add_sheet((const char *)f->data, f->size, f->address, 1, 0, NULL);
    }
    for (int i = 0; top->state & HAS_SHEETS && scripts && (text = script_sheet(top, i, &size)); i++)
        add_sheet(text, size, NULL, 0, 0, NULL);
}

struct scope *page_rules_in(struct node *top) {
    struct chunk *moment = chunk_new(4096), *before = read_into(moment);
    sheets.count = 0;
    add_sheets(top);
    struct scope *rules = css_scope_of(sheets.items, sheets.count);
    read_into(before);
    chunk_leave(moment);
    return rules;
}

// Puts all rules together again. What's still missing gets onto the list of files.
void page_restyle(void) {
    struct scope *browser = style_start();
    css_use(browser, page_rules_in(now.page.root));
    int faces;
    const struct face *const *list = css_faces(NULL, &faces);
    fonts_use(list, faces);
    for (struct node *n = page_insides ? now.page.root : NULL; n; n = node_next_whole(n, NULL))
        if (n->state & IS_SHADOW) {
            struct scope *old = n->rules;
            n->rules = page_rules_in(n);
            css_scope_leave(old);
        }
    style_page(&now.page);
}

typeof(scrolled) scrolled;
typeof(page_above) page_above;

void page_scrolled(struct node *n) {
    page_moves++;
    for (size_t i = 0; i < scrolled.count; i++)
        if (scrolled.items[i] == n)
            return;
    if (scripts)
        ADD(&scrolled) = n;
}

void page_raise(struct node *n, int is_above) {
    size_t kept = 0;
    for (size_t i = 0; i < page_above.count; i++)
        if (page_above.items[i] != n)
            page_above.items[kept++] = page_above.items[i];
    page_above.count = kept;
    n->state &= ~IS_ABOVE;
    news |= LOOKS;
    if (!is_above)
        return;
    n->state |= IS_ABOVE;
    ADD(&page_above) = n;
}

int page_scroll_to(float x, float y) {
    if (!page_box)
        return 0;
    x = roundf(max2(0, min2(x, page_box->reach_right - paint_view.wide)));
    y = roundf(max2(0, min2(y, page_box->reach_bottom - paint_view.high)));
    const int moves = x != now.scroll_x || y != now.scroll_y;
    now.scroll_x = x, now.scroll_y = y;
    paint_scrolled(paint_view, x, y);
    if (moves) {
        news |= PAINT;
        page_scrolled(NULL);
    }
    return moves;
}

// What's in the middle of the window, if it moves with the page.
static struct node *middle_of_window(void) {
    const struct dots v = paint_view;
    struct node *middle = page_box && now.scroll_y > 0 ? paint_find(v, now.scroll_x, now.scroll_y, v.wide / 2, v.y + v.high / 2) : NULL;
    while (middle && !middle->box)
        middle = shown_parent(middle);
    for (const struct box *b = middle ? middle->box : NULL; b; b = b->parent)
        if (b->style->position == W_fixed || b->style->position == W_sticky)
            return NULL;
    return middle;
}

// The answers of @container go by sizes from the last layout. If some aren't right any more, what's in these parts gets new styles.
static int rooms_changed(void) {
    int count = 0;
    for (struct node *n = style_asks_for_rooms ? now.page.html : NULL; n; n = node_next_whole(n, NULL)) {
        const struct style *s = n->kind == ELEMENT && n->style && n->style->container_type != W_normal ? n->style : NULL;
        const struct box *b = s && s->apart & APART_WIDTH ? n->box : NULL;
        const float w = b ? b->w - across(b) + 1 : 0, h = b ? b->h - upright(b) + 1 : 0;
        if (!s || (fabsf(w - n->room_w) < 0.01f && (s->container_type != W_size || fabsf(h - n->room_h) < 0.01f)))
            continue;
        n->room_w = w, n->room_h = h;
        change_looks(n, ALL_STYLES);
        count++;
    }
    typeof(style_watcher) watcher = style_watcher;
    style_watcher = NULL;        // for scripts, these changes are a part of the ones before
    if (count)
        style_rest(&now.page);
    style_watcher = watcher;
    return count;
}

// That stays where it is, even if pictures above it get bigger.
void page_settle(void) {
    slots_settle_page();         // that can make more parts stale
    if (!(news & NOT_SETTLED))
        return;
    if (news & STYLES_TOO)
        page_restyle();
    else if (news & LOOKS)
        style_page(&now.page);
    else if (news & SOME_LOOKS && !style_rest(&now.page) && !(news & PLACES)) {
        news &= ~SOME_LOOKS;     // nothing looks different
        return;
    }
    struct node *middle = middle_of_window();
    const float before = middle ? middle->box->page_y : 0;
    layout_page();
    for (int looks = 0; looks < 10 && rooms_changed(); looks++)
        layout_page();
    paint_prepare();
    page_moves++;
    news = (news & ~NOT_SETTLED) | MOVED | PAINT;
    page_scroll_to(now.scroll_x, now.scroll_y + (middle && middle->box ? middle->box->page_y - before : 0));
}

void page_open(const uint8_t *data, size_t size, const char *address, const char *type) {
    close_page();
    words_start();
    memcpy(now.address, address, strlen(address) + 1);
    memcpy(now.base, address, strlen(address) + 1);
    size_t length;
    now.encoding = encoding_of(data, size, type, 1, -1);
    char *text = html_clean(data, size, now.encoding, &length);
    if (strstr(type, "/xhtml+xml"))
        text = html_from_xml(text, &length);
    news = STYLES_TOO | PLACES | TITLE;
    scripts_read(text, length);
}

void page_rescue(void) {
    extern char __start_fleeting[], __stop_fleeting[];
    style_rescue();
    memset(__start_fleeting, 0, __stop_fleeting - __start_fleeting);
    close_page();
}

const char *page_link(const struct node *on) {
    while (on && !(on->kind == ELEMENT && on->name == W_a && node_has(on, W_href)))
        on = shown_parent(on);
    return on ? node_value(on, W_href) : NULL;
}

static int moves(float *place, float by, float most) {
    const float before = *place;
    *place = max2(0, min2(max2(most, 0), before + by));
    return *place != before;
}

int page_scroll(struct node *on, float right, float down) {
    for (struct node *n = on; n; n = shown_parent(n)) {
        const struct style *s = n->box && n->kind == ELEMENT ? n->style : NULL;
        float most_right, most_down;
        if (!s || n == now.page.html || n == now.page.body)
            continue;
        field_measure(n);
        scroll_room(n->box, &most_right, &most_down);
        if ((right && (s->overflow_x == W_auto || s->overflow_x == W_scroll) && moves(&n->scroll_x, right, most_right))
            || (down && (s->overflow_y == W_auto || s->overflow_y == W_scroll) && moves(&n->scroll_y, down, most_down))) {
            page_scrolled(n);
            return 1;
        }
    }
    return 0;
}
