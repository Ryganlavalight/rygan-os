// The browser's window: the address at the top, the page below it, and what happens when you type or click.
#include "browser.h"
#include <ctype.h>
#include <stdio.h>

#define BAR     24           // how high the row with the address is
#define SPACE   16           // left and right of the page
#define VISITS  50           // how many pages it remembers
#define BACK    (5 * LETTER_W)  // how wide the button for that is
#define SEARCH  "https://en.wikipedia.org/w/index.php?search="

static const char start_page[] =
    "<title>Browser</title><h1>Where to?</h1><p>Type an address and press Enter, like <b>example.com</b>. Type anything "
    "else, and you get to read about it on Wikipedia.</p><ul>"
    "<li><a href='https://en.wikipedia.org/wiki/Main_Page'>Wikipedia</a>"
    "<li><a href='https://en.wikipedia.org/wiki/Special:Random'>Surprise me</a></ul><h2>Good to know</h2><ul>"
    "<li>The wheel, the arrows and Page Up and Down move the page. Backspace or <b>[&lt;]</b> goes back."
    "<li>Ctrl+L lets you type a new address. Ctrl+C copies the text that you selected with the mouse or with Ctrl+A."
    "<li>Esc stops a page that takes too long.<li><b>[+ Menu]</b> opens a menu of the page."
    "<li>This browser shows text, links and pictures. Pages that are more like an app don't work.</ul>";

static struct visit {        // a page that you've been to
    char address[ADDRESS_ROOM];
    int scroll;
} visits[VISITS];
static int visit;            // the current one. 0 is the start page
static char coming[ADDRESS_ROOM], part[256];  // where the next page comes from, and which part of it you want to see
static int is_loading, goes_back, has_failed;
static size_t orders[FETCHES];  // the pictures that RYGAN is getting, counted from 1. The first order is for pages
static char typed[ADDRESS_ROOM];
static int is_typing;
static int is_all;           // 1 if all of that is selected, so the next letter takes its place
static int is_selecting, first_letter;  // whether the pointer selects text on the page, and from where on
static size_t cursor;
static int width, height, scroll;
static struct fetched fetched;

static int view(void) {      // how much of the page fits in the window
    return height - BAR;
}

static void scroll_to(int to) {
    int most = page_height + SPACE * 2 - view();
    scroll = to > most ? most : to;
    scroll = scroll < 0 ? 0 : scroll;
}

static void lay_out(void) {
    scroll_to(page_lay_out(width - 2 * SPACE, NULL, scroll));
}

// Goes to the part that someone wants to see. If there is none with this name, everything stays where it is.
static void show_part(void) {
    scroll = *part ? scroll : 0;
    scroll_to(page_lay_out(width - 2 * SPACE, *part ? part : NULL, scroll));
}

// From now on, nobody types an address or waits for another page any more.
static void stop(void) {
    ask(ASK_FETCH, 0, 0, 0, 0);
    is_typing = is_loading = goes_back = 0;
}

static void set_name(void) {
    char name[48] = "";
    size_t length = 0;
    for (const char *from = page_title; *from && length < sizeof name - 1;) {
        uint32_t character;
        from = read_character(from, &character, 0);
        const char c = plain(character);
        if (c > ' ')
            name[length++] = c;
        else if (length && name[length - 1] != ' ')
            name[length++] = ' ';
    }
    length -= length && name[length - 1] == ' ';
    ask(ASK_NAME, (uint64_t)(length ? name : visits[visit].address), length ? length : strlen(visits[visit].address), 0, 0);
}

static void show_page(char *text, size_t length, int is_html) {
    for (int i = 1; i < FETCHES; i++) {  // the pictures of the old page
        ask(ASK_FETCH, i, 0, 0, 0);
        orders[i] = 0;
    }
    page_load(text, length, is_html);
    scroll = 0;
    show_part();
    set_name();
}

static void show_text(const char *format, const char *a, const char *b) {
    char *text = malloc(strlen(format) + strlen(a) + strlen(b) + 1);
    if (!text)
        exit(1);
    show_page(text, sprintf(text, format, a, b), 1);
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

// Starts loading a page. The old one stays until the new one is here.
static void go(const char *address, const char *anchor, int back) {
    stop();
    goes_back = back;
    snprintf(coming, sizeof coming, "%s", address);
    set_part(anchor);
    is_loading = 1;
    ask(ASK_FETCH, 0, (uint64_t)coming, strlen(coming), 0);
}

static void go_back(void) {
    if (!visit)
        return;
    const struct visit *before = &visits[visit - 1];
    if (visit > 1 && (has_failed || strcmp(before->address, visits[visit].address))) {
        go(before->address, "", 1);
        return;
    }
    stop();
    if (--visit) {  // that was just another part of the same page
        scroll_to(before->scroll);
        return;
    }
    *part = 0;
    show_text(start_page, "", "");
}

// Goes where someone typed. Without a dot or a colon it isn't an address, but something to look up.
static void go_typed(void) {
    char address[sizeof typed * 3 + sizeof SEARCH], clean[ADDRESS_ROOM] = "";
    size_t length = 0;
    const char *from = typed;
    while (*from == ' ')
        from++;
    if (!*from)
        return;
    size_t host = strcspn(from, "/?#");
    if (scheme_of(from)) {
        snprintf(address, sizeof address, "%s", from);
    } else if (!strchr(from, ' ') && (strcspn(from, ".:") < host)) {
        // Computers without a name, or with a number after it, are mostly at home. They rarely know https.
        int is_home = strspn(from, "0123456789.") >= host || strcspn(from, ":") < host;
        snprintf(address, sizeof address, "%s%s", is_home ? "http://" : "https://", from);
    } else {
        length = sprintf(address, SEARCH);
        for (; *from; from++)
            length += sprintf(address + length, isalnum((unsigned char)*from) ? "%c" : "%%%02X", (unsigned char)*from);
    }
    const char *anchor = strchr(address, '#');
    if (follow_link(clean, address))
        go(clean, anchor ? anchor + 1 : "", 0);
}

// Makes this the address of the current page, and remembers how far down you were on the last one. If it's still the same
// address, that's a page that got loaded once more, or a jump to another part of it. Only a jump counts as a visit.
static void arrive(const char *address, int is_jump) {
    if (goes_back) {
        visit--;
    } else if (is_jump || strcmp(address, visits[visit].address)) {
        visits[visit].scroll = scroll;
        if (visit == VISITS - 1)
            memmove(visits + 1, visits + 2, (VISITS - 2) * sizeof *visits);
        else
            visit++;
    }
    snprintf(visits[visit].address, sizeof visits[visit].address, "%s", address);
    is_loading = goes_back = 0;
}

static void follow(const struct link *link) {
    char to[ADDRESS_ROOM], address[ADDRESS_ROOM];
    if (!link->address) {
        page_menu(link->menu);
        lay_out();
        return;
    }
    read_text(to, sizeof to, link->address, link->length);
    memcpy(address, visits[visit].address, sizeof address);
    if (page_base) {
        char base[ADDRESS_ROOM];
        read_text(base, sizeof base, page_base, page_base_length);
        follow_link(address, base);
    }
    if (!follow_link(address, to))
        return;
    char *anchor = strchr(to, '#');
    if (anchor && !strcmp(address, visits[visit].address)) {
        stop();
        arrive(address, 1);
        set_part(anchor + 1);
        show_part();
        return;
    }
    go(address, anchor ? anchor + 1 : "", 0);
}

// Finds the value of a line in the header of an answer.
static const char *header_line(const char *header, const char *name) {
    for (const char *line = header; (line = strchr(line, '\n')) && line[1] != '\r'; )
        if (starts(++line, name))
            return line + strlen(name) + strspn(line + strlen(name), " ");
    return "";
}

// Gets what came for this order. Returns NULL if nothing did, and *size is 0 then. The answer has a 0 at the end.
static uint8_t *take(int order) {
    uint8_t *data = calloc(1, fetched.size + 1);
    ask(ASK_FETCHED, order, (uint64_t)&fetched, data ? (uint64_t)data : 0, 0);
    return data;
}

static void take_page(void) {
    uint8_t *data = take(0);
    int back = goes_back;
    has_failed = *fetched.problem || !data;
    if (has_failed) {
        free(data);
        ask(ASK_FETCH, 0, 0, 0, 0);
        arrive(fetched.address, 0);
        *part = 0;
        show_text("<title>That didn't work</title><h1>That didn't work</h1><p>%s</p><p>%s</p>",
                  data ? fetched.problem : "This page is too big for the browser.",
                  scheme_of(fetched.address) == 8 && strstr(fetched.problem, "answer")
                      ? "If this website is an old one, or one at home, type http:// before its address." : "");
        return;
    }
    const char *type = header_line((char *)data, "content-type:");
    size_t length = fetched.size - fetched.body;
    int is_html = starts(type, "text/html") || starts(type, "application/xhtml") || !*type;
    arrive(fetched.address, 0);
    if (starts(type, "image/")) {
        show_text("<title>%s</title><img alt=\"RYGAN can't show this kind of picture\" src=\"%s\">",
                  fetched.address, fetched.address);
    } else if (is_html || starts(type, "text/") || starts(type, "application/json") || starts(type, "application/xml")) {
        memmove(data, data + fetched.body, length + 1);
        show_page((char *)data, length, is_html);
        data = NULL;
    } else {
        show_text("<title>A file</title><h1>This is a file, not a page</h1><p>To download it, type this in the terminal:</p>"
                  "<p>get %s</p>", fetched.address, "");
    }
    free(data);
    if (back)
        scroll_to(visits[visit].scroll);
}

static void take_picture(int order) {
    struct picture *picture = &pictures[orders[order] - 1];
    uint8_t *data = take(order);
    orders[order] = 0;
    int wide = picture->asked_wide, high = picture->asked_high, was_known = picture->wide != 0;
    if (data && !*fetched.problem)
        picture->dots = picture_read(data + fetched.body, fetched.size - fetched.body, width - 2 * SPACE, &wide, &high);
    free(data);
    picture->state = picture->dots ? READY : BROKEN;
    if (picture->dots) {
        picture->wide = wide;
        picture->high = high;
    }
    if (!was_known || !picture->dots)
        lay_out();
}

// Orders the pictures that you can see, or that you'll see soon. Returns whether it changed anything on the page.
static int order_pictures(void) {
    for (int i = 1; i < FETCHES; i++) {
        size_t next = orders[i] ? picture_count : page_picture(scroll - view(), scroll + 2 * view());
        if (next == picture_count)
            continue;
        struct picture *picture = &pictures[next];
        char source[ADDRESS_ROOM], address[ADDRESS_ROOM];
        read_text(source, sizeof source, picture->source, picture->length);
        memcpy(address, visits[visit].address, sizeof address);
        if (!follow_link(address, source)) {
            picture->state = BROKEN;
            lay_out();
            return 1;
        }
        picture->state = ORDERED;
        orders[i] = next + 1;
        ask(ASK_FETCH, i, (uint64_t)address, strlen(address), 0);
    }
    return 0;
}

static int look_after_orders(void) {
    int news = 0;
    for (int i = 0; i < FETCHES; i++)
        if (ask(ASK_FETCHED, i, (uint64_t)&fetched, 0, 0)) {
            if (i)
                take_picture(i);
            else
                take_page();
            news = 1;
        }
    return news | order_pictures();
}

static void start_typing(int keep) {
    is_all = keep && !is_typing;
    if (!is_typing) {
        snprintf(typed, sizeof typed, "%s", keep ? visits[visit].address : "");
        cursor = strlen(typed);
    }
    is_typing = 1;
}

// The button went down at this place in the window, or the pointer moved here while it's down.
static void point(int is_down, int x, int y) {
    const int letter = page_letter(x - SPACE, y - BAR - SPACE + scroll);
    if (!is_down) {
        if (is_selecting)
            page_select(first_letter, letter);
        return;
    }
    const struct link *link = y >= BAR ? page_link(x - SPACE, y - BAR - SPACE + scroll) : NULL;
    is_typing &= y < BAR;
    is_selecting = y >= BAR && !link;
    first_letter = letter;
    page_select(0, 0);
    if (y < BAR && x < BACK)
        go_back();
    else if (y < BAR)
        start_typing(1);
    else if (link)
        follow(link);
}

static void copy(void) {
    static char text[64 << 10];
    const size_t length = is_typing ? strlen(typed) : page_copy(text, sizeof text);
    if (length)
        ask(ASK_COPY, (uint64_t)(is_typing ? typed : text), length, 0, 0);
}

static void press(uint32_t key) {
    if ((key & 0xff) == KEY_CLICK || (key & 0xff) == KEY_DRAG) {
        point((key & 0xff) == KEY_CLICK, key >> 8 & 0xfff, key >> 20);
        return;
    }
    if (is_typing && is_all && (key == '\b' || key == KEY_DELETE || (key >= ' ' && key < 127)))
        *typed = cursor = 0;
    is_all &= key == KEY_COPY;
    size_t length = strlen(typed);
    if (key == KEY_ESCAPE) {
        stop();
        page_select(0, 0);
    } else if (key == KEY_COPY) {
        copy();
    } else if (key == KEY_ALL) {
        is_all = is_typing;
        page_select(0, is_typing ? 0 : ALL);
    } else if (key == KEY_LINE) {
        is_typing = 0;
        start_typing(1);
    } else if (key == KEY_UP || key == KEY_DOWN) {
        scroll_to(scroll + (key == KEY_UP ? -LINE_H : LINE_H));
    } else if (key == KEY_PAGE_UP || key == KEY_PAGE_DOWN || (key == ' ' && !is_typing)) {
        scroll_to(scroll + (key == KEY_PAGE_UP ? -1 : 1) * (view() - 2 * LINE_H));
    } else if (key == KEY_HOME && !is_typing) {
        scroll_to(0);
    } else if (key == KEY_END && !is_typing) {
        scroll_to(page_height + height);
    } else if (key == '\b' && !is_typing) {
        go_back();
    } else if (key == '\n' && is_typing) {
        go_typed();
    } else if (key == KEY_HOME) {
        cursor = 0;
    } else if (key == KEY_END) {
        cursor = length;
    } else if (key == KEY_LEFT) {
        cursor -= is_typing && cursor;
    } else if (key == KEY_RIGHT) {
        cursor += is_typing && cursor < length;
    } else if (key == '\b' && cursor) {
        memmove(typed + cursor - 1, typed + cursor, length - cursor + 1);
        cursor--;
    } else if (key == KEY_DELETE && cursor < length) {
        memmove(typed + cursor, typed + cursor + 1, length - cursor);
    } else if (key > ' ' || (key == ' ' && is_typing)) {
        start_typing(0);
        length = strlen(typed);
        if (key < 127 && length < sizeof typed - 1) {
            memmove(typed + cursor + 1, typed + cursor, length - cursor + 1);
            typed[cursor++] = key;
        }
    }
}

// Writes in the row at the top.
static void write_bar(int x, const char *text, uint32_t ink) {
    for (; *text && x + LETTER_W <= width; text++, x += LETTER_W) {
        uint16_t letter = letter_of((unsigned char)*text);
        draw_letters(x, (BAR - LETTER_H) / 2, &letter, 1, 1, 0, ink);
    }
}

static void draw(void) {
    static const char loading[] = " Loading. Esc stops it. ";
    draw_from(BAR);
    draw_box(0, BAR, width, view(), BLACK);
    page_draw(SPACE, BAR + SPACE - scroll, height);
    int whole = page_height + 2 * SPACE;
    if (whole > view()) {  // where on the page you are
        int bar = view() * view() / whole;
        bar = bar < BAR ? BAR : bar;
        draw_box(width - 4, BAR + (int64_t)(view() - bar) * scroll / (whole - view()), 4, bar, DARK);
    }
    draw_from(0);
    draw_box(0, 0, width, BAR, is_typing ? GREY : SHADE);
    draw_box(0, 0, BACK, BAR, SHADE);
    write_bar(LETTER_W, "[<]", visit ? GREY : DARK);
    const int room = (width - BACK) / LETTER_W - 2;
    if (is_typing) {
        int hidden = (int)cursor > room ? cursor - room : 0;  // what doesn't fit at the left
        if (is_all)
            draw_box(BACK + LETTER_W, (BAR - LETTER_H) / 2, strlen(typed + hidden) * LETTER_W, LETTER_H, BLACK);
        write_bar(BACK + LETTER_W, typed + hidden, is_all ? GREY : BLACK);
        draw_box(BACK + LETTER_W * (1 + cursor - hidden), BAR - 5, LETTER_W, 2, BLACK);
    } else {
        const char *address = is_loading ? coming : visits[visit].address;
        write_bar(BACK + LETTER_W, *address ? address : "Type where you want to go", *address ? GREY : FAINT);
    }
    if (is_loading) {
        int wide = strlen(loading) * LETTER_W;
        draw_box(width - wide, 0, wide, BAR, FAINT);
        write_bar(width - wide, loading, WHITE);
    }
    draw_show();
}

int main(int count, char **words) {
    width = ask(ASK_COLUMNS, 0, 0, 0, 0) * LETTER_W;
    height = ask(ASK_ROWS, 0, 0, 0, 0) * LETTER_H;
    draw_start(width, height);
    show_text(start_page, "", "");
    for (int i = 1; i < count && strlen(typed) + strlen(words[i]) + 2 < sizeof typed; i++) {
        strcat(typed, i > 1 ? " " : "");
        strcat(typed, words[i]);
    }
    go_typed();
    for (int news = 1;;) {
        for (uint32_t key; (key = ask(ASK_KEY, 0, 0, 0, 0)); news = 1)
            press(key);
        news |= look_after_orders();
        if (news)
            draw();
        else
            ask(ASK_SLEEP, 1, 0, 0, 0);
        news = 0;
    }
}
