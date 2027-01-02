// The browser's window: the address at the top, the page below it, and what happens when you type, click or scroll.
#include "script.h"
#include "../programs/ask.h"
#include <ctype.h>
#include <setjmp.h>
#include <stdio.h>
#include <strings.h>

#define BAR      32          // how high the row with the address is
#define BUTTON   36          // how wide its buttons are
#define EDGE     8           // so close to the right side of the window, you get hold of the page's bar
#define VISITS   50          // how many pages it remembers
#define FILES    8           // so many of the orders are for the files of a page. The next ones, up to this one,
#define REQUESTS 16          // are for what scripts want, because some of that takes forever. The last ones are for pages, like the first
#define STEP     100         // how far the page moves with each step of the wheel
#define ROW      40          // and with an arrow key
#define PATIENCE (3 * TICKS_PER_SECOND)  // so long a new page waits for its style sheets
#define PAUSE    (TICKS_PER_SECOND / 4)  // pictures change where things are, but not more often than this
#define BLINK    (TICKS_PER_SECOND / 2)  // so long the cursor is there, and then it's gone just as long
#define STATE_ROOM (1 << 20)  // for what scripts want to remember about each visit
#define SEARCH   "https://html.duckduckgo.com/html/?q="  // made for browsers without JavaScript

#define SHADE    0xff222222
#define DARK     0xff101010
#define FAINT    0xff666666
#define GREY     0xffaaaaaa
#define LIGHT    0xffeeeeee
#define GREEN    0xff44cc44

extern const uint8_t start_page[], start_page_end[];  // start.html

static struct visit {        // a page that you've been to
    char address[ADDRESS_ROOM];  // with what's behind the #
    float scroll;
    int is_manual;           // the page itself takes care of where it's scrolled to when you come back
    int page;                // visits with the same number are the same page, but maybe another part of it
    char *state;             // what the page's scripts want to know when you come back, or NULL
} visits[VISITS];
static int visit, last_visit;  // the current one, and the newest. The first one is the start page
static int pages, open_page;  // how many there were, and the number of the one that's open
static char coming[ADDRESS_ROOM], coming_from[ADDRESS_ROOM], came_from[ADDRESS_ROOM];  // the next page, and which page led there, and to this one
static char part[256];       // which part of it you want to see
static int is_loading, goes_to = -1;  // the visit that it goes back to
static int is_answer;        // the next page is what a website says to a form
static int goes_back;        // so far a script wants to go back or forward, once it's done
static float wanted_scroll = -1;  // how far down you were there
static struct file *orders[FILES];  // what RYGAN is getting for this page
static int page_order;       // the order for the next page: the first one, or one of the last ones, because a file can still come in with the others
static char is_saving[FETCHES];  // what comes with this order isn't a page, but a file for RYGAN's disk
static int asked[FETCHES];   // the numbers of the requests that the others are for, see net.c
static int is_leaving;       // the page's scripts get to know that it's over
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
static char link[ADDRESS_ROOM];  // where the part that the mouse is on leads to
static int mouse_x, mouse_y;
static enum { NOT_DOWN, SELECTING, MOVING_BAR, IN_FIELD, IN_ADDRESS } holds;  // what the button does while it's down
static float grabbed;        // where someone got hold of the bar, from its top
static int is_down;          // the button, on a page with scripts
static float wheeled;        // how far the wheel wants to go
static char saving[200];     // which file that is, or nothing
static uint64_t next_saving;  // when it's time to say how much of it is here
static char note[400];       // something that someone should know. It goes with the next key or click
static uint64_t noted_at;
static const char *told = "";  // what's at the bottom of the window right now
static struct node *gets_file;  // the field that someone chooses a file for
static int FLEETING is_painted;  // whether what the notes about the last picture say is in the window
static int is_shown;         // whether you can see this page already. Until then, the old one stays in the window
static int is_new;           // the page isn't completely read yet
static uint64_t stopped_at;  // when a script of this page had to be stopped, or 0
static uint64_t opened_at, next_places, next_frame;  // when the page came, when things get their next new places, and when scripts can move something again

static jmp_buf gave_up;
static const char *problem;
static int failures;         // how many pages in a row couldn't be shown

_Noreturn void page_failed(const char *why) {
    problem = why;
    longjmp(gave_up, 1);
}

static uint64_t now_is(void) { return ask(ASK_TICKS, 0, 0, 0, 0); }
static struct dots view(void) { return (struct dots){ 0, BAR, window.at.wide, window.at.high - BAR }; }

// Orders something from the web. `from` is the page that wants it, or nothing if it was you. If it goes to the disk, `save_as` is its name,
// or nothing if the website should choose one. A module says which website asks, because others may only let some of them read it.
static void order(int number, const char *address, const char *from, const char *save_as, int is_module) {
    static struct wanted wanted;
    static char website[ADDRESS_ROOM], lines[ADDRESS_ROOM + 12];
    snprintf(wanted.address, sizeof wanted.address, "%.*s", (int)strcspn(address, "#"), address);
    snprintf(wanted.from, sizeof wanted.from, "%s", from);
    snprintf(wanted.file, sizeof wanted.file, "%s", save_as ? save_as : "");
    wanted.is_page = number < 1 || number >= REQUESTS;
    wanted.is_file = save_as != NULL;
    website_of(website, from);
    wanted.lines = (uint64_t)lines;
    wanted.lines_size = is_module && !same_website(address, from) ? snprintf(lines, sizeof lines, "Origin: %s\r\n", website) : 0;
    ask(ASK_FETCH, number, (uint64_t)&wanted, 0, 0);
}

static void say(const char *format, const char *a, const char *b) {
    snprintf(note, sizeof note, format, a, b);
    note[strcspn(note, "\n")] = 0;
    noted_at = now_is();
    news |= PAINT;
}

static void set_name(void) {
    char title[200] = "", name[100] = "";
    size_t length = 0;
    for (const struct node *n = now.page.root; n; n = node_next_seen(n, NULL))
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
    for (const struct node *n = now.page.root; n && !goes_on_at; n = node_next_seen(n, NULL)) {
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

static void set_target(void) {   // what :target means in the page's styles
    const word target = word_of(part, strlen(part));
    if (target == css_target)
        return;
    css_target = target;
    news |= css_asks_for_target ? LOOKS : 0;
}

static void leave(void) {       // before the window has the next address, because that's none of the old page's business
    is_leaving = 1;
    scripts_leave();
    is_leaving = 0;
}

static void show_page(const uint8_t *data, size_t size, const char *address, const char *type) {
    for (int i = 1; i < REQUESTS; i++)  // nobody needs the files of the old page any more
        ask(ASK_FETCH, i, 0, 0, 0);
    ask(ASK_CHOOSE, 0, 0, 0, 0);
    gets_file = NULL;
    memset(orders, 0, sizeof orders);
    memset(asked, 0, sizeof asked);
    *link = 0;
    stopped_at = 0;
    holds = NOT_DOWN;
    select_nothing();
    is_shown = 0;
    is_new = 1;
    goes_on_at = 0;
    opened_at = now_is();
    page_open(data, size, address, type);
    set_target();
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
    char address[ADDRESS_ROOM];
    snprintf(address, sizeof address, "%.*s", (int)strcspn(visits[visit].address, "#"), visits[visit].address);
    show_page((const uint8_t *)text, length, address, "charset=utf-8");
}

// From now on, nobody types an address or waits for another page any more.
static void stop(void) {
    ask(ASK_FETCH, page_order, 0, 0, 0);
    is_saving[page_order] = 0;
    is_typing = is_loading = is_answer = goes_on_at = 0;
    goes_to = -1;
    news |= PAINT;
}

// Remembers which part of the page someone wants to see: what's behind the # in an address, where %20 is a space.
static void set_part(const char *address) {
    size_t length = 0;
    const char *anchor = address + strcspn(address, "#");
    for (anchor += *anchor == '#'; *anchor && length < sizeof part - 1; anchor++) {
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
    for (struct node *a = *part && !n ? now.page.root : NULL; a && !n; a = node_next_seen(a, NULL))
        if (node_is(a, W_a) && node_value(a, W_name) && !strcmp(node_value(a, W_name), part))
            n = a;
    while (n && !n->box)
        n = shown_parent(n);
    if (n)
        page_show(n, AT_START, CLOSEST);
}

// Starts loading a page. The old one stays until the new one is here.
static void go(const char *address, const char *from, int to) {
    char copy[ADDRESS_ROOM];
    snprintf(copy, sizeof copy, "%s", address);
    memcpy(coming, copy, sizeof coming);
    snprintf(coming_from, sizeof coming_from, "%s", from);
    stop();
    goes_to = to;
    set_part(coming);
    is_loading = 1;
    order(page_order, coming, from, NULL, 0);
}

// Sends what someone filled in, and shows what the website says to that.
static void send(const struct wanted *form) {
    stop();
    snprintf(coming, sizeof coming, "%s", form->address);
    snprintf(coming_from, sizeof coming_from, "%s", form->from);
    *part = 0;
    is_loading = is_answer = 1;
    ask(ASK_FETCH, page_order, (uint64_t)form, 0, 0);
    form_forget();
}

// It's still the same page, but its address is another one now.
static void set_address(const char *address) {
    snprintf(now.address, sizeof now.address, "%.*s", (int)strcspn(address, "#"), address);
    memcpy(now.base, now.address, sizeof now.base);
    if (now.page.base)
        follow_link(now.base, now.page.base);
}

// Tells the page's scripts that someone is at another part of it.
static void tell_moved(const char *from) {
    if (scripts)
        script_hook(HOOK_moved, 3, (JSValue[]){ JS_NewString(scripts, from), JS_NewString(scripts, visits[visit].address),
                                                visits[visit].state ? JS_NewString(scripts, visits[visit].state) : JS_NULL });
}

// Back to a page that you've been to, or forward again.
static void go_to_visit(int to) {
    if (to < 0 || to > last_visit || to == visit)
        return;
    visits[visit].scroll = now.scroll_y;
    if (to && visits[to].page != open_page) {
        go(visits[to].address, "", to);
        return;
    }
    stop();
    const int before = visit;
    if (!to)
        leave();
    visit = to;
    *part = 0;
    if (!to) {
        open_page = visits[0].page;
        show_page(start_page, start_page_end - start_page, "", "charset=utf-8");
        return;
    }
    set_address(visits[to].address);
    if (!visits[to].is_manual)
        page_scroll_to(0, wanted_scroll = visits[to].scroll);
    tell_moved(visits[before].address);
}

// Puts what's behind the # in a link back to an address that doesn't have it any more.
static const char *add_part(char address[ADDRESS_ROOM], const char *link) {
    const char *anchor = strchr(link, '#');
    const size_t length = strlen(address);
    if (anchor)
        snprintf(address + length, ADDRESS_ROOM - length, "%s", anchor);
    return address;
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
    if (follow_link(clean, address))
        go(add_part(clean, address), "", -1);
}

static void add_visit(void) {   // behind the current one. Those that were there are gone
    visits[visit].scroll = now.scroll_y;
    while (last_visit > visit)
        free(visits[last_visit--].state);
    if (goes_to > visit)
        goes_to = -1;
    if (visit == VISITS - 1) {
        free(visits[1].state);
        memmove(visits + 1, visits + 2, (VISITS - 2) * sizeof *visits);
        goes_to -= goes_to > 0;
    } else {
        visit++;
    }
    last_visit = visit;
    visits[visit] = (struct visit){ .is_manual = visits[visit - 1].is_manual };
}

// Makes this the address of the page that has just come. If it's still the same, that's one that got loaded once more.
static void arrive(const char *from) {
    char address[ADDRESS_ROOM];
    snprintf(address, sizeof address, "%s", from);
    wanted_scroll = -1;
    if (!strchr(address, '#'))
        add_part(address, coming);
    if (goes_to >= 0) {
        visit = goes_to;
        wanted_scroll = visits[visit].scroll > 0 && !visits[visit].is_manual ? visits[visit].scroll : -1;
    } else {
        if (is_answer || !visit || strcmp(address, visits[visit].address))
            add_visit();
        free(visits[visit].state);
        visits[visit] = (struct visit){ .page = ++pages };
    }
    snprintf(visits[visit].address, sizeof visits[visit].address, "%s", address);
    open_page = visits[visit].page;
    memcpy(came_from, coming_from, sizeof came_from);
    is_loading = is_answer = 0;
    goes_to = -1;
}

static void show_other_part(void) {  // or the start of the page
    set_target();
    page_settle();
    if (*part && strcasecmp(part, "top"))
        show_part();
    else
        page_scroll_to(0, 0);
}

static void tell_saved(const struct fetched *f) {
    if (*f->problem)
        say("%s isn't saved: %s", *f->file ? f->file : "The file", f->problem);
    else if (*f->file)
        say("Saved as %s. You find it in the Files app.", f->file, "");
}

static int free_order(void) {    // for something else than the next page, or FETCHES if there is none
    int i = 0;
    while (i < FETCHES && (is_saving[i] || i == page_order))
        i = i ? i + 1 : REQUESTS;
    return i;
}

// A link that says "download" leads to a file, whatever the website thinks.
static void download(const char *address, const char *name) {
    const int i = free_order();
    if (i == FETCHES) {
        say("RYGAN is still saving other files. Try it again once they're here.", "", "");
        return;
    }
    is_saving[i] = 1;
    order(i, address, now.address, name, 0);
}

// Links can also lead to something that's on the page itself, or that a script has made. Returns 0 if this one doesn't.
static int save_own(const char *link, const char *name) {
    static struct fetched saved;
    size_t size;
    const uint8_t *bytes = page_bytes(link, &size);
    if (!bytes)
        return 0;
    snprintf(saved.file, sizeof saved.file, "%s", name ? name : "");
    ask(ASK_SAVE, (uint64_t)&saved, (uint64_t)bytes, size, 0);
    tell_saved(&saved);
    return 1;
}

static void follow(const char *to) {
    char address[ADDRESS_ROOM];
    const char *name = now.save_as;
    now.save_as = NULL;
    if (save_own(to, name))
        return;
    memcpy(address, now.base, sizeof address);
    if (!page_follow(address, to))
        return;
    if (name && same_website(address, now.address)) {
        download(address, name);
        return;
    }
    const int is_same = strchr(to, '#') && !strcmp(address, now.address);
    add_part(address, to);
    if (!is_same) {
        go(address, now.address, -1);
        return;
    }
    char before[ADDRESS_ROOM];
    memcpy(before, visits[visit].address, sizeof before);
    stop();
    window_visit(address, NULL, strcmp(address, before) != 0);
    set_part(address);
    show_other_part();
    if (strcmp(address, before))
        tell_moved(before);
}

// What scripts want from the window, see script.h.
void window_go(const char *address, int stays) {
    if (is_leaving || (address && !strncmp(address, "blob:", 5) && save_own(address, NULL)))
        return;
    if (stays && address) {      // it takes the place of this page
        visits[visit].scroll = 0;
        visits[visit].page = ++pages;
        free(visits[visit].state);
        visits[visit].state = NULL;
    }
    if (visit || address)
        go(address ? address : visits[visit].address, address ? now.address : came_from, stays || !address ? visit : -1);
}

void window_visit(const char *address, const char *state, int is_new) {
    if (is_leaving)
        return;
    if (is_new)
        add_visit();
    struct visit *v = &visits[visit];
    snprintf(v->address, sizeof v->address, "%s", address);
    free(v->state);
    v->state = state && strlen(state) < STATE_ROOM ? strdup(state) : NULL;
    v->page = open_page;
    set_address(v->address);
    news |= PAINT;
}

void window_back(int by) { goes_back = is_leaving ? 0 : by; }

void window_show(const char *address) {
    set_part(address);
    show_other_part();
}

void window_restores(int wants) {
    visits[visit].is_manual = !wants;
    wanted_scroll = wants ? wanted_scroll : -1;
}

void window_scrolled(void) { wanted_scroll = -1, *part = 0; }
void window_copy(const char *text, size_t length) { ask(ASK_COPY, (uint64_t)text, length, 0, 0); }
const char *window_address(void) { return visits[visit].address; }
const char *window_state(void) { return visits[visit].state; }
const char *window_from(void) { return came_from; }
int window_visits(void) { return last_visit + 1; }
size_t window_remember(int what, char *text, size_t length) { return ask(what, (uint64_t)now.address, (uint64_t)text, length, 0); }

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
    uint8_t *data = page_data = take(page_order);
    leave();
    arrive(fetched.address);
    if (!data || *fetched.problem) {
        *part = 0;
        ask(ASK_FETCH, page_order, 0, 0, 0);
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
        show_page(data + fetched.body, size, fetched.address, type);
    } else if (starts(type, "image/")) {
        show_text("<title>%s</title><body style='margin:0;background:#111'><img alt=\"RYGAN can't show this kind of picture\" src=\"%s\" "
                  "style='display:block;margin:auto;max-width:100%%;color:#eee'>", fetched.address, fetched.address);
    } else {                     // RYGAN keeps everything else that can't be read
        show_page((const uint8_t *)"<body>", 6, fetched.address, type);
        while (scripts_go_on())
            ;
        struct node *pre = node_new(ELEMENT), *text = node_new(TEXT);
        pre->name = W_pre;
        text->text = html_clean(data + fetched.body, size, encoding_of(data + fetched.body, size, type, 0, -1), &text->length);
        node_put(pre, NULL, text);
        node_put(now.page.body, NULL, pre);
        news |= STYLES_TOO | PLACES;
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
        if (f->kind == SCRIPTS) {
            f->type = pool_copy(&page_pool, type, strcspn(type, " \t;\r\n"));
            f->is_strict = starts(header_line((char *)data, "x-content-type-options:"), "nosniff");
            f->is_secret = !net_may_read(fetched.address, (char *)data);
        }
        fetched.size -= fetched.body;
        memmove(data, data + fetched.body, fetched.size + 1);
        if (f->kind == SCRIPTS || f->kind == STYLES) {
            uint8_t *text = (uint8_t *)text_read(data, fetched.size, encoding_of(data, fetched.size, type, 0, now.encoding), &fetched.size);
            free(data);
            data = text;
        }
    }
    page_take(f, data, fetched.size);
    news |= f->kind == STYLES ? STYLES_TOO : f->kind == PICTURES ? PLACES : PAINT;  // the bar at the top shows how many there are
}

static void look_after_file(int i) {
    if (orders[i] && ask(ASK_FETCHED, i, (uint64_t)&fetched, 0, 0))
        take_file(i);
    struct file *f = orders[i] ? NULL : page_wants(now.scroll_y, now.scroll_y + view().high);
    if (!f)
        return;
    orders[i] = f;
    f->state = ORDERED;
    order(i, f->address, now.address, NULL, f->is_module);
    news |= PAINT;               // the bar shows how many there are
}

// Passes on what comes for a script, and what a script sends through a socket.
static void look_after_request(int i) {
    static struct wanted wanted;
    static uint8_t part[1 << 16];
    size_t size;
    if (asked[i] && !net_is_open(asked[i]) && ask(ASK_FETCHED, i, (uint64_t)&fetched, 0, 0)) {
        uint8_t *start = calloc(1, fetched.size + 1);
        ask(ASK_FETCHED, i, (uint64_t)&fetched, (uint64_t)start, 0);
        net_take(asked[i], start, &fetched);
    }
    while (asked[i] && net_reads(asked[i]) && (size = ask(ASK_MORE, i, (uint64_t)part, sizeof part, 0)))
        if (size == ALL_HERE || size == BROKEN)
            net_end(asked[i], size == BROKEN);
        else
            net_more(asked[i], part, size);
    for (const uint8_t *out; asked[i] && (out = net_out(asked[i], &size)) && (size = ask(ASK_SEND, i, (uint64_t)out, size, 0));)
        net_sent(asked[i], size);
    if (asked[i] && !net_waits_for(asked[i])) {  // it's over, or no script wants it any more
        ask(ASK_FETCH, i, 0, 0, 0);
        asked[i] = 0;
    }
    if (!asked[i] && (asked[i] = net_next(&wanted)))
        ask(ASK_FETCH, i, (uint64_t)&wanted, 0, 0);
}

static void look_after_all(void) {
    for (int i = 1; i < REQUESTS; i++)
        (i < FILES ? look_after_file : look_after_request)(i);
}

// Files that come in for RYGAN's disk. Meanwhile, someone can go on with the page, or open another one.
static void look_after_downloads(void) {
    char text[sizeof saving] = "";
    for (int i = 0; i < FETCHES; i = i ? i + 1 : REQUESTS) {
        const uint64_t state = is_saving[i] ? ask(ASK_FETCHED, i, (uint64_t)&fetched, 0, 0) : 0;
        if (is_saving[i] && state != 1)
            snprintf(text, sizeof text, "\u2715 Saving %s: %.1f MB", state ? fetched.file : "a file", state ? fetched.size / 1048576.0 : 0);
        if (state != 1)
            continue;
        is_saving[i] = 0;
        ask(ASK_FETCH, i, 0, 0, 0);
        tell_saved(&fetched);
    }
    if (strcmp(saving, text) && (!*saving || !*text || now_is() >= next_saving)) {
        strcpy(saving, text);
        next_saving = now_is() + TICKS_PER_SECOND;
        news |= PAINT;
    }
}

static void stop_downloads(void) {
    for (int i = 0; i < FETCHES; i++)
        if (is_saving[i]) {
            is_saving[i] = 0;
            ask(ASK_FETCH, i, 0, 0, 0);
        }
}

// Lets someone choose a file from RYGAN's disk for a field, and puts it there.
static void look_after_choice(void) {
    if (now.wants_file)
        gets_file = ask(ASK_CHOOSE, 1, 0, 0, 0) ? now.wants_file : NULL;
    now.wants_file = NULL;
    const uint64_t state = gets_file ? ask(ASK_CHOSEN, (uint64_t)&fetched, 0, 0, 0) : 0;
    if (!state)
        return;
    struct node *field = gets_file;
    gets_file = NULL;
    const size_t room = fetched.size / 512 * 512 + 512;
    uint8_t *bytes = state != NOTHING_CHOSEN && fetched.size <= FORM_ROOM && heap_has(room) ? heap_take(room) : NULL;
    if (bytes)
        ask(ASK_CHOSEN, (uint64_t)&fetched, (uint64_t)bytes, room, 0);
    else if (state != NOTHING_CHOSEN)
        say("%s is too big for the browser.", fetched.file, "");
    if (bytes && !*fetched.problem) {
        if (!node_has(field, W_multiple))
            uploads_drop(field);
        upload_add(field, fetched.file, bytes, fetched.size, room);
    } else if (bytes) {
        heap_give_back(bytes, room);
        say("%s can't be read: %s", fetched.file, fetched.problem);
        bytes = NULL;
    }
    scripts_hear("file", field, bytes != NULL, 0, 0);
}

static void open_window(void) {
    snprintf(fetched.address, sizeof fetched.address, "%s", now.opens);
    *now.opens = 0;
    ask(ASK_OPEN, (uint64_t)&fetched, 0, 0, 0);
    if (*fetched.problem)
        say("%s", fetched.problem, "");
}

static void look_after_orders(void) {
    const uint64_t state = is_loading ? ask(ASK_FETCHED, page_order, (uint64_t)&fetched, 0, 0) : 0;
    if (state && *fetched.file) {  // it isn't a page. So the old one stays, and the next one gets another order
        is_saving[page_order] = 1;
        const int next = free_order();
        page_order = next < FETCHES ? next : page_order;
        is_loading = is_answer = 0;
        goes_to = -1;
    } else if (state) {
        take_page();
    }
    look_after_downloads();
    look_after_choice();
    if (*now.opens)
        open_window();
    if (goes_on_at && !is_loading && now_is() >= goes_on_at)
        go(goes_on_to, now.address, goes_on_soon ? visit : -1);
    look_after_all();
}

void window_wait(void) {
    const struct fetched before = fetched;  // a script can wait while a new page opens, and that one still needs its own address
    look_after_all();
    fetched = before;
    ask(ASK_SLEEP, 1, 0, 0, 0);
}

static float write(const char *text, float x, float base, uint32_t color) {
    return x + paint_letters(&letters, text, strlen(text), x, base, color);
}

static float width_of(const char *text) { return text_width(&letters, text, strlen(text)); }

// Where the page's own bar is, or nothing if all of it fits.
static struct area bar_of_page(void) {
    const struct dots v = view();
    if (!page_box || page_box->reach_bottom <= v.high || (now.page.html && now.page.html->style && now.page.html->style->no_bar[1])
        || (now.page.body && now.page.body->style && now.page.body->style->no_bar[1]))
        return (struct area){ 0 };
    const float high = max2(24, v.high * (float)v.high / page_box->reach_bottom);
    return (struct area){ v.wide - 7, v.y + now.scroll_y / (page_box->reach_bottom - v.high) * (v.high - high), 5, high };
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

static struct area area_at_bottom(const char *text) {
    return (struct area){ 0, window.at.high - 22, min2(window.at.wide * 0.7f, width_of(text) + 16), 22 };
}

static void paint_at_bottom(const char *text, float higher) {
    struct area at = area_at_bottom(text);
    at.y -= higher;
    if (!*text)
        return;
    draw_box(at, SHADE);
    const struct clip before = clip_to(at, NULL);
    write(text, 8, at.y + 16, GREY);
    clip_back(before);
}

static void paint_part(struct dots only) {  // of the window
    if (is_shown) {
        const struct area bar = bar_of_page();
        window.clip = dots_both(view(), only);
        paint_page(view(), now.scroll_x, now.scroll_y);
        paint_open_list();
        if (bar.high)
            draw_round(bar, (float[8]){ 2, 2, 2, 2, 2, 2, 2, 2 }, &(struct paint){ .color = 0x80808080, .alpha = 1 });
        told = *note && noted_at >= typed_at ? note : *saving ? saving
             : stopped_at > typed_at ? "A script here never ended, so RYGAN stopped it. F5 loads the page again." : "";
        paint_at_bottom(told, 0);
        paint_at_bottom(link, *told ? 22 : 0);  // where a click would lead to
    }
    window.clip = only;
    paint_top();
}

static void show_rows(int first, int rows) {
    ask(ASK_DRAW, (uint64_t)window.dots, window.at.wide | (uint64_t)window.at.high << 32, first | (uint64_t)rows << 32, 0);
}

// Only paints what looks different now.
static void paint(void) {
    static note_list notes[2];
    static int last;
    struct parts parts = { 0 };
    layer = &window;
    notes[!last].count = 0;
    draw_notes = &notes[!last];
    paint_part(window.at);
    draw_notes = NULL;
    if (is_painted)
        notes_compare(&notes[last], &notes[!last], &parts);
    else
        parts_add(&parts, window.at);
    paint_glass(&parts);
    is_painted = 0;                  // until all of it is there
    for (int i = 0; i < parts.count; i++)
        paint_part(parts.items[i]);
    is_painted = 1;
    last = !last;
    for (int i = 0; i < parts.count; i++)
        show_rows(parts.items[i].y, parts.items[i].high);
}

// Gives everything on the page its place, and shows it.
static void find_places(void) {
    const int is_first = !is_shown;
    int gets_keys = is_first && page_start_focus(0);
    page_settle();
    if (now.wants_keys && page_start_focus(1)) {
        gets_keys = 1;
        page_settle();
    }
    if (now.list.select && !now.list.select->box)  // the page doesn't show it any more
        now.list.select = NULL;
    is_shown = 1;
    is_painted &= !is_first;
    if (wanted_scroll >= 0)
        page_scroll_to(0, wanted_scroll);
    else if (*part)
        show_part();
    else if (gets_keys)
        page_scroll_to(now.scroll_x, now.scroll_y + page_bring(now.focused));
    next_places = now_is() + PAUSE;
    news = (news & ~MOVED) | (is_first ? PAINT : 0);
}

static int tell_mouse(const char *what) {
    return scripts_hear(what, now.hovered ? now.hovered : now.page.html, mouse_x, mouse_y - BAR, !strcmp(what, "wheel") ? wheeled : is_down);
}

// What the mouse is on changes when it moves, and also when the page does. If that changes the look of something, everything
// gets a new place right away, because the old places go by the old look.
static void look_under_mouse(void) {
    struct node *on = is_shown && mouse_y >= BAR ? paint_find(view(), now.scroll_x, now.scroll_y, mouse_x, mouse_y) : NULL, *before = now.hovered;
    if (page_hover(on) & PLACES) {
        news |= PLACES;
        find_places();
    }
    if (on != before)
        tell_mouse("look");
    const char *to = page_link(now.hovered) ? page_link(now.hovered) : "";
    if (strncmp(link, to, sizeof link - 1))
        news |= PAINT;
    snprintf(link, sizeof link, "%s", to);
}

static int is_busy(void) {   // whether RYGAN is still getting something for this page
    for (int i = 1; i < FILES; i++)
        if (orders[i])
            return 1;
    return 0;
}

// Whether it's time to show a new page, even if something of it is still missing.
static int can_be_seen(uint64_t time) {
    if (time >= opened_at + PATIENCE)
        return 1;
    if (page_waits() || (scripts_are_reading() && !(now.page.body && time >= opened_at + TICKS_PER_SECOND / 2)))
        return 0;
    if (news & STYLES_TOO) {     // the style sheets that are here can need others
        page_restyle();
        news = (news & ~STYLES_TOO) | PLACES;
    }
    return !page_waits();
}

// Does everything that has to be done before the window is up to date. Returns 0 if that was nothing.
static int catch_up(void) {
    const uint64_t time = now_is();
    if (news & TITLE)
        set_name();
    news &= ~TITLE;
    if (is_shown ? news & (NOT_SETTLED | MOVED) && (time >= next_places || !is_busy()) : can_be_seen(time)) {
        find_places();
        look_under_mouse();
    }
    if (!(news & PAINT))
        return 0;
    paint();
    news &= ~PAINT;
    failures = 0;
    return 1;
}

void window_leave(int result) {
    if (result & LEAVES && now.form)
        send(now.form);
    else if (result & LEAVES)
        follow(now.link);
}

// Does what's left to do after a click or a key on the page. Returns 0 if that wasn't for the page.
static int act(int result) {
    news |= result & (PAINT | PLACES);
    if (result & PLACES)
        find_places();
    window_leave(result);
    return result & USED;
}

// The cursor in a field blinks, unless someone just typed something.
static void blink(void) {
    const int shows = !is_typing && (page_time - typed_at) / BLINK % 2 == 0;
    if (shows != now.shows_cursor && page_typing())
        news |= PAINT;
    now.shows_cursor = shows;
}

static void load_again(void) {
    if (visit)
        go(visits[visit].address, came_from, visit);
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
    if (told == saving && mouse_y >= area_at_bottom(saving).y && mouse_x < area_at_bottom(saving).wide) {
        stop_downloads();
        return;
    }
    is_typing = 0;
    news |= PAINT;
    if (bar.high && mouse_x >= window.at.wide - EDGE) {
        holds = MOVING_BAR;
        grabbed = mouse_y >= bar.y && mouse_y < bar.y + bar.high ? mouse_y - bar.y : bar.high / 2;
    } else if (!act(scripts ? page_press(now.hovered, mouse_x, mouse_y) : page_click(now.hovered, mouse_x, mouse_y))) {
        holds = select_start(now.hovered, mouse_x, mouse_y) ? SELECTING : NOT_DOWN;
    } else if (page_typing() && now.hovered == now.focused) {
        holds = IN_FIELD;
        select_nothing();
    }
}

static void drag(void) {
    const struct dots v = view();
    if (is_down) {
        look_under_mouse();
        tell_mouse("move");
    }
    const struct area bar = bar_of_page();
    if (holds == MOVING_BAR && bar.high) {
        wanted_scroll = -1;
        *part = 0;
        page_scroll_to(now.scroll_x, (mouse_y - grabbed - v.y) / max2(1, v.high - bar.high) * (page_box->reach_bottom - v.high));
    }
    if (holds == SELECTING) {
        select_go_on(paint_find(v, now.scroll_x, now.scroll_y, mouse_x, max2(mouse_y, BAR)), mouse_x, mouse_y);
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
    if (page_scroll(now.hovered, right, down))
        news |= PAINT;
    else
        page_scroll_to(now.scroll_x + right, now.scroll_y + down);
    look_under_mouse();
}

static char text[64 << 10];  // on its way to the clipboard, or from there

static struct node *key_target(void) { return now.focused ? now.focused : now.page.body ? now.page.body : now.page.html; }

static void copy(int cuts) {
    if (!is_typing && !scripts_hear_text("clipboard", key_target(), cuts ? "cut" : "copy", "", 0))
        return;
    struct edit *e = is_typing ? &typed : page_typing();
    const int is_marked = e && e->cursor != e->mark;
    size_t length = is_marked ? e->is_secret ? 0 : edit_to(e) - edit_from(e) : is_typing ? typed.length : select_copy(text, sizeof text);
    if (length)
        ask(ASK_COPY, (uint64_t)(is_marked ? e->text + edit_from(e) : is_typing ? typed.text : text), length, 0, 0);
    if (length && is_marked && cuts && is_typing)
        edit_put(e, "", 0), follow_cursor();
    else if (length && is_marked && cuts)
        act(page_key(KEY_CUT));
}

static void paste(void) {
    const size_t size = ask(ASK_PASTE, (uint64_t)text, sizeof text, 0, 0);
    size_t length = 0;
    for (size_t i = 0; i < size; i++)  // lines from Windows end with two characters
        if (text[i] != '\r')
            text[length++] = text[i];
    if (!is_typing && (!scripts_hear_text("clipboard", key_target(), "paste", text, length) || act(page_paste(text, length))))
        return;
    if (!is_typing && scripts)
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
        page_scroll_to(now.scroll_x, now.scroll_y + page_bring(now.focused));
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
        page_scroll_to(now.scroll_x, key == KEY_HOME ? 0 : INFINITY);
    } else if (key == '\b' && !(now.focused && field_is(now.focused))) {  // someone who fills in a form doesn't want to lose that
        go_to_visit(visit - 1);
    } else if (key > ' ' && key < 127) {
        start_typing(0);
        edit_key(&typed, key);
        follow_cursor();
    }
}

static void use_key(uint32_t key) {
    const uint32_t kind = key & ~KEY_SHIFT;
    if (key == (KEY_SHIFT | 's') && !is_typing && *now.address)  // Ctrl+S
        download(now.address, "");
    if (key & KEY_SHIFT && kind > ' ')      // Ctrl and a letter that only pages have a use for
        return;
    if (kind >= KEY_ALL && kind <= KEY_UNDO)  // Ctrl+Shift+C is another key only for pages
        key = kind;
    if (now.list.select && !is_typing) {
        act(page_key(key));
    } else if (key == KEY_ESCAPE) {
        stop();
        select_nothing();
        if (scripts)             // it may close a dialog, and a field keeps the cursor then
            scripts_hear("escape", now.page.html, 0, 0, 0);
        else
            act(page_focus(NULL, 0));
    } else if (key == KEY_F5) {
        load_again();
    } else if (key == KEY_COPY || key == KEY_CUT) {
        copy(key == KEY_CUT);
    } else if (key == KEY_PASTE) {
        paste();
    } else if (kind == KEY_LINE) {
        is_typing = 0;
        start_typing(1);
    } else if (kind == '\t') {
        press_tab((key & KEY_SHIFT) != 0);
    } else if (is_typing && key == '\n') {
        go_typed();
    } else if (is_typing && edit_key(&typed, key)) {
        follow_cursor();
    } else if (!is_typing && act(page_key(key))) {
        page_scroll_to(now.scroll_x, now.scroll_y + (now.focused ? page_bring(now.focused) : 0));
    } else {
        press_window(kind);
    }
}

static void note_use(void) {
    if (max2(stopped_at, noted_at) > typed_at)   // someone has read that by now
        news |= PAINT;
    typed_at = page_time;
}

static void press_key(uint32_t key) {
    const int is_for_page = !is_typing && !now.list.select && key != KEY_F5;
    note_use();
    const int is_wanted = !is_for_page || scripts_hear("keydown", key_target(), key, 0, 0);
    const int waits = is_wanted && is_for_page && page_is_pressed(key);
    if (is_wanted && !waits)
        use_key(key);
    if ((!is_for_page || is_typing || scripts_hear("keyup", key_target(), key, 0, 0)) && waits)
        use_key(key);
}

// A question that a script asks. The page waits until someone has answered it.
#define DIALOG 420               // how wide it is
static float write_lines(const char *text, struct area a) {  // returns where the next line goes
    float y = a.y;
    for (const char *line = text; *line && y < a.y + a.high; y += 20) {
        const char *end = line, *fits = line;  // as many words as there's room for
        while (*end && *end != '\n') {
            end += *end == ' ';
            end += strcspn(end, " \n");
            if (fits > line && text_width(&letters, line, end - line) > a.wide)
                break;
            fits = end;
        }
        if (layer)
            paint_letters(&letters, line, fits - line, a.x, y + 15, LIGHT);
        line = fits + (*fits == '\n' || *fits == ' ');
    }
    return y;
}

static struct area dialog_button(struct area d, int number) {
    return (struct area){ d.x + d.wide - 100 * (number + 1), d.y + d.high - 42, 88, 28 };
}

static struct area paint_dialog(int kind, const char *text, struct edit *answer) {
    const float corners[8] = { 6, 6, 6, 6, 6, 6, 6, 6 }, most = max2(40, window.at.high - BAR - 160);
    const float wide = min2(DIALOG, window.at.wide), x = roundf((window.at.wide - wide) / 2), y = BAR + 20;
    layer = NULL;                // only to find out how high the text is
    const float high = min2(most, write_lines(text, (struct area){ 0, 0, wide - 40, most }));
    const struct area d = { x, y, wide, high + 80 + (kind == ASK_TEXT ? 40 : 0) };
    layer = &window;
    window.clip = window.at;
    is_painted = 0;
    draw_round((struct area){ d.x - 1, d.y - 1, d.wide + 2, d.high + 2 }, corners, &(struct paint){ .color = FAINT, .alpha = 1 });
    draw_round(d, corners, &(struct paint){ .color = SHADE, .alpha = 1 });
    write_lines(text, (struct area){ d.x + 20, d.y + 18, d.wide - 40, high });
    if (kind == ASK_TEXT) {
        const struct area f = { d.x + 20, d.y + 24 + high, d.wide - 40, 26 };
        const float at = text_width(&letters, answer->text, answer->cursor), moved = max2(0, at - f.wide + 20);
        draw_box(f, DARK);
        const struct clip before = clip_to(f, NULL);
        const float from = text_width(&letters, answer->text, edit_from(answer)), to = text_width(&letters, answer->text, edit_to(answer));
        draw_box((struct area){ f.x + 8 + from - moved, f.y + 4, to - from, 18 }, 0xff335588);
        write(answer->text, f.x + 8 - moved, f.y + 18, LIGHT);
        draw_box((struct area){ f.x + 8 + at - moved, f.y + 4, 2, 18 }, GREEN);
        clip_back(before);
    }
    for (int i = kind == SAY; i < 2; i++) {
        const struct area b = dialog_button(d, kind == SAY ? 0 : i);
        const char *name = i ? "OK" : "Cancel";
        draw_round(b, corners, &(struct paint){ .color = i ? 0xff1967d2 : 0xff444444, .alpha = 1 });
        write(name, b.x + (b.wide - width_of(name)) / 2, b.y + 19, LIGHT);
    }
    show_rows(0, window.at.high);
    return d;
}

static int is_in(struct area a, float x, float y) { return x >= a.x && x < a.x + a.wide && y >= a.y && y < a.y + a.high; }

int window_ask(int kind, const char *text, struct edit *answer) {
    if (is_leaving)
        return 0;
    news |= PAINT;
    paint();
    for (;;) {
        const struct area d = paint_dialog(kind, text, answer);
        uint32_t key;
        while (!(key = ask(ASK_KEY, 0, 0, 0, 0)))
            ask(ASK_SLEEP, 1, 0, 0, 0);
        if (key == '\n' || key == KEY_ESCAPE)
            return key == '\n';
        if ((key & 0xff) == KEY_CLICK && is_in(dialog_button(d, 0), key >> 8 & 0xfff, key >> 20))
            return kind == SAY;
        if ((key & 0xff) == KEY_CLICK && kind != SAY && is_in(dialog_button(d, 1), key >> 8 & 0xfff, key >> 20))
            return 1;
        if (kind == ASK_TEXT && key == KEY_PASTE) {
            static char pasted[4096];
            edit_put(answer, pasted, ask(ASK_PASTE, (uint64_t)pasted, sizeof pasted, 0, 0));
        } else if (kind == ASK_TEXT) {
            edit_key(answer, key);
        }
    }
}

static void press(uint32_t key) {
    const uint32_t kind = key & 0xff;
    if (kind != KEY_CLICK && kind != KEY_DRAG && kind != KEY_LET_GO && kind != KEY_MOVE && kind != KEY_WHEEL_UP && kind != KEY_WHEEL_DOWN) {
        press_key(key);
        return;
    }
    const int has_moved = mouse_x != (int)(key >> 8 & 0xfff) || mouse_y != (int)(key >> 20);
    mouse_x = key >> 8 & 0xfff, mouse_y = key >> 20;
    if (has_moved && (kind == KEY_DRAG || (kind == KEY_LET_GO && is_down)))
        drag();
    if (kind == KEY_DRAG)
        return;
    if (kind == KEY_LET_GO) {
        holds = NOT_DOWN;
        look_under_mouse();
        if (is_down) {
            is_down = 0;
            tell_mouse("up");
        }
        return;
    }
    holds = NOT_DOWN;
    if (now.list.select && act(list_mouse(kind, mouse_x, mouse_y)) && mouse_y >= BAR)
        return;
    look_under_mouse();
    if (kind == KEY_MOVE)
        tell_mouse("move");
    if (kind == KEY_CLICK) {
        note_use();
        is_down = scripts && mouse_y >= BAR;
        press_button();
    }
    wheeled = kind == KEY_WHEEL_UP ? -STEP : STEP;
    if ((kind == KEY_WHEEL_UP || kind == KEY_WHEEL_DOWN) && tell_mouse("wheel"))
        scroll(0, wheeled);
}

// Reads the page on and runs its scripts, but not so long that nobody can do anything meanwhile. Returns 0 if there was nothing.
static int run_scripts(void) {
    const uint64_t start = now_is();
    int has_run = 0;
    while (now_is() - start < TICKS_PER_SECOND / 20 && (scripts_go_on() || scripts_tick()))
        has_run = 1;
    if (now_is() >= next_frame && scripts_frame()) {
        next_frame = now_is() + TICKS_PER_SECOND / 50;
        has_run = 1;
    }
    if (is_new && !scripts_are_reading()) {
        is_new = 0;
        look_where_it_goes_on();
    }
    if (scripts_are_off() && !stopped_at) {
        stopped_at = now_is();
        news |= PAINT;
    }
    return has_run;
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
    paint_view = view();
    is_painted = 0;
    now.list.select = NULL;
    news |= STYLES_TOO | PLACES;
    scripts_resized();
}

// Settings wants one of someone's own pictures as the background, and this program already knows how to read those. So then RYGAN
// starts it with another name and without a window, and only takes the picture, in the size behind the name.
static int make_background(int wide, int high) {
    uint8_t *data;
    uint32_t *dots;
    if (setjmp(gave_up) || ask(ASK_CHOSEN, (uint64_t)&fetched, 0, 0, 0) != 1)
        return 1;
    const size_t room = (fetched.size + 511) / 512 * 512;
    if (!room || !(data = malloc(room)) || ask(ASK_CHOSEN, (uint64_t)&fetched, (uint64_t)data, room, 0) != 1 || *fetched.problem
        || !(dots = picture_of_file(data, fetched.size, &wide, &high, NULL, NULL)))
        return 1;
    ask(ASK_DRAW, (uint64_t)dots, (uint64_t)high << 32 | wide, (uint64_t)high << 32, 0);
    return 0;
}

int main(int count, char **words) {
    if (count == 3 && !strcmp(words[0], "picture"))
        return make_background(atoi(words[1]), atoi(words[2]));
    if (count == 2 && !strcmp(words[0], "picture") && !setjmp(gave_up))
        view_pictures(words[1]);
    words_start();
    fonts_start();
    letters.fonts = fonts_of(&(struct wish){ .families = (word[]){ W_sans_serif, 0 }, .weight = 400, .wide = 100 });
    look_at_size();
    if (setjmp(gave_up)) {
        if (++failures > 3)
            return 1;
        page_rescue();
        drop_page_data();
        show_text("<title>That didn't work</title>" LOOK "<h1>This page is too much for RYGAN's browser</h1><p>%s", problem, "");
    } else {
        show_page(start_page, start_page_end - start_page, "", "charset=utf-8");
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
        const int has_run = run_scripts();
        if (goes_back) {
            const int to = visit + goes_back;
            goes_back = 0;
            go_to_visit(to);
        }
        blink();
        if (!catch_up() && !has_run)
            ask(ASK_SLEEP, 1, 0, 0, 0);
        scripts_rest();
    }
}
