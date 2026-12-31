// Lays out pages without RYGAN, and compares that with what Chromium does. For page.html, the lines of page.txt say where it puts
// things: the number of a part of the page, how far it is from the left and from the top, and how wide and high it is. Number 0 is
// all that you can scroll to.
// It also runs the pages in test-scripts, and prints what their scripts say. test-pages.sh compares that with what they say in Chromium.
#include "browser/script.h"
#include <stdio.h>
#include <unistd.h>

_Noreturn void page_failed(const char *why) {
    printf("FAILED: %s\n", why);
    exit(1);
}

// Scripts can't leave this page.
void window_go(const char *address, int stays) { (void)address, (void)stays; }
void window_visit(const char *address, const char *state, int is_new) { (void)address, (void)state, (void)is_new; }
void window_back(int by) { (void)by; }
void window_show(const char *address) { (void)address; }
void window_restores(int wants) { (void)wants; }
void window_scrolled(void) {}
void window_leave(int result) { (void)result; }
const char *window_address(void) { return now.address; }
const char *window_state(void) { return NULL; }
const char *window_from(void) { return ""; }
int window_visits(void) { return 1; }
size_t window_remember(int what, char *text, size_t length) { (void)what, (void)text, (void)length; return 0; }
void window_wait(void) {}
void window_copy(const char *text, size_t length) { (void)text, (void)length; }
int window_ask(int kind, const char *text, struct edit *answer) { (void)kind, (void)text, (void)answer; return 0; }

static struct area place_of(const struct box *b) {
    if (!b)
        return (struct area){ 0 };
    float left = b->page_x, top = b->page_y, right = left + b->w, bottom = top + b->h;
    for (int i = 1; i < b->part_count; i++) {  // it goes on in the next column
        const struct stretch *part = &b->parts[i];
        left = min2(left, b->page_x + part->x);
        top = min2(top, b->page_y + part->y);
        right = max2(right, b->page_x + part->x + b->w);
        bottom = max2(bottom, b->page_y + part->y + part->h);
    }
    return (struct area){ left, top, right - left, bottom - top };
}

static void open_page(const char *name, const char *address) {
    static char text[1 << 20];
    FILE *page = fopen(name, "rb");
    if (!page)
        page_failed(name);
    page_open((uint8_t *)text, fread(text, 1, sizeof text, page), address, "");
    fclose(page);
}

// Returns how many parts of this page aren't where they should be.
static int check(const char *name) {
    char places[200];
    snprintf(places, sizeof places, "%.*s.txt", (int)(strlen(name) - strlen(".html")), name);
    FILE *list = fopen(places, "r");
    if (!list)
        page_failed(places);
    open_page(name, "http://test/");
    while (scripts_go_on())
        ;
    page_settle();
    for (struct file *f; (f = page_wants(0, INFINITY));)  // none of the pictures is there
        page_take(f, NULL, 0);
    news |= PLACES;
    page_settle();

    int wanted, number = -1, wrong = 0;
    float x, y, w, h;
    const struct node *n = now.page.root;
    while (fscanf(list, "%d %f %f %f %f", &wanted, &x, &y, &w, &h) == 5) {
        while (n && number < wanted) {
            n = node_next(n, NULL);
            number += n && n->kind == ELEMENT;
        }
        const struct area all = { 0, 0, max2(page_box->reach_right, screen.wide), max2(page_box->reach_bottom, screen.high) };
        const struct area at = wanted ? place_of(n ? n->box : NULL) : all;
        if (fabsf(at.x - x) < 0.6f && fabsf(at.y - y) < 0.6f && fabsf(at.wide - w) < 0.6f && fabsf(at.high - h) < 0.6f)
            continue;
        if (++wrong < 9)
            printf("FAILED: %s, part %d <%s>: it's at %.1f %.1f and has %.1f x %.1f dots, but it should be at %.1f %.1f with %.1f x %.1f\n",
                   name, wanted, n ? word_text(n->name) : "", at.x, at.y, at.wide, at.high, x, y, w, h);
    }
    fclose(list);
    return wrong;
}

static struct { struct node *node; const struct style *styles[3]; uint16_t asked; uint32_t state; } parts[20000];

// A small change to a page only gives new styles to some of its parts. All others must look as if they got new ones, too.
void __real_page_settle(void);
void __wrap_page_settle(void) {
    const int has_changed = news & NOT_SETTLED;
    __real_page_settle();
    if (!has_changed || !now.page.html || !now.page.html->style)
        return;
    const int news_before = news;
    size_t count = 0;
    for (struct node *n = now.page.root; n && count < sizeof parts / sizeof *parts; n = node_next(n, NULL)) {
        parts[count].node = n, parts[count].asked = n->asked, parts[count].state = n->state;
        parts[count].styles[0] = n->style, parts[count].styles[1] = n->before_style, parts[count].styles[2] = n->after_style;
        count += n->kind == ELEMENT;
    }
    const typeof(style_watcher) watcher = style_watcher;
    style_watcher = NULL;            // or changes and animations would start
    const size_t size = style_pool.size;
    change_looks(now.page.html, ALL_STYLES);
    style_rest(&now.page);
    const int are_new = style_pool.size < size;  // all of them, so there's nothing to compare
    for (size_t i = 0; i < count && !are_new; i++) {
        struct node *n = parts[i].node;
        if (n->style != parts[i].styles[0] || n->before_style != parts[i].styles[1] || n->after_style != parts[i].styles[2])
            fprintf(stderr, "FAILED: <%s class=\"%s\"> still has its old style\n", word_text(n->name), node_value(n, W_class) ? node_value(n, W_class) : "");
        n->asked = parts[i].asked, n->state = parts[i].state;
    }
    style_watcher = watcher;
    news = news_before;
}

// The files of these pages are beside them.
static void give(struct file *f, const char *page) {
    char path[300];
    const char *name = strrchr(f->address, '/');
    snprintf(path, sizeof path, "%.*s%s", (int)(strrchr(page, '/') - page), page, name ? name : "");
    FILE *file = name && name[1] ? fopen(path, "rb") : NULL;
    uint8_t *data = file ? calloc(1, 1 << 20) : NULL;
    const size_t size = data ? fread(data, 1, (1 << 20) - 1, file) : 0;
    f->type = "text/javascript";
    page_take(f, data, size);
    news |= f->kind == STYLES ? STYLES_TOO : PLACES;
    if (file)
        fclose(file);
}

// Runs the scripts of this page until nothing has happened for a while. What they say goes to stderr.
static void run_scripts(const char *name) {
    char address[300];
    snprintf(address, sizeof address, "http://test/%s", name + strlen("test-scripts/"));
    open_page(name, address);
    for (int quiet = 0, all = 0; quiet < 200 && all < 5000; quiet++, all++) {  // in milliseconds
        while (scripts_go_on() || scripts_tick() || scripts_frame())
            quiet = 0;
        page_settle();
        for (struct file *f; (f = page_wants(0, INFINITY)); quiet = 0)
            give(f, name);
        usleep(1000);
    }
}

int main(int count, char **pages) {
    int wrong = 0;
    screen.wide = 1280, screen.high = 728;
    words_start();
    fonts_start();
    for (int i = 1; i < count; i++)
        if (starts(pages[i], "test-scripts/"))
            run_scripts(pages[i]);
        else
            wrong += check(pages[i]);
    return wrong != 0;
}
