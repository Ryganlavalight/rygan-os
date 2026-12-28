// Keeps track of what a page needs from the web, and puts its style sheets into the right order.
#include "page.h"

struct page_state now;

struct file *page_file(const char *link, size_t length, int kind) {
    char address[ADDRESS_ROOM], copy[ADDRESS_ROOM];
    if (length >= sizeof copy)
        return NULL;
    memcpy(copy, link, length);
    copy[length] = 0;
    memcpy(address, now.base, sizeof address);
    if (!follow_link(address, copy))
        return NULL;
    for (struct file *f = now.files; f; f = f->next)
        if (f->kind == (typeof(f->kind))kind && !strcmp(f->address, address))
            return f;
    struct file *file = pool_take(&page_pool, sizeof *file), **last = &now.files;
    file->address = pool_copy(&page_pool, address, strlen(address));
    file->kind = kind;
    while (*last)
        last = &(*last)->next;
    *last = file;
    return file;
}

struct file *page_wants(void) {
    for (int kind = STYLES; kind <= FONTS; kind++)
        for (struct file *f = now.files; f; f = f->next)
            if (f->state == WANTED && f->kind == (typeof(f->kind))kind)
                return f;
    return NULL;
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
    for (struct file *f = now.files; f; f = f->next)
        free(f->data);
    now = (struct page_state){ 0 };
    pool_empty(&layout_pool);
    pool_empty(&style_pool);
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
