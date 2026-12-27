// Reads a web page and finds a place for everything on it: words, pictures, lists, tables, and boxes at the right side.
// shortcut: goes by what the tags mean, without CSS, scripts and forms, add those if RYGAN ever needs more than reading
#include "browser.h"
#include <ctype.h>
#include <time.h>

#define DEPTH       400     // how many tags can be open inside each other. More than that don't change anything
#define COLUMNS     40      // in a table
#define TABLES      8       // inside each other
#define MENUS       500
#define PICTURES    2000
#define ENDLESS     (1 << 20)  // wider than any page
#define WIDEST_CELL 500     // a column doesn't ask for more than this
#define SIDE        300     // the same for a box at the right side of the page
#define INDENT      24
#define BETWEEN     16      // between columns, and around boxes
#define PATIENCE    5       // how many seconds this can take. After that, you get to see what's there so far

struct tag {
    const char *name, *end;  // the attributes are between the name and the end
    size_t length;           // of the name, or 0 for a comment
    int closes;
};

static struct look {         // how text looks right now
    int bold, slanted, faint, scale, rise;
    int typed;               // 1 if spaces and line breaks count
    int hidden;
    int in_menu;             // 1 in a menu that's open
    int boxes;               // how many of them this is in
    int flat;                // 1 in a table that's only measured, or that's too deep inside others. Its rows are just lines
    size_t link;             // 0 for none
} look;

static struct flow {         // where things go
    int left, right;         // the edges
    int x, y;                // the next word goes here
    int high;                // how high this line is so far
    size_t first;            // the first piece on this line
    int space;               // 1 if there is a space before the next word
    size_t run;              // the first piece after the last space, and where that is. What comes after it stays with it
    int run_x;
    int bottom;              // where the last line ended
    int side, side_end;      // there is a box at the right side, from here on and up to this height
} flow;

static struct element {      // a tag that's open
    char name[12];
    enum { PLAIN, BLOCK, INDENTED, BOX, TABLE, CELL } kind;
    struct look look;        // from before it, like the next one
    struct flow flow;
    int number;              // of the last item in a list, or the left edge of a box, or the columns of a cell
} open[DEPTH];
static size_t depth, base;   // while we measure a tag, `base` is how many are open around it

static struct table {
    int wide[COLUMNS], narrow[COLUMNS];  // what each column needs so that nothing has to wrap, and at least
    int least;               // what cells need that go over several columns
    int columns, has_heads;
    int place[COLUMNS + 1];  // where each one starts
    int busy[COLUMNS], taken[COLUMNS];  // for how many more rows a cell from above is in the way, and if it is in this row
    int column, rows, top, bottom;      // of the current row
} tables[TABLES];
static size_t table_count;
static int measuring, widest, longest;  // the widest line, and the widest thing that can't wrap

static struct piece {        // something on the page: letters, a picture or a line
    int x, y, wide, high;
    size_t link;
    const char *source;      // where in the page it comes from
    enum { LETTERS, PICTURE, LINE } kind;
    size_t first, count;     // which letters, or which picture
    uint32_t ink;
    int scale, slanted;
} *pieces;
static uint16_t *letters;
static struct link *links;
struct picture *pictures;
static size_t piece_count, piece_room, letter_count, letter_room, link_count, link_room, picture_room;
size_t picture_count;
static size_t word;          // where the current one starts in the letters

static char *page;
static size_t page_length;
static int page_is_html;
static const char *now;      // what we're looking at
static clock_t started;
static int steps, is_late;
char page_title[200];
int page_height;
const char *page_base;
size_t page_base_length;
static char menu_open[MENUS];
static size_t menu_count;
static const char *wanted;   // the part that someone is looking for, and where it is
static int wanted_at;

static void walk(const char *at);
static const char *read_tag(const char *at, struct tag *tag);

static int smaller(int a, int b) {
    return a < b ? a : b;
}

static int larger(int a, int b) {
    return a > b ? a : b;
}

// Makes sure that there is room for one more in a list. Returns 0 if there isn't enough memory.
static int make_room(void *list, size_t count, size_t *room, size_t size) {
    if (count < *room)
        return 1;
    void *bigger = realloc(*(void **)list, (*room * 2 + 1000) * size);
    if (!bigger)
        return 0;
    *(void **)list = bigger;
    *room = *room * 2 + 1000;
    return 1;
}

// Whether the list has this name. There is a space before and after each one.
static int is_in(const char *list, const char *name, size_t length) {
    for (; *list; list++) {
        size_t i = 0;
        while (*list == ' ' && i < length && list[1 + i] == tolower((unsigned char)name[i]))
            i++;
        if (length && i == length && list[1 + i] == ' ')
            return 1;
    }
    return 0;
}

static int is(const struct tag *tag, const char *list) {
    return is_in(list, tag->name, tag->length);
}

// Finds the value of an attribute, like href in <a href="/page">. Returns NULL if the tag doesn't have it.
static const char *find(const struct tag *tag, const char *name, size_t *length) {
    for (const char *at = tag->name + tag->length; at < tag->end;) {
        while (at < tag->end && (isspace((unsigned char)*at) || *at == '/'))
            at++;
        const char *start = at;
        while (at < tag->end && !isspace((unsigned char)*at) && *at != '=')
            at++;
        size_t size = at - start;
        while (at < tag->end && isspace((unsigned char)*at))
            at++;
        const char *value = at;
        *length = 0;
        if (at < tag->end && *at == '=') {
            for (at++; at < tag->end && isspace((unsigned char)*at);)
                at++;
            char quote = at < tag->end && (*at == '"' || *at == '\'') ? *at++ : 0;
            for (value = at; at < tag->end && (quote ? *at != quote : !isspace((unsigned char)*at));)
                at++;
            *length = at - value;
            at += at < tag->end && quote;
        }
        if (size == strlen(name) && starts(start, name))
            return value;
    }
    return NULL;
}

// Whether an attribute has this text in it.
static int says(const struct tag *tag, const char *name, const char *text) {
    size_t length, size = strlen(text);
    const char *value = find(tag, name, &length);
    for (; value && length >= size; value++, length--)
        if (starts(value, text))
            return 1;
    return 0;
}

// Reads an attribute with a number. Returns `usual` if it isn't there, or if it's not a plain one.
static int number_in(const struct tag *tag, const char *name, int usual, int most) {
    size_t length, i = 0;
    const char *value = find(tag, name, &length);
    int number = 0;
    for (; value && i < length && isdigit((unsigned char)value[i]); i++)
        number = smaller(number * 10 + value[i] - '0', most);
    return !i || (i < length && value[i] == '%') ? usual : number;
}

// Pages write some characters as a name or a number, like &lt; or &#39; Returns where that ends, or NULL if it's just a "&".
static const char *read_code(const char *at, uint32_t *character) {
    static const char latin[] =  // from 160 on
        "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr deg plusmn sup2 sup3 acute micro "
        "para middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil "
        "Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde Ouml times Oslash Ugrave "
        "Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc atilde auml aring aelig ccedil egrave eacute ecirc euml "
        "igrave iacute icirc iuml eth ntilde ograve oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute "
        "thorn yuml ";
    static const struct { const char *name; uint16_t character; } others[] = {
        { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "ndash", 0x2013 },
        { "mdash", 0x2014 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "sbquo", 0x201a }, { "ldquo", 0x201c },
        { "rdquo", 0x201d }, { "bdquo", 0x201e }, { "dagger", 0x2020 }, { "bull", 0x2022 }, { "hellip", 0x2026 },
        { "prime", 0x2032 }, { "euro", 0x20ac }, { "trade", 0x2122 }, { "larr", 0x2190 }, { "uarr", 0x2191 },
        { "rarr", 0x2192 }, { "darr", 0x2193 }, { "minus", 0x2212 }, { "ne", 0x2260 }, { "le", 0x2264 }, { "ge", 0x2265 },
        { "ensp", ' ' }, { "emsp", ' ' }, { "thinsp", ' ' }, { "zwnj", 0x200c }, { "zwj", 0x200d },
    };
    const char *name = ++at;
    if (*at == '#') {
        int base = (*++at | 32) == 'x' ? 16 : 10;
        at += base == 16;
        const char *digit = at;
        for (*character = 0; isxdigit((unsigned char)*at) && (base == 16 || isdigit((unsigned char)*at)) && at - digit < 8; at++)
            *character = *character * base + (isdigit((unsigned char)*at) ? *at - '0' : (*at | 32) - 'a' + 10);
        return at > digit ? at + (*at == ';') : NULL;
    }
    while (isalnum((unsigned char)*at) && at - name < 10)
        at++;
    size_t length = at - name;
    if (*at++ != ';')
        return NULL;
    for (size_t i = 0; i < sizeof others / sizeof *others; i++)
        if (strlen(others[i].name) == length && !memcmp(others[i].name, name, length)) {
            *character = others[i].character;
            return at;
        }
    *character = 160;
    for (const char *start = latin; *start; ++*character, start = strchr(start, ' ') + 1)
        if (!strncmp(start, name, length) && start[length] == ' ')
            return at;
    return NULL;
}

// Reads one character and returns where the next one starts. Old pages may not use UTF-8, but the usual one from Windows.
static const char *read_character(const char *from, uint32_t *character) {
    static const uint16_t windows[32] = {
        0x20ac, 0, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17d, 0,
        0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0, 0x17e, 0x178,
    };
    const uint8_t *at = (const uint8_t *)from;
    int more = *at >= 0xf0 ? 3 : *at >= 0xe0 ? 2 : *at >= 0xc0 ? 1 : 0;
    if (*at < 0x80) {
        *character = *at;
        return from + 1;
    }
    *character = *at & (0x3f >> more);
    for (int i = 1; more && i <= more; i++) {
        if ((at[i] & 0xc0) != 0x80)
            more = 0;
        *character = *character << 6 | (at[i] & 0x3f);
    }
    if (!more)
        *character = *at < 0xa0 ? windows[*at - 0x80] : *at;
    return from + 1 + more;
}

void page_text(char *to, size_t room, const char *from, size_t length) {
    size_t size = 0;
    for (const char *end = from + length; from < end && size + 5 < room;) {
        uint32_t c = 0;
        const char *next = *from == '&' ? read_code(from, &c) : NULL;
        if (!next) {
            to[size++] = *from++;
            continue;
        }
        from = next;
        if (c < 0x80) {
            to[size++] = c ? c : ' ';
        } else {
            for (int shift = c < 0x800 ? 6 : c < 0x10000 ? 12 : 18, first = 1; shift >= 0; shift -= 6, first = 0)
                to[size++] = first ? (0xf0 << (18 - shift) / 6 & 0xff) | (c >> shift & 0x1f) : 0x80 | (c >> shift & 0x3f);
        }
    }
    to[size] = 0;
}

// Returns where this line has to end.
static int edge(void) {
    return flow.y < flow.side_end ? flow.side : flow.right;
}

static void end_line(void) {
    widest = larger(widest, flow.x);
    for (size_t i = flow.first; !measuring && i < piece_count; i++)
        pieces[i].y += flow.high - pieces[i].high;  // everything on a line stands on the same ground
    flow.y += flow.high;
    flow.bottom = flow.y;
    flow.x = flow.left;
    flow.high = flow.space = 0;
    flow.first = piece_count;
}

// Goes on with the next line, and takes everything since the last space along. So brackets and commas stay with their word.
static void wrap(void) {
    size_t count = piece_count;
    int x = flow.x, y = flow.y;
    if (flow.run_x <= flow.left) {  // that's too long for a line, so it has to end here
        flow.run = piece_count;
        flow.run_x = flow.x;
    }
    piece_count = flow.run;
    end_line();
    piece_count = count;
    for (size_t i = flow.run; !measuring && i < count; i++) {
        pieces[i].x += flow.left - flow.run_x;
        pieces[i].y += flow.y - y;
        flow.high = larger(flow.high, pieces[i].high);
    }
    flow.x += x - flow.run_x;
    flow.run_x = flow.left;
}

// Finds a place for the next thing on this line, or on the next one if it doesn't fit any more.
static struct piece *place(int wide, int high) {
    static struct piece nowhere;
    int space = flow.space && flow.x > flow.left ? LETTER_W * look.scale : 0;
    if (space || flow.x == flow.left) {
        flow.run = piece_count;
        flow.run_x = flow.x + space;
    }
    while (flow.x > flow.left && flow.x + space + wide > edge())
        wrap();
    if (space && look.link && !measuring && piece_count > flow.first && pieces[piece_count - 1].link == look.link)
        pieces[piece_count - 1].wide += pieces[piece_count - 1].kind == LETTERS ? space : 0;  // you can click there, too
    flow.x += space;
    if (flow.x == flow.left && flow.left + wide > edge() && flow.y < flow.side_end)
        flow.y = flow.side_end;
    longest = larger(longest, flow.left + flow.x + wide - flow.run_x);
    struct piece *piece = &nowhere;
    if (!measuring && make_room(&pieces, piece_count, &piece_room, sizeof *pieces))
        piece = &pieces[piece_count++];
    *piece = (struct piece){ .x = flow.x, .y = flow.y, .wide = wide, .high = high, .link = look.link, .source = now,
        .scale = look.scale, .ink = look.link ? (look.faint ? FAINT : GREEN) : look.bold ? WHITE : GREY };
    flow.x += wide;
    flow.high = larger(flow.high, high);
    flow.space = 0;
    return piece;
}

static void end_word(void) {
    while (word < letter_count) {
        size_t fit = larger((flow.right - flow.left) / (LETTER_W * look.scale), 1), count = letter_count - word;
        count = count < fit ? count : fit;
        struct piece *piece = place(count * LETTER_W * look.scale, LINE_H * look.scale);
        piece->first = word;
        piece->count = count;
        piece->slanted = look.slanted;
        piece->y -= look.rise;
        word += count;
    }
}

static void break_line(void) {
    end_word();
    if (flow.x > flow.left)
        end_line();
}

// Ends the line and leaves this much room after it.
static void gap(int high) {
    break_line();
    flow.y = larger(flow.y, flow.bottom + high);
}

static void add_letter(uint16_t letter) {
    if (make_room(&letters, letter_count, &letter_room, sizeof *letters))
        letters[letter_count++] = letter;
}

static void add(uint32_t c) {
    if (look.hidden)
        return;
    if (c >= 0x2000 && c < 0x200b)
        c = ' ';  // just narrower or wider ones
    if (look.typed && c == '\n') {
        flow.high = larger(flow.high, LINE_H);
        end_word();
        end_line();
    } else if (look.typed && c == '\t') {
        do
            add_letter(letter_of(' '));
        while ((letter_count - word) % 8);
    } else if (c <= ' ' && !(look.typed && c == ' ')) {
        end_word();
        flow.space = 1;
    } else if (c == 0xad || (c >= 0x300 && c < 0x370) || (c >= 0x200b && c < 0x2010) || c == 0x2060 || (c >= 0xfe00 && c < 0xfe10)
               || c == 0xfeff) {
        // these are invisible, or change the letter before them, which the font can't do
    } else {
        add_letter(letter_of(c == 0xa0 || c == 0x202f ? ' ' : c == 0x2d0 ? ':' : c));  // some spaces keep words together
    }
}

// Adds the character at this place, and returns where the next one starts.
static const char *add_next(const char *at) {
    uint32_t c;
    const char *next = *at == '&' && page_is_html ? read_code(at, &c) : NULL;
    next = next ? next : read_character(at, &c);
    add(c);
    return next;
}

static void add_text(const char *from, size_t length) {
    for (const char *end = from + length; from < end;)
        from = add_next(from);
}

static void add_line(int left, int y, int wide) {
    if (measuring || !make_room(&pieces, piece_count, &piece_room, sizeof *pieces))
        return;
    pieces[piece_count++] = (struct piece){ .x = left, .y = y, .wide = wide, .high = 1, .source = now, .kind = LINE, .ink = DARK };
    flow.first = piece_count;
}

static size_t add_link(const char *address, size_t length, size_t menu) {
    if (measuring || !make_room(&links, link_count, &link_room, sizeof *links))
        return 1;
    links[link_count] = (struct link){ address, length, menu };
    return link_count++;
}

// The name of a menu can be the text in another tag, which has this id. It's mostly right at the start of the menu.
static int add_name(const struct tag *menu, const char *id, size_t length) {
    const char *end = page + page_length - length - 5, *at = menu->end;
    end = end - at > 20000 ? at + 20000 : end;
    while (at < end && !(starts(at, "id=") && !memcmp(at + 4, id, length) && at[4 + length] == at[3]))
        at++;
    if (at >= end)
        return 0;
    while (*at != '<')
        at--;
    struct tag tag, inner;
    at = read_tag(at, &tag);
    for (const char *stop = at ? at + 500 : NULL; at && at < stop && at < end;) {
        const char *next = *at == '<' ? read_tag(at, &inner) : NULL;
        if (next && inner.closes && inner.length == tag.length)
            break;
        at = next ? next : add_next(at);
    }
    return 1;
}

// Menus are often longer than the page itself, so they are closed at first. Returns whether this one is open.
static int add_menu(const struct tag *tag) {
    size_t number = menu_count++, length, link = look.link, id_length;
    const char *name = find(tag, "aria-label", &length), *stop = name ? memchr(name, '.', length) : NULL;
    const char *id = find(tag, "aria-labelledby", &id_length);
    int is_open = number < MENUS && menu_open[number];
    end_word();
    flow.space = 1;
    look.link = add_link(NULL, 0, number);
    add_text(is_open ? "[- " : "[+ ", 3);
    if (name && length)
        add_text(name, smaller(stop ? stop - name : (int)length, 60));
    else if (!id || !id_length || number >= MENUS || !add_name(tag, id, id_length))
        add_text("Menu", 4);
    end_word();
    flow.space = 0;
    add_text("]", 1);
    end_word();
    flow.space = 1;
    look.link = link;
    if (is_open)
        break_line();
    return is_open;
}

// Goes on to the next row of a table, or to its first one.
static void start_row(struct table *table) {
    break_line();
    if (table->rows++ && table->has_heads && table->bottom > table->top) {
        add_line(table->place[0], table->bottom + 3, table->place[table->columns] - table->place[0] - BETWEEN);
        table->bottom += 4;
    }
    table->top = table->bottom;
    table->column = 0;
    for (int i = 0; i < COLUMNS; i++) {
        table->taken[i] = table->busy[i] > 0;
        table->busy[i] -= table->busy[i] > 0;
    }
}

static struct element *push(const struct tag *tag, int kind) {
    static struct element nowhere;
    struct element *element = depth < DEPTH ? &open[depth++] : &nowhere;
    *element = (struct element){ .kind = kind, .look = look, .flow = flow };
    for (size_t i = 0; tag && i < tag->length && i < sizeof element->name - 1; i++)
        element->name[i] = tolower((unsigned char)tag->name[i]);
    return element;
}

// Whether the tag that we measure has just ended.
static int is_measured(void) {
    return measuring && depth == base;
}

static void pop(void) {
    end_word();
    const struct element *element = &open[--depth];
    look = element->look;
    if (is_measured())
        return;
    const struct flow before = element->flow;
    if (element->kind == BLOCK || element->kind == INDENTED)
        break_line();
    if (flow.high && !strcmp(element->name, "li"))
        end_line();  // there is only a mark on it
    if (element->kind == INDENTED) {
        flow.x += before.left - flow.left;
        flow.left = before.left;
        flow.right = before.right;
    }
    if (element->kind == CELL) {
        struct table *table = &tables[table_count - 1];
        break_line();
        int column = element->number / 100, columns = element->number % 100;
        if (measuring && columns == 1) {
            table->wide[column] = larger(table->wide[column], smaller(widest, WIDEST_CELL) + BETWEEN);
            table->narrow[column] = larger(table->narrow[column], smaller(longest, WIDEST_CELL) + BETWEEN);
        } else if (measuring) {
            table->least = larger(table->least, longest + BETWEEN);
        }
        table->bottom = larger(table->bottom, flow.bottom);
    }
    if (element->kind == TABLE) {
        int bottom = tables[--table_count].bottom;
        flow = before;
        flow.first = piece_count;
        flow.y = flow.bottom = larger(bottom, flow.y);
    }
    if (element->kind == BOX && element->number) {
        int bottom = larger(flow.y, flow.bottom), side = element->number - BETWEEN;
        flow = before;
        flow.first = piece_count;
        flow.side = flow.y < flow.side_end ? smaller(flow.side, side) : side;
        flow.side_end = bottom + BETWEEN / 2;
    }
    if (depth > base && open[depth - 1].kind == BOX)  // that's not a tag, but goes with the one that just ended
        pop();
}

// Ends the innermost tag with one of these names, and all that's open inside it. But nothing beyond one of the `walls`.
static void end_tags(const char *names, const char *walls) {
    for (size_t i = depth; i > base; i--) {
        const char *name = open[i - 1].name;
        if (is_in(names, name, strlen(name))) {
            while (depth >= i)
                pop();
            return;
        }
        if (is_in(walls, name, strlen(name)))
            return;
    }
}

// Goes through what's in the tag that was just opened, without putting it on the page. Afterwards, `widest` and `longest` say
// how wide it is.
static void measure(const char *at) {
    const struct look old_look = look;
    const struct flow old_flow = flow;
    const size_t old[] = { depth, base, table_count, menu_count, piece_count, word };
    measuring++;
    base = depth - 1;
    widest = longest = 0;
    flow = (struct flow){ .right = ENDLESS };
    walk(at);
    end_word();
    widest = larger(widest, flow.x);
    measuring--;
    look = old_look;
    flow = old_flow;
    depth = old[0];
    base = old[1];
    table_count = old[2];
    menu_count = old[3];
    piece_count = old[4];
    word = letter_count = old[5];
}

// The rest of what's in this tag goes to the right side of the page, and the text goes on next to it.
static void start_box(int wide) {
    int right = flow.right, y = larger(flow.y, flow.side_end);
    if (wide > (right - flow.left) * 2 / 3)
        return;
    open[depth - 2].number = right - wide;  // the BOX is right before the tag
    flow = (struct flow){ .left = right - wide, .right = right, .x = right - wide, .y = y, .bottom = y - 100, .first = piece_count };
}

// shortcut: these are the names that Wikipedia uses, add others when a page needs them
static int is_box(const struct tag *tag) {
    static const char *names[] = { "infobox", "sidebar", "tright", "tleft", "floatright", "floatleft" };
    if (measuring || depth >= DEPTH - 2 || table_count || look.boxes == 4)
        return 0;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (says(tag, "class", names[i]))
            return 1;
    return says(tag, "typeof", "mw:file/thumb") || says(tag, "typeof", "mw:file/frame") || says(tag, "style", "float:right")
        || says(tag, "style", "float: right") || says(tag, "align", "right");
}

static void start_table(const struct tag *tag, const char *at) {
    int box = is_box(tag);
    gap(10);
    if (measuring || table_count == TABLES || depth > DEPTH - 10) {
        push(tag, BLOCK);
        look.flat = 1;
        return;
    }
    if (box)
        push(NULL, BOX);
    push(tag, TABLE);
    look.boxes += box;
    look.typed = 0;
    struct table *table = &tables[table_count++];
    memset(table, 0, sizeof *table);
    measure(at);

    int wide = 0, narrow = 0, room = edge() - flow.left;
    for (int i = 0; i < table->columns; i++) {
        wide += table->wide[i];
        narrow += table->narrow[i];
    }
    if (box)
        start_box(larger(smaller(wide, SIDE), smaller(larger(table->least, narrow), SIDE * 3 / 2)));
    else if (wide > room && flow.y < flow.side_end)
        flow.y = flow.side_end;
    room = edge() + BETWEEN - flow.left;  // the last column doesn't need the space after it
    int x = table->place[0] = flow.left;
    for (int i = 0; i < COLUMNS; i++) {
        x += wide <= room ? table->wide[i] : narrow >= room ? table->narrow[i] * room / narrow
            : table->narrow[i] + (table->wide[i] - table->narrow[i]) * (room - narrow) / (wide - narrow);
        table->place[i + 1] = x;
    }
    if (x < flow.left + table->least)
        table->place[table->columns] = flow.left + smaller(table->least, room);
    table->top = table->bottom = flow.y;
    table->rows = 0;
    memset(table->busy, 0, sizeof table->busy);
}

static void start_cell(const struct tag *tag) {
    struct table *table = &tables[table_count - 1];
    int is_caption = is(tag, " caption ");
    if (is_caption || !table->rows)
        start_row(table);
    while (table->column < COLUMNS - 1 && table->taken[table->column])
        table->column++;
    int column = table->column, most = (measuring ? COLUMNS : table->columns) - column;
    int columns = is_caption ? larger(table->columns, 1) : number_in(tag, "colspan", 1, 1000);
    int rows = is_caption ? 1 : number_in(tag, "rowspan", 1, 1000);
    columns = larger(smaller(columns, most), 1);
    for (int i = column; i < column + columns; i++)
        table->busy[i] = larger(table->busy[i], rows - 1);
    push(tag, CELL)->number = column * 100 + (is_caption ? 2 : columns);
    table->column = smaller(column + columns, COLUMNS - 1);
    if (measuring && !is_caption)
        table->columns = larger(table->columns, column + columns);
    widest = longest = 0;
    look.bold = look.bold || is(tag, " th caption ");
    int left = measuring ? 0 : table->place[column], right = measuring ? ENDLESS : table->place[column + columns] - BETWEEN;
    flow = (struct flow){ .left = left, .right = larger(right, left + LETTER_W), .x = left, .y = table->top,
                          .bottom = table->top - 100, .first = piece_count };
}

// Drawings are a language of their own, which the browser doesn't know, and some small pictures are right in the page.
static int is_known(const char *source, size_t length) {
    if (length > 5 && starts(source, "data:"))
        return 0;
    for (; length >= 4; source++, length--)
        if ((starts(source, ".svg") && (length == 4 || source[4] == '?')) || starts(source, "/svg/"))
            return 0;
    return 1;
}

// Finds the picture with this address and size in the list, or adds it.
static struct picture *picture_of(const char *source, size_t length, int wide, int high) {
    for (size_t i = 0; i < picture_count; i++)
        if (pictures[i].length == length && pictures[i].asked_wide == wide && pictures[i].asked_high == high
            && !memcmp(pictures[i].source, source, length))
            return &pictures[i];
    if (picture_count == PICTURES || !make_room(&pictures, picture_count, &picture_room, sizeof *pictures))
        return NULL;
    pictures[picture_count] = (struct picture){ .source = source, .length = length, .asked_wide = wide, .asked_high = high,
        .state = is_known(source, length) ? NEW : BROKEN };
    if (wide && high) {
        pictures[picture_count].wide = wide;
        pictures[picture_count].high = high;
    }
    return &pictures[picture_count++];
}

static void add_picture(const struct tag *tag) {
    size_t length, alt_length;
    const char *source = find(tag, "src", &length), *alt = find(tag, "alt", &alt_length);
    int wide = number_in(tag, "width", 0, 4000), high = number_in(tag, "height", 0, 4000);
    if (wide == 1 || high == 1)
        return;  // nobody can see those. They only tell someone that you're here
    struct picture *picture = source ? picture_of(source, length, wide, high) : NULL;
    if (picture && !measuring && !picture->y)
        picture->y = flow.y;
    if (picture && picture->wide && picture->state != BROKEN) {
        int room = larger(flow.right - flow.left, LETTER_W);
        wide = smaller(picture->wide, room);
        struct piece *piece = place(wide, larger((int64_t)picture->high * wide / picture->wide, 1));
        piece->kind = PICTURE;
        piece->first = picture - pictures;
        return;
    }
    static const char formula[] = "{\\displaystyle ";
    if (alt && alt_length > sizeof formula && starts(alt, formula)) {
        alt += sizeof formula - 1;
        alt_length -= sizeof formula;
    }
    if (!alt || !alt_length)
        return;
    int faint = look.faint;
    look.faint = 1;
    longest = larger(longest, smaller(wide, SIDE));  // a box without its picture doesn't get narrow
    add_text("[", 1);
    add_text(alt, alt_length);
    add_text("]", 1);
    end_word();
    look.faint = faint;
}

static void open_tag(const struct tag *tag, const char *at) {
    static const char blocks[] = " address article aside blockquote body center dd details dialog dir div dl dt fieldset figcaption "
        "figure footer form h1 h2 h3 h4 h5 h6 header hr html li main menu nav ol p pre section summary table ul ";
    static const char gaps[] = " blockquote details dl figure ol p pre table ul ";
    static const char hidden[] = " annotation annotation-xml audio button canvas datalist object option select svg template video ";
    static const char empty[] = " area base br col embed hr img input link meta param source track wbr ";
    size_t length;
    end_word();
    if (is(tag, blocks))
        end_tags(" p ", " td th caption table button ");
    if (is(tag, " li "))
        end_tags(" li ", " ul ol menu table ");
    if (is(tag, " dt dd "))
        end_tags(" dt dd ", " dl table ");
    if (is(tag, " a option "))
        end_tags(is(tag, " a ") ? " a " : " option ", " td th caption table select ");
    if (is(tag, " tr thead tbody tfoot td th caption "))
        end_tags(is(tag, " td th ") ? " td th caption " : is(tag, " tr ") ? " tr caption " : " thead tbody tfoot tr caption ",
                 " table ");
    if (is_measured())
        return;
    if (look.hidden) {
        if (!is(tag, empty))
            push(tag, PLAIN);
        return;
    }
    const char *id = find(tag, "id", &length);
    if (!id && is(tag, " a "))
        id = find(tag, "name", &length);
    if (wanted && !measuring && wanted_at < 0 && id && length == strlen(wanted) && !memcmp(id, wanted, length))
        wanted_at = flow.y;

    int is_menu = is(tag, " nav ") || says(tag, "role", "navigation");
    if (is(tag, " br ")) {
        flow.high = larger(flow.high, LINE_H);
        end_line();
    } else if (is(tag, " hr ")) {
        gap(10);
        add_line(flow.left, flow.y, edge() - flow.left);
        flow.bottom = flow.y + 1;
        gap(10);
    } else if (is(tag, " img ")) {
        add_picture(tag);
    } else if (is(tag, " input ") && says(tag, "aria-haspopup", "true") && !look.in_menu) {
        look.in_menu = add_menu(tag);  // what comes after this belongs to the menu, up to the end of the tag that it's in
        look.hidden = !look.in_menu;
    } else if (is(tag, " base ") && !page_base) {
        page_base = find(tag, "href", &page_base_length);
    } else if (is(tag, empty)) {
        // the others have nothing to show
    } else if ((is(tag, hidden) && !look.typed) || find(tag, "hidden", &length) || says(tag, "style", "display:none")
               || says(tag, "style", "display: none") || says(tag, "class", "mw-editsection")
               || says(tag, "class", "mw-jump-link")) {
        push(tag, PLAIN);
        look.hidden = 1;
    } else if (is_menu && !look.in_menu) {
        push(tag, PLAIN);
        look.in_menu = add_menu(tag);
        look.hidden = !look.in_menu;
    } else if (is(tag, " table ")) {
        start_table(tag, at);
    } else if (is(tag, " tr ") && table_count && !look.flat) {
        start_row(&tables[table_count - 1]);
        push(tag, PLAIN);
    } else if (is(tag, " td th caption ") && table_count && !look.flat) {
        tables[table_count - 1].has_heads |= is(tag, " th ");
        start_cell(tag);
    } else if (is_box(tag) && is(tag, blocks)) {
        gap(0);
        push(NULL, BOX);
        push(tag, BLOCK);
        look.boxes++;
        measure(at);
        start_box(larger(longest, 120));
    } else {
        if (is(tag, " h1 h2 h3 h4 h5 h6 "))
            gap(LINE_H);
        else if (is(tag, gaps))
            gap(is(tag, " ul ol ") && look.link == 0 && depth && !strcmp(open[depth - 1].name, "li") ? 0 : 10);
        else if (is(tag, blocks) || is(tag, " tr caption "))
            break_line();
        if (is(tag, " td th "))
            flow.space = 1;
        struct element *element = push(tag, is(tag, " ul ol menu dd blockquote ") ? INDENTED : is(tag, blocks) ? BLOCK : PLAIN);
        if (element->kind == INDENTED && flow.right - flow.left > 4 * INDENT) {
            flow.left += INDENT;
            flow.x = flow.left;
        }
        if (is(tag, " blockquote "))
            flow.right -= flow.right - flow.left > 4 * INDENT ? INDENT : 0;
        if (is(tag, " ol "))
            element->number = number_in(tag, "start", 1, 1000000) - 1;
        if (is(tag, " li ") && depth > 1) {
            struct element *list = &open[depth - 2];
            char mark[16] = "\xe2\x80\xa2";
            if (!strcmp(list->name, "ol")) {
                char *end = mark + 14;
                *end = 0;
                *--end = '.';
                for (int number = ++list->number; number || end == mark + 13; number /= 10)
                    *--end = '0' + number % 10;
                memmove(mark, end, strlen(end) + 1);
            }
            int before = flow.left, wide = (mark[0] < 0 ? 2 : (int)strlen(mark) + 1) * LETTER_W;
            flow.x = flow.left = larger(flow.left - wide, 0);
            add_text(mark, strlen(mark));
            end_word();
            flow.left = before;
            flow.x = larger(before, flow.x);
            flow.space = 1;
        }
        if (is(tag, " a ")) {
            const char *address = find(tag, "href", &length);
            if (address)
                look.link = add_link(address, length, 0);
        }
        if (is(tag, " b strong h1 h2 h3 h4 h5 h6 th dt caption "))
            look.bold = 1;
        if (is(tag, " h1 "))
            look.scale = 2;
        if (is(tag, " i em var dfn "))
            look.slanted = 1;
        if (is(tag, " sup sub ")) {
            look.faint = 1;
            look.rise = is(tag, " sup ") ? 4 : -3;
        }
        if (is(tag, " pre "))
            look.typed = 1;
    }
}

static void close_tag(const struct tag *tag) {
    char name[16] = " ";
    if (tag->length > sizeof name - 3)
        return;
    for (size_t i = 0; i < tag->length; i++)
        name[1 + i] = tolower((unsigned char)tag->name[i]);
    strcat(name, " ");
    end_word();
    size_t before = depth;
    int is_heading = is(tag, " h1 h2 "), left = flow.left, right = edge(), hidden = look.hidden;
    end_tags(name, is(tag, " table tr td th caption thead tbody tfoot ") ? " table " : " td th caption table ");
    if (depth == before || hidden || is_measured())
        return;
    if (is_heading && !measuring && !table_count) {
        add_line(left, flow.y, right - left);
        flow.y = flow.bottom = flow.y + 2;
    }
    if (is(tag, " p ul ol dl pre blockquote table figure h1 h2 h3 h4 h5 h6 "))
        gap(is(tag, " ul ol ") && depth > 1 && !strcmp(open[depth - 1].name, "li") ? 0 : 10);
}

// Reads the tag that starts here. Returns where the page goes on after it, or NULL if this is just a "<".
static const char *read_tag(const char *at, struct tag *tag) {
    if (starts(at, "<!--")) {
        const char *end = strstr(at + 4, "-->");
        tag->length = 0;
        return end ? end + 3 : page + page_length;
    }
    tag->closes = at[1] == '/';
    tag->name = at + 1 + tag->closes;
    tag->length = 0;
    if (!isalpha((unsigned char)*tag->name) && *tag->name != '!' && *tag->name != '?')
        return NULL;
    while (isalnum((unsigned char)tag->name[tag->length]) || tag->name[tag->length] == '-' || tag->name[tag->length] == ':')
        tag->length++;
    char quote = 0;  // a > between quotes doesn't end the tag
    for (at = tag->name + tag->length; *at && (quote || *at != '>'); at++) {
        if (quote)
            quote = *at == quote ? 0 : quote;
        else if ((*at == '"' || *at == '\'') && at[-1] == '=')
            quote = *at;
    }
    tag->end = at;
    return at + !!*at;
}

// Some pages are made to keep a browser busy forever.
static int is_too_late(void) {
    if (++steps % 1000 == 0 && clock() - started > PATIENCE * CLOCKS_PER_SEC)
        is_late = 1;
    return is_late;
}

// Goes through the page from here on, or only up to the end of the tag that we measure.
static void walk(const char *at) {
    const char *end = page + page_length;
    while (at < end && !is_measured() && !is_too_late()) {
        struct tag tag;
        const char *next = page_is_html && *at == '<' ? read_tag(at, &tag) : NULL;
        now = at;
        if (!next) {
            at = add_next(at);
            continue;
        }
        if (tag.length && tag.closes)
            close_tag(&tag);
        else if (is(&tag, " script style title textarea iframe noembed noframes xmp ")) {
            const char *start = next;  // there are no tags in these
            while (next < end && !(next[0] == '<' && next[1] == '/' && !strncasecmp(next + 2, tag.name, tag.length)))
                next++;
            if (is(&tag, " title ") && !*page_title)
                page_text(page_title, sizeof page_title, start, next - start);
        } else if (tag.length)
            open_tag(&tag, next);
        at = next;
    }
}

int page_lay_out(int wide, const char *anchor, int scroll) {
    size_t first = 0;
    while (first < piece_count && pieces[first].y < scroll)
        first++;
    const char *source = first < piece_count ? pieces[first].source : NULL;
    const int above = source ? pieces[first].y - scroll : 0;

    depth = base = table_count = piece_count = letter_count = word = menu_count = 0;
    link_count = 0;
    look = (struct look){ .scale = 1, .typed = !page_is_html };
    flow = (struct flow){ .right = wide, .bottom = -100 };
    wanted = anchor;
    wanted_at = -1;
    started = clock();
    is_late = 0;
    add_link(NULL, 0, 0);  // 0 means that something isn't a link
    for (size_t i = 0; i < picture_count; i++)
        pictures[i].y = 0;
    walk(page);
    while (depth)
        pop();
    break_line();
    page_height = larger(flow.y, flow.side_end);
    for (first = 0; source && scroll && first < piece_count; first++)
        if (pieces[first].source >= source) {
            scroll = pieces[first].y - above;
            break;
        }
    return wanted_at < 0 ? scroll : wanted_at;
}

void page_load(char *text, size_t length, int is_html) {
    free(page);
    for (size_t i = 0; i < picture_count; i++)
        free(pictures[i].dots);
    picture_count = piece_count = 0;
    *page_title = 0;
    memset(menu_open, 0, sizeof menu_open);
    for (size_t i = 0; i < length; i++)
        text[i] = text[i] ? text[i] : ' ';
    page = text;
    page_length = length;
    page_base = NULL;
    page_is_html = is_html;
}

void page_draw(int x, int y, int high) {
    for (const struct piece *piece = pieces; piece < pieces + piece_count; piece++) {
        int left = x + piece->x, top = y + piece->y;
        if (top >= high || top + piece->high < 0)
            continue;
        if (piece->kind == LINE) {
            draw_box(left, top, piece->wide, 1, piece->ink);
        } else if (piece->kind == LETTERS) {
            draw_letters(left, top + (LINE_H - LETTER_H) / 2 * piece->scale, letters + piece->first, piece->count, piece->scale,
                         piece->slanted, piece->ink);
        } else {
            const struct picture *picture = &pictures[piece->first];
            if (picture->state == READY && picture->wide == piece->wide)
                draw_picture(left, top, piece->wide, piece->high, picture->dots);
            else
                draw_box(left, top, piece->wide, piece->high, SHADE);
        }
    }
}

const struct link *page_link(int x, int y) {
    for (const struct piece *piece = pieces; piece < pieces + piece_count; piece++)
        if (piece->link && x >= piece->x && x < piece->x + piece->wide && y >= piece->y && y < piece->y + piece->high)
            return &links[piece->link];
    return NULL;
}

void page_menu(size_t number) {
    if (number < MENUS)
        menu_open[number] ^= 1;
}
