// The browser's window: the address at the top, the page below it, and what happens when you type, click or scroll.
#include "paint.h"
#include "../programs/ask.h"
#include <ctype.h>
#include <setjmp.h>
#include <stdio.h>
#include <strings.h>

#define BAR      32          // how high the row with the address is
#define BUTTON   36          // how wide its buttons are
#define EDGE     8           // so close to the right side of the window, you get hold of the page's bar
#define VISITS   50          // how many pages it remembers
#define STEP     100         // how far the page moves with each step of the wheel
#define ROW      40          // and with an arrow key
#define PATIENCE (3 * TICKS_PER_SECOND)  // so long a new page waits for its style sheets
#define PAUSE    (TICKS_PER_SECOND / 4)  // pictures change where things are, but not more often than this
#define BLINK    (TICKS_PER_SECOND / 2)  // so long the cursor is there, and then it's gone just as long
#define SEARCH   "https://html.duckduckgo.com/html/?q="  // made for browsers without JavaScript

#define SHADE    0xff222222
#define DARK     0xff101010
#define FAINT    0xff666666
#define GREY     0xffaaaaaa
#define LIGHT    0xffeeeeee
#define GREEN    0xff44cc44

extern const uint8_t start_page[], start_page_end[];  // start.html

static struct visit {        // a page that you've been to
    char address[ADDRESS_ROOM];
    float scroll;
} visits[VISITS];
static int visit, last_visit;  // the current one, and the newest. The first one is the start page
static char coming[ADDRESS_ROOM], part[256];  // where the next page comes from, and which part of it you want to see
static int is_loading, goes_to = -1;  // the visit that it goes back to
static int is_answer, shows_answer;  // the next page is what a website says to a form, and so is the one that's open
static float wanted_scroll = -1;  // how far down you were there
static struct file *orders[FETCHES];  // what RYGAN is getting for this page. The first order is always for a page
static struct fetched fetched;
static char goes_on_to[ADDRESS_ROOM];  // some pages lead to another one by themselves
static uint64_t goes_on_at;  // in ticks, or 0 if this one doesn't
static int goes_on_soon;     // then nobody has seen it, and it doesn't count as a visit

static struct edit typed = { .text = (char[ADDRESS_ROOM]){ 0 }, .room = ADDRESS_ROOM, .is_fixed = 1 };
static int is_typing;        // an address. Otherwise, the page gets the keys
static float typed_x;        // how far the address is moved to the left, so that the cursor is always there to see
static uint64_t typed_at;    // when someone pressed a key or clicked for the last time

static struct layer window = { .fade = 1 };
static struct style letters = { .font_size = 14 };  // for the row at the top
static float scroll_x, scroll_y;
static struct node *on;      // the part of the page that the mouse is on
static const char *link;     // where it leads to, or NULL
static int mouse_x, mouse_y;
static enum { NOT_DOWN, SELECTING, MOVING_BAR, IN_FIELD, IN_ADDRESS } holds;  // what the button does while it's down
static float grabbed;        // where someone got hold of the bar, from its top
static int news;             // what isn't up to date: PAINT, PLACES, STYLES_TOO or FIELD, see page.h
static int is_shown;         // whether you can see this page already. Until then, the old one stays in the window
static uint64_t shown_by, next_places;  // when to stop waiting

static jmp_buf gave_up;
static const char *problem;
static int failures;         // how many pages in a row couldn't be shown

_Noreturn void page_failed(const char *why) {
    problem = why;
    longjmp(gave_up, 1);
}

static uint64_t now_is(void) { return ask(ASK_TICKS, 0, 0, 0, 0); }
static struct dots view(void) { return (struct dots){ 0, BAR, window.at.wide, window.at.high - BAR }; }

// Orders something from the web. `from` is the page that wants it, or nothing if it was you.
static void order(int number, const char *address, const char *from) {
    static struct wanted wanted;
    snprintf(wanted.address, sizeof wanted.address, "%s", address);
    snprintf(wanted.from, sizeof wanted.from, "%s", from);
    wanted.is_page = !number;
    ask(ASK_FETCH, number, (uint64_t)&wanted, 0, 0);
}

static void scroll_to(float x, float y) {
    if (!page_box)
        return;
    const struct dots v = view();
    x = roundf(max2(0, min2(x, page_box->reach_right - v.wide)));
    y = roundf(max2(0, min2(y, page_box->reach_bottom - v.high)));
    if (x != scroll_x || y != scroll_y)
        news |= PAINT;
    scroll_x = x, scroll_y = y;
    paint_scrolled(v, x, y);
}

static void set_name(void) {
    char title[200] = "", name[100] = "";
    size_t length = 0;
    for (const struct node *n = now.page.root; n; n = node_next(n, NULL))
        if (node_is(n, W_title)) {
            node_text(n, title, sizeof title);
            break;
        }
    for (const char *from = title; *from && length < sizeof name - 1; from++)
        if (!is_blank(*from))
            name[length++] = *from;
        else if (length && name[length - 1] != ' ')
            name[length++] = ' ';
    length -= length && name[length - 1] == ' ';
    ask(ASK_NAME, (uint64_t)(length ? name : now.address), length ? length : strlen(now.address), 0, 0);
}

// Finds out whether the page leads to another one by itself: <meta http-equiv="refresh" content="5; url=/there">.
static void look_where_it_goes_on(void) {
    goes_on_at = 0;
    for (const struct node *n = now.page.root; n && !goes_on_at; n = node_next(n, NULL)) {
        const char *kind = node_is(n, W_meta) ? node_value(n, W_http_equiv) : NULL, *to = kind ? node_value(n, W_content) : NULL;
        if (!to || strcasecmp(kind, "refresh"))
            continue;
        const int seconds = atoi(to);
        to += strcspn(to, ";,");
        to += strspn(to, ";, \t\n");
        to += strncasecmp(to, "url", 3) ? 0 : 3 + strspn(to + 3, "= \t\n");
        const int is_quoted = *to == '"' || *to == '\'';
        char link[ADDRESS_ROOM];
        snprintf(link, sizeof link, "%.*s", (int)(is_quoted ? strcspn(to + 1, to[0] == '"' ? "\"" : "'") : strlen(to)), to + is_quoted);
        memcpy(goes_on_to, now.base, sizeof goes_on_to);
        if (seconds < 0 || !follow_link(goes_on_to, *link ? link : now.address) || !scheme_of(goes_on_to))
            continue;
        goes_on_at = now_is() + seconds * TICKS_PER_SECOND + 1;
        goes_on_soon = seconds < 2;
    }
}

static void show_page(const uint8_t *data, size_t size, const char *address) {
    for (int i = 1; i < FETCHES; i++) {  // nobody needs the files of the old page any more
        ask(ASK_FETCH, i, 0, 0, 0);
        orders[i] = NULL;
    }
    on = NULL;
    link = NULL;
    holds = NOT_DOWN;
    select_nothing();
    scroll_x = scroll_y = 0;
    is_shown = 0;
    shown_by = now_is() + PATIENCE;
    news = PLACES;
    page_open(data, size, address);
    look_where_it_goes_on();
    set_name();
}

// A page of the browser's own. The arguments may have anything in them.
#define LOOK "<style>body{max-width:40em;margin:4em auto;font-family:sans-serif;line-height:1.5}</style>"
static void show_text(const char *format, const char *a, const char *b) {
    static char text[3 * ADDRESS_ROOM * 6], clean[2][ADDRESS_ROOM * 6];
    for (int i = 0; i < 2; i++) {
        size_t length = 0;
        for (const char *from = i ? b : a; *from && length < sizeof *clean - 7; from++)
            length += sprintf(clean[i] + length, *from == '<' || *from == '&' || *from == '"' ? "&#%d;" : "%c", *from);
        clean[i][length] = 0;
    }
    const int length = snprintf(text, sizeof text, format, clean[0], clean[1]);
    show_page((const uint8_t *)text, length, visits[visit].address);
}

// From now on, nobody types an address or waits for another page any more.
static void stop(void) {
    ask(ASK_FETCH, 0, 0, 0, 0);
    is_typing = is_loading = is_answer = goes_on_at = 0;
    goes_to = -1;
    news |= PAINT;
}

// Remembers which part of the page someone wants to see: what's behind the # in an address, where %20 is a space.
static void set_part(const char *anchor) {
    size_t length = 0;
    for (; *anchor && length < sizeof part - 1; anchor++) {
        unsigned code;
        if (*anchor == '%' && sscanf(anchor + 1, "%2x", &code) == 1 && code && anchor[1] && anchor[2])
            anchor += 2;
        else
            code = (unsigned char)*anchor;
        part[length++] = code;
    }
    part[length] = 0;
}

// If there's no part with this name, everything stays where it is.
static void show_part(void) {
    struct node *n = *part ? node_by_id(now.page.html, part, strlen(part)) : NULL;
    for (struct node *a = *part && !n ? now.page.root : NULL; a && !n; a = node_next(a, NULL))
        if (node_is(a, W_a) && node_value(a, W_name) && !strcmp(node_value(a, W_name), part))
            n = a;
    while (n && !n->box)
        n = n->parent;
    if (n)
        scroll_to(scroll_x, n->box->page_y);
}

// Starts loading a page. The old one stays until the new one is here.
static void go(const char *address, const char *from, const char *anchor, int to) {
    snprintf(coming, sizeof coming, "%s", address);
    stop();
    goes_to = to;
    set_part(anchor);
    is_loading = 1;
    order(0, coming, from);
}

// Sends what someone filled in, and shows what the website says to that.
static void send(const struct wanted *form) {
    stop();
    snprintf(coming, sizeof coming, "%s", form->address);
    *part = 0;
    is_loading = is_answer = 1;
    ask(ASK_FETCH, 0, (uint64_t)form, 0, 0);
}

// Back to a page that you've been to, or forward again.
static void go_to_visit(int to) {
    if (to < 0 || to > last_visit)
        return;
    visits[visit].scroll = scroll_y;
    if (to && (shows_answer || !now.address[0] || strcmp(visits[to].address, now.address))) {
        go(visits[to].address, "", "", to);
        return;
    }
    stop();
    visit = to;
    *part = 0;
    if (to)  // that was just another part of the same page
        scroll_to(0, visits[to].scroll);
    else
        show_page(start_page, start_page_end - start_page, "");
}

// Goes where someone typed. Without a dot or a colon it isn't an address, but something to look up.
static void go_typed(void) {
    char address[ADDRESS_ROOM * 3 + sizeof SEARCH], clean[ADDRESS_ROOM] = "";
    size_t length = 0;
    const char *from = typed.text + strspn(typed.text, " ");
    while (typed.length && typed.text[typed.length - 1] == ' ')
        typed.text[--typed.length] = 0;
    edit_move(&typed, typed.length, 0);
    if (!*from)
        return;
    const size_t host = strcspn(from, "/?#");
    if (scheme_of(from)) {
        snprintf(address, sizeof address, "%s", from);
    } else if (!strchr(from, ' ') && (strcspn(from, ".:") < host)) {
        // Computers without a name, or with a number after it, are mostly at home. They rarely know https.
        const int is_home = strspn(from, "0123456789.") >= host || strcspn(from, ":") < host;
        snprintf(address, sizeof address, "%s%s", is_home ? "http://" : "https://", from);
    } else {
        length = sprintf(address, SEARCH);
        for (; *from; from++)
            length += sprintf(address + length, isalnum((unsigned char)*from) ? "%c" : "%%%02X", (unsigned char)*from);
    }
    const char *anchor = strchr(address, '#');
    if (follow_link(clean, address))
        go(clean, "", anchor ? anchor + 1 : "", -1);
}

// Makes this the address of the current page. If it's still the same, that's a page that got loaded once more, unless it's new:
// a jump to another part of it, or the answer to a form.
static void arrive(const char *address, int is_new) {
    wanted_scroll = -1;
    shows_answer = is_answer;
    if (goes_to >= 0) {
        visit = goes_to;
        wanted_scroll = visits[visit].scroll;
    } else if (is_new || strcmp(address, visits[visit].address)) {
        visits[visit].scroll = scroll_y;
        if (visit == VISITS - 1)
            memmove(visits + 1, visits + 2, (VISITS - 2) * sizeof *visits);
        else
            visit++;
        last_visit = visit;
        visits[visit].scroll = 0;
    }
    snprintf(visits[visit].address, sizeof visits[visit].address, "%s", address);
    is_loading = is_answer = 0;
    goes_to = -1;
}

static void follow(const char *to) {
    char address[ADDRESS_ROOM];
    memcpy(address, now.base, sizeof address);
    if (!follow_link(address, to))
        return;
    const char *anchor = strchr(to, '#');
    if (!anchor || strcmp(address, now.address)) {
        go(address, now.address, anchor ? anchor + 1 : "", -1);
        return;
    }
    set_part(anchor + 1);
    stop();
    arrive(address, 1);
    if (*part)
        show_part();
    else
        scroll_to(0, 0);
}

// Finds the value of a line in the header of an answer.
static const char *header_line(const char *header, const char *name) {
    for (const char *line = header; (line = strchr(line, '\n')) && line[1] != '\r'; )
        if (starts(++line, name))
            return line + strlen(name) + strspn(line + strlen(name), " ");
    return "";
}

// What a website says in the first line, like 200 if everything is fine, or 404 if there's no such page.
static int status_of(const char *header) {
    return atoi(header + strcspn(header, " "));
}

// Gets what came for this order, with a 0 at the end. Returns NULL if there isn't enough memory for it.
static uint8_t *take(int order) {
    uint8_t *data = calloc(1, fetched.size + 1);
    ask(ASK_FETCHED, order, (uint64_t)&fetched, (uint64_t)data, 0);
    if (!data || *fetched.problem || !starts(header_line((char *)data, "content-encoding:"), "gzip"))
        return data;
    size_t length = 0;
    uint8_t *plain = unpack(data + fetched.body, fetched.size - fetched.body, &length), *all = calloc(1, fetched.body + length + 1);
    if (all) {
        memcpy(all, data, fetched.body);
        if (plain)
            memcpy(all + fetched.body, plain, length);
    }
    if (!plain)
        strcpy(fetched.problem, "The website's answer makes no sense.");
    fetched.size = fetched.body + length;
    free(plain);
    free(data);
    return all;
}

static uint8_t *page_data;   // what came for a page, until it's open

static void drop_page_data(void) {
    free(page_data);
    page_data = NULL;
}

static void take_page(void) {
    uint8_t *data = page_data = take(0);
    arrive(fetched.address, is_answer);
    if (!data || *fetched.problem) {
        *part = 0;
        ask(ASK_FETCH, 0, 0, 0, 0);
        show_text("<title>That didn't work</title>" LOOK "<h1>That didn't work</h1><p>%s<p>%s", data ? fetched.problem : "This page is too big for the browser.",
                  scheme_of(fetched.address) == 8 && strstr(fetched.problem, "answer")
                      ? "If this website is an old one, or one at home, type http:// before its address." : "");
        drop_page_data();
        return;
    }
    const char *type = header_line((char *)data, "content-type:");
    const size_t size = fetched.size - fetched.body;
    char status[8];
    sprintf(status, "%d", status_of((char *)data) % 1000);
    if (!size) {
        show_text("<title>%s</title>" LOOK "<h1>There's nothing on this page</h1><p>The website only says: %s", status, status);
    } else if (starts(type, "text/html") || starts(type, "application/xhtml") || !*type) {
        show_page(data + fetched.body, size, fetched.address);
    } else if (starts(type, "image/")) {
        show_text("<title>%s</title><body style='margin:0;background:#111'><img alt=\"RYGAN can't show this kind of picture\" src=\"%s\" "
                  "style='display:block;margin:auto;max-width:100%%;color:#eee'>", fetched.address, fetched.address);
    } else if (starts(type, "text/") || starts(type, "application/json") || starts(type, "application/xml")) {
        show_page((const uint8_t *)"<body>", 6, fetched.address);
        struct node *pre = node_new(ELEMENT), *text = node_new(TEXT);
        pre->name = W_pre;
        text->text = html_clean(data + fetched.body, size, &text->length);
        node_put(pre, NULL, text);
        node_put(now.page.body, NULL, pre);
        page_restyle();
    } else {
        show_text("<title>A file</title>" LOOK "<h1>This is a file, not a page</h1><p>To download it, type this in the terminal:<pre>get %s</pre>",
                  fetched.address, "");
    }
    drop_page_data();
}

static void take_file(int order) {
    struct file *f = orders[order];
    uint8_t *data = take(order);
    orders[order] = NULL;
    const char *type = data ? header_line((char *)data, "content-type:") : "";
    // Some websites send a page that says "not found" instead of a style sheet.
    if (!data || *fetched.problem || status_of((char *)data) != 200 || (f->kind == STYLES && starts(type, "text/html"))) {
        free(data);
        data = NULL;
        ask(ASK_FETCH, order, 0, 0, 0);
    } else {
        fetched.size -= fetched.body;
        memmove(data, data + fetched.body, fetched.size + 1);
    }
    page_take(f, data, fetched.size);
    news |= f->kind == STYLES ? STYLES_TOO : PLACES;
}

static void look_after_orders(void) {
    if (is_loading && ask(ASK_FETCHED, 0, (uint64_t)&fetched, 0, 0))
        take_page();
    if (goes_on_at && !is_loading && now_is() >= goes_on_at)
        go(goes_on_to, now.address, "", goes_on_soon ? visit : -1);
    for (int i = 1; i < FETCHES; i++) {
        if (orders[i] && ask(ASK_FETCHED, i, (uint64_t)&fetched, 0, 0))
            take_file(i);
        if (orders[i] || !(orders[i] = page_wants(scroll_y, scroll_y + view().high)))
            continue;
        orders[i]->state = ORDERED;
        order(i, orders[i]->address, now.address);
        news |= PAINT;  // the bar shows how many there are
    }
}

static float write(const char *text, float x, float base, uint32_t color) {
    return x + paint_letters(&letters, text, strlen(text), x, base, color);
}

static float width_of(const char *text) { return text_width(&letters, text, strlen(text)); }

// Where the page's own bar is, or nothing if all of it fits.
static struct area bar_of_page(void) {
    const struct dots v = view();
    if (!page_box || page_box->reach_bottom <= v.high)
        return (struct area){ 0 };
    const float high = max2(24, v.high * (float)v.high / page_box->reach_bottom);
    return (struct area){ v.wide - 7, v.y + scroll_y / (page_box->reach_bottom - v.high) * (v.high - high), 5, high };
}

static struct area field(void) { return (struct area){ 3 * BUTTON + 4, 4, window.at.wide - 3 * BUTTON - 12, BAR - 8 }; }

static void paint_top(void) {
    const float corners[8] = { 5, 5, 5, 5, 5, 5, 5, 5 }, base = 21;
    const struct area f = field();
    const struct paint inside = { .color = is_typing ? 0xff000000 : DARK, .alpha = 1 };
    draw_box((struct area){ 0, 0, window.at.wide, BAR }, SHADE);
    write("\u2190", 12, base, visit ? LIGHT : FAINT);
    write("\u2192", BUTTON + 12, base, visit < last_visit ? LIGHT : FAINT);
    write(is_loading ? "\u2715" : "\u21bb", 2 * BUTTON + 12, base, visit || is_loading ? LIGHT : FAINT);
    draw_round(f, corners, &inside);

    int files = 0, missing = 0;
    for (const struct file *i = now.files; i; i = i->next) {
        files += i->state != WANTED || !i->can_wait;
        missing += i->state == ORDERED || (i->state == WANTED && !i->can_wait);
    }
    if (is_loading || missing)  // how much of the page is here
        draw_box((struct area){ 0, BAR - 2, is_loading ? 40 : window.at.wide * (files - missing) / max2(files, 1), 2 }, GREEN);
    const struct clip before = clip_to((struct area){ f.x + 8, f.y, f.wide - 16, f.high }, NULL);
    if (is_typing) {
        const float x = f.x + 10 - typed_x, from = text_width(&letters, typed.text, edit_from(&typed)), to = text_width(&letters, typed.text, edit_to(&typed));
        draw_box((struct area){ x + from, f.y + 4, to - from, f.high - 8 }, 0xff335588);
        write(typed.text, x, base, LIGHT);
        draw_box((struct area){ x + (typed.cursor < typed.mark ? from : to), f.y + 4, 2, f.high - 8 }, GREEN);
    } else {
        const char *address = is_loading ? coming : visits[visit].address;
        write(*address ? address : "Type where you want to go", f.x + 10, base, *address ? GREY : FAINT);
    }
    clip_back(before);
}

static void paint(int only_field) {
    layer = &window;
    if (is_shown) {
        const struct area bar = bar_of_page();
        window.clip = view();
        if (only_field && now.focused && now.focused->box) {  // with the line around it
            const struct area a = outside_window(now.focused->box);
            window.clip = dots_both(view(), dots_of((struct area){ a.x - 4, a.y - 4, a.wide + 8, a.high + 8 }));
        }
        paint_page(view(), scroll_x, scroll_y);
        paint_open_list();
        if (bar.high)
            draw_round(bar, (float[8]){ 2, 2, 2, 2, 2, 2, 2, 2 }, &(struct paint){ .color = 0x80808080, .alpha = 1 });
        if (link) {  // where a click would lead to
            const float wide = min2(window.at.wide * 0.7f, width_of(link) + 16), y = window.at.high - 22;
            const struct area at = { 0, y, wide, 22 };
            draw_box(at, SHADE);
            const struct clip before = clip_to(at, NULL);
            write(link, 8, y + 16, GREY);
            clip_back(before);
        }
    }
    window.clip = window.at;
    paint_top();
    ask(ASK_DRAW, (uint64_t)window.dots, window.at.wide, window.at.high, 0);
}

// Some pages are empty until their scripts have made what you see.
static int needs_scripts(void) {
    int has_script = 0;
    for (const struct node *n = now.page.root; n; n = node_next(n, NULL))
        has_script |= node_is(n, W_script);
    for (const struct file *f = now.files; f; f = f->next)
        has_script &= f->kind == STYLES;
    return has_script && !page_texts.count;
}

// Gives everything on the page its place. What's in the middle of the window stays there, even if pictures above it get bigger.
static void find_places(void) {
    const struct dots v = view();
    const int is_first = !is_shown;
    struct node *middle = is_shown && scroll_y > 0 ? paint_find(v, scroll_x, scroll_y, v.wide / 2, v.y + v.high / 2) : NULL;
    while (middle && !middle->box)
        middle = middle->parent;
    for (const struct box *b = middle ? middle->box : NULL; b; b = b->parent)
        if (b->style->position == W_fixed || b->style->position == W_sticky)
            middle = NULL;
    const float before = middle ? middle->box->page_y : 0;
    const int gets_keys = is_first && page_start_focus();
    layout_page();
    paint_prepare();
    if (now.list.select && !now.list.select->box)  // the page doesn't show it any more
        now.list.select = NULL;
    is_shown = 1;
    paint_scrolled(v, scroll_x, scroll_y);
    if (wanted_scroll >= 0)
        scroll_to(0, wanted_scroll);
    else if (*part)
        show_part();
    else
        scroll_to(scroll_x, scroll_y + (gets_keys ? page_bring(now.focused) : middle && middle->box ? middle->box->page_y - before : 0));
    next_places = now_is() + PAUSE;
    news = (news & ~PLACES) | PAINT;
    if (is_first && needs_scripts() && !goes_on_at)
        show_text("<title>It needs JavaScript</title>" LOOK "<h1>This page needs JavaScript</h1><p>Its scripts make everything that you'd see here, and RYGAN's browser "
                  "can't run scripts yet.", "", "");
}

// What the mouse is on changes when it moves, and also when the page does. If that changes the look of something, everything
// gets a new place right away, because the old places go by the old look.
static void look_under_mouse(void) {
    const char *before = link;
    on = is_shown && mouse_y >= BAR ? paint_find(view(), scroll_x, scroll_y, mouse_x, mouse_y) : NULL;
    if (page_hover(on) & PLACES)
        find_places();
    link = page_link(on);
    if (link != before)
        news |= PAINT;
}

static int is_busy(void) {   // whether RYGAN is still getting something for this page
    for (int i = 1; i < FETCHES; i++)
        if (orders[i])
            return 1;
    return 0;
}

// Does everything that has to be done before the window is up to date. Returns 0 if that was nothing.
static int catch_up(void) {
    const uint64_t time = now_is();
    if (news & (PLACES | STYLES_TOO) && (is_shown ? time >= next_places || !is_busy() : !page_waits() || time >= shown_by)) {
        if (news & STYLES_TOO)
            page_restyle();
        news &= ~STYLES_TOO;
        if (is_shown || !page_waits() || time >= shown_by)  // a style sheet can ask for others
            find_places();
    }
    if (!(news & (PAINT | FIELD)))
        return 0;
    paint(!(news & PAINT));
    news &= ~(PAINT | FIELD);
    failures = 0;
    return 1;
}

// Does what's left to do after a click or a key on the page. Returns 0 if that wasn't for the page.
static int act(int result) {
    if (result & PLACES)
        find_places();
    news |= result & (PAINT | FIELD);
    if (result & LEAVES && now.form)
        send(now.form);
    else if (result & LEAVES)
        follow(now.link);
    return result & USED;
}

// The cursor in a field blinks, unless someone just typed something.
static void blink(void) {
    const int shows = !is_typing && (page_time - typed_at) / BLINK % 2 == 0;
    if (shows != now.shows_cursor && page_typing())
        news |= FIELD;
    now.shows_cursor = shows;
}

static void load_again(void) {
    if (visit)
        go(visits[visit].address, "", "", visit);
}

static void follow_cursor(void) {  // in the address
    const float place = text_width(&letters, typed.text, typed.cursor), room = field().wide - 24;
    typed_x = max2(place - room, min2(place, typed_x));
    typed_x = max2(0, min2(typed_x, width_of(typed.text) - room));
    news |= PAINT;
}

static void start_typing(int keep) {  // an address. What's there already is selected, so that the first letter takes its place
    if (!is_typing) {
        edit_key(&typed, KEY_ALL);
        edit_put(&typed, visits[visit].address, keep ? strlen(visits[visit].address) : 0);
        edit_key(&typed, KEY_ALL);
    }
    is_typing = 1;
    follow_cursor();
}

static size_t typed_letter(int x) {  // the one in the address that's closest to the mouse
    struct letters l = { .at = typed.text, .end = typed.text + typed.length, .style = &letters };
    const float at = x - field().x - 10 + typed_x;
    size_t place = 0;
    while (next_letter(&l) && at > l.x + l.wide / 2)
        place = l.at - typed.text;
    return place;
}

static void click_top(int x) {
    if (x < BUTTON) {
        go_to_visit(visit - 1);
    } else if (x < 2 * BUTTON) {
        go_to_visit(visit + 1);
    } else if (x < 3 * BUTTON) {
        if (is_loading)
            stop();
        else
            load_again();
    } else if (is_typing) {
        edit_move(&typed, typed_letter(x), 0);
        follow_cursor();
        holds = IN_ADDRESS;
    } else {
        start_typing(1);
    }
}

// The button went down.
static void press_button(void) {
    const struct area bar = bar_of_page();
    if (mouse_y < BAR) {
        click_top(mouse_x);
        return;
    }
    is_typing = 0;
    news |= PAINT;
    select_nothing();
    if (bar.high && mouse_x >= window.at.wide - EDGE) {
        holds = MOVING_BAR;
        grabbed = mouse_y >= bar.y && mouse_y < bar.y + bar.high ? mouse_y - bar.y : bar.high / 2;
    } else if (!act(page_click(on, mouse_x, mouse_y))) {
        holds = SELECTING;
        select_start(on, mouse_x, mouse_y);
    } else if (page_typing() && on == now.focused) {
        holds = IN_FIELD;
    }
}

static void drag(void) {
    const struct dots v = view();
    const struct area bar = bar_of_page();
    if (holds == MOVING_BAR && bar.high) {
        wanted_scroll = -1;
        *part = 0;
        scroll_to(scroll_x, (mouse_y - grabbed - v.y) / max2(1, v.high - bar.high) * (page_box->reach_bottom - v.high));
    }
    if (holds == SELECTING) {
        select_go_on(paint_find(v, scroll_x, scroll_y, mouse_x, max2(mouse_y, BAR)), mouse_x, mouse_y);
        news |= PAINT;
    }
    if (holds == IN_FIELD)
        act(page_drag(mouse_x, mouse_y));
    if (holds == IN_ADDRESS) {
        edit_move(&typed, typed_letter(mouse_x), 1);
        follow_cursor();
    }
}

// Moves what the mouse is on, or else the page.
static void scroll(float right, float down) {
    wanted_scroll = -1;
    *part = 0;
    if (page_scroll(on, right, down))
        news |= PAINT;
    else
        scroll_to(scroll_x + right, scroll_y + down);
    look_under_mouse();
}

static char text[64 << 10];  // on its way to the clipboard, or from there

static void copy(int cuts) {
    struct edit *e = is_typing ? &typed : page_typing();
    const int is_marked = e && e->cursor != e->mark;
    size_t length = is_marked ? e->is_secret ? 0 : edit_to(e) - edit_from(e) : is_typing ? typed.length : select_copy(text, sizeof text);
    if (length)
        ask(ASK_COPY, (uint64_t)(is_marked ? e->text + edit_from(e) : is_typing ? typed.text : text), length, 0, 0);
    if (length && is_marked && cuts && is_typing)
        edit_put(e, "", 0), follow_cursor();
    else if (length && is_marked && cuts)
        act(page_key(KEY_DELETE));
}

static void paste(void) {
    const size_t size = ask(ASK_PASTE, (uint64_t)text, sizeof text, 0, 0);
    size_t length = 0;
    for (size_t i = 0; i < size; i++)  // lines from Windows end with two characters
        if (text[i] != '\r')
            text[length++] = text[i];
    if (!is_typing && act(page_paste(text, length)))
        return;
    if (!is_typing)
        start_typing(0);
    edit_put(&typed, text, length);
    follow_cursor();
}

static void press_tab(int back) {
    is_typing = 0;
    news |= PAINT;
    if (!act(page_tab(back)))    // after the last part of the page comes the address, and then the first one
        start_typing(1);
    else
        scroll_to(scroll_x, scroll_y + page_bring(now.focused));
}

// Keys that the page doesn't need for itself.
static void press_window(uint32_t key) {
    const float page = view().high - 2 * ROW;
    if (key == KEY_UP || key == KEY_DOWN) {
        scroll(0, key == KEY_UP ? -ROW : ROW);
    } else if (key == KEY_PAGE_UP || key == KEY_PAGE_DOWN || key == ' ') {
        scroll(0, key == KEY_PAGE_UP ? -page : page);
    } else if (key == KEY_ALL) {
        select_all();
        news |= PAINT;
    } else if (key == KEY_LEFT || key == KEY_RIGHT) {
        scroll(key == KEY_LEFT ? -ROW : ROW, 0);
    } else if (key == KEY_HOME || key == KEY_END) {
        wanted_scroll = -1;
        *part = 0;
        scroll_to(scroll_x, key == KEY_HOME ? 0 : INFINITY);
    } else if (key == '\b' && !(now.focused && field_is(now.focused))) {  // someone who fills in a form doesn't want to lose that
        go_to_visit(visit - 1);
    } else if (key > ' ' && key < 127) {
        start_typing(0);
        edit_key(&typed, key);
        follow_cursor();
    }
}

static void press_key(uint32_t key) {
    typed_at = page_time;
    if (now.list.select && !is_typing) {
        act(page_key(key));
    } else if (key == KEY_ESCAPE) {
        stop();
        select_nothing();
        act(page_focus(NULL, 0));
    } else if (key == KEY_F5) {
        load_again();
    } else if (key == KEY_COPY || key == KEY_CUT) {
        copy(key == KEY_CUT);
    } else if (key == KEY_PASTE) {
        paste();
    } else if (key == KEY_LINE) {
        is_typing = 0;
        start_typing(1);
    } else if ((key & ~KEY_SHIFT) == '\t') {
        press_tab((key & KEY_SHIFT) != 0);
    } else if (is_typing && key == '\n') {
        go_typed();
    } else if (is_typing && edit_key(&typed, key)) {
        follow_cursor();
    } else if (!is_typing && act(page_key(key))) {
        scroll_to(scroll_x, scroll_y + (now.focused ? page_bring(now.focused) : 0));
    } else {
        press_window(key & KEY_SHIFT ? key & ~KEY_SHIFT : key);
    }
}

static void press(uint32_t key) {
    const uint32_t kind = key & 0xff;
    if (kind != KEY_CLICK && kind != KEY_DRAG && kind != KEY_MOVE && kind != KEY_WHEEL_UP && kind != KEY_WHEEL_DOWN) {
        press_key(key);
        return;
    }
    mouse_x = key >> 8 & 0xfff, mouse_y = key >> 20;
    if (kind == KEY_DRAG) {
        drag();
        return;
    }
    holds = NOT_DOWN;
    if (now.list.select && act(list_mouse(kind, mouse_x, mouse_y)) && mouse_y >= BAR)
        return;
    look_under_mouse();
    if (kind == KEY_CLICK) {
        typed_at = page_time;
        press_button();
    }
    if (kind == KEY_WHEEL_UP || kind == KEY_WHEEL_DOWN)
        scroll(0, kind == KEY_WHEEL_UP ? -STEP : STEP);
}

// Someone may have made the window bigger or smaller.
static void look_at_size(void) {
    const int wide = ask(ASK_COLUMNS, 0, 0, 0, 0) * 8, high = ask(ASK_ROWS, 0, 0, 0, 0) * 16;
    if (wide == window.at.wide && high == window.at.high)
        return;
    free(window.dots);
    window.at = (struct dots){ 0, 0, wide, high };
    window.dots = calloc((size_t)wide * high, sizeof *window.dots);
    if (!window.dots)
        exit(1);
    screen.wide = wide, screen.high = high - BAR;
    now.list.select = NULL;
    news |= STYLES_TOO | PLACES;
}

int main(int count, char **words) {
    words_start();
    fonts_start();
    letters.font = font_find(W_sans_serif, 400, 0);
    look_at_size();
    if (setjmp(gave_up)) {
        if (++failures > 3)
            return 1;
        page_rescue();
        drop_page_data();
        show_text("<title>That didn't work</title>" LOOK "<h1>This page is too much for RYGAN's browser</h1><p>%s", problem, "");
    } else {
        show_page(start_page, start_page_end - start_page, "");
        for (int i = 1; i < count; i++) {
            edit_put(&typed, " ", i > 1);
            edit_put(&typed, words[i], strlen(words[i]));
        }
        go_typed();
    }
    for (;;) {
        page_time = now_is();
        look_at_size();
        for (uint32_t key; (key = ask(ASK_KEY, 0, 0, 0, 0));)
            press(key);
        look_after_orders();
        blink();
        if (!catch_up())
            ask(ASK_SLEEP, 1, 0, 0, 0);
    }
}
