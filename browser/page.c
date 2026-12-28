// Finds a place for everything on a web page: words, pictures, lists, tables, and boxes at the right side.
// shortcut: goes by what the tags mean, without CSS, scripts and forms, add those if RYGAN ever needs more than reading
#include "browser.h"
#include <ctype.h>
#include <stdio.h>
#include <time.h>

#define DEPTH       400     // how many tags can be open inside each other. More than that don't change anything
#define COLUMNS     40      // in a table
#define TABLES      8       // inside each other
#define BOXES       4       // the same
#define MENUS       500
#define PICTURES    2000
#define ENDLESS     (1 << 20)  // wider than any page
#define WIDEST_CELL 500     // a column doesn't ask for more than this
#define SIDE        300     // the same for a box at the right side of the page
#define INDENT      24
#define BETWEEN     16      // between columns, and around boxes
#define GAP         10      // above and below a paragraph
#define PATIENCE    5       // how many seconds this can take. After that, you get to see what's there so far

// What we know about some tags. Each name has a space before and after it.
static const char blocks[] = " address article aside blockquote body center dd details dialog dir div dl dt fieldset "
    "figcaption figure footer form h1 h2 h3 h4 h5 h6 header hr html li main menu nav ol p pre section summary table ul ";
static const char spaced[] = " blockquote details dl figure ol p pre table ul ";  // blocks with a gap above and below
static const char headings[] = " h1 h2 h3 h4 h5 h6 ";
static const char singles[] = " area base br col embed hr img input link meta param source track wbr ";  // they have no end
static const char unread[] =
    " annotation annotation-xml audio button canvas datalist object option select svg template video ";
static const char raw[] = " script style title textarea iframe noembed noframes xmp ";  // there can't be tags in these

static struct look {         // how text looks right now
    int bold, slanted, faint, scale, rise;
    int typed;               // 1 if spaces and line breaks count
    int hidden;
    int in_menu;             // 1 in a menu that's open
    int folded;              // 1 if the page wants a part of this to be closed at first
    int boxes;               // how many of them this is in
    int flat;                // 1 in a table that's too deep inside others, or that's measured with them. Its rows are lines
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
    int narrow;              // how wide this row of a flat table is at least
} flow;

static struct element {      // a tag that's open
    char name[12];
    enum { PLAIN, BLOCK, INDENTED, BOX, TABLE, CELL, FLAT_CELL } kind;
    struct look look;        // from before it, like the next one
    struct flow flow;
    int number;              // of the last item, if it's a list
    int left;                // where it starts, if it's a box. 0 if it turned out too wide for one
    int column, columns;     // where it starts and how many it takes, if it's a cell
    int widest, longest;     // from before it, if it's a cell in a flat table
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
    enum { NOTHING, SPACE, BREAK } before;  // SPACE also if it's on the next line just because the last one was full
} *pieces;
static uint16_t *letters;
static struct link *links;
struct picture *pictures;
static size_t piece_count, piece_room, letter_count, letter_room, link_count, link_room, picture_room;
size_t picture_count;
static size_t word;          // where the current one starts in the letters
static int breaks;           // 1 if there is a line break before the next piece
static size_t selected, selected_end;  // these letters are selected, if there are any in between

static char *page;
static size_t page_length;
static int page_is_html;
char page_title[200];
int page_height;
const char *page_base;
size_t page_base_length;

static const char *now;      // what we're looking at
static clock_t started;
static int steps, is_late;
static char menu_open[MENUS];
static size_t menu_count;
static struct flow after_menu;  // where the last closed menu ended. `first` is how many pieces there were then
static const char *wanted;   // the part that someone is looking for, and where it is
static int wanted_at;

static void walk(const char *at);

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
    flow.high = flow.space = flow.narrow = 0;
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
    const int before = breaks ? BREAK : flow.space ? SPACE : NOTHING;
    int space = flow.space && flow.x > flow.left ? LETTER_W * look.scale : 0;
    if (space || flow.x == flow.left) {
        flow.run = piece_count;
        flow.run_x = flow.x + space;
    }
    while (flow.x > flow.left && flow.x + space + wide > edge())
        wrap();
    struct piece *last = !measuring && piece_count > flow.first ? &pieces[piece_count - 1] : &nowhere;
    if (look.link && last->link == look.link && last->kind == LETTERS)
        last->wide += space;  // you can also click between the words of a link
    flow.x += space;
    if (flow.x == flow.left && flow.left + wide > edge() && flow.y < flow.side_end)
        flow.y = flow.side_end;
    longest = larger(longest, flow.left + flow.x + wide - flow.run_x);
    struct piece *piece = &nowhere;
    if (!measuring && make_room(&pieces, piece_count, &piece_room, sizeof *pieces))
        piece = &pieces[piece_count++];
    *piece = (struct piece){ .x = flow.x, .y = flow.y, .wide = wide, .high = high, .link = look.link, .source = now,
        .scale = look.scale, .ink = look.link ? (look.faint ? FAINT : GREEN) : look.bold ? WHITE : GREY,
        .before = before };
    breaks &= measuring != 0;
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
    breaks |= !measuring;
    if (flow.x > flow.left)
        end_line();
}

// Ends the line and leaves this much room after it, unless the mark of a list item is waiting for its text.
static void gap(int high) {
    break_line();
    if (!flow.high)
        flow.y = larger(flow.y, flow.bottom + high);
}

static void add_letter(uint32_t character) {
    if (make_room(&letters, letter_count, &letter_room, sizeof *letters))
        letters[letter_count++] = letter_of(character);
}

// Whether you can't see this character, or it only changes the one before it, which the font can't do.
static int is_invisible(uint32_t c) {
    return (c >= 0x300 && c < 0x370) || (c >= 0x200b && c < 0x2010) || (c >= 0xfe00 && c < 0xfe10)
        || c == 0xad || c == 0x2060 || c == 0xfeff;
}

static void add(uint32_t c) {
    if (c >= 0x2000 && c < 0x200b)
        c = ' ';  // these are just narrower or wider ones
    if (look.hidden || is_invisible(c))
        return;
    if (look.typed && c == '\n') {
        flow.high = larger(flow.high, LINE_H);
        end_word();
        end_line();
        breaks |= !measuring;
    } else if (look.typed && c == '\t') {
        do
            add_letter(' ');
        while ((letter_count - word) % 8);
    } else if (c < ' ' || (c == ' ' && !look.typed)) {
        end_word();
        flow.space = 1;
    } else {
        add_letter(c == 0xa0 || c == 0x202f ? ' ' : c == 0x2d0 ? ':' : c);  // the first two keep words together
    }
}

// Adds the character at this place, and returns where the next one starts.
static const char *add_next(const char *at) {
    uint32_t c;
    at = read_character(at, &c, page_is_html);
    add(c);
    return at;
}

static void add_text(const char *from, size_t length) {
    for (const char *end = from + length; from < end;)
        from = add_next(from);
}

static void add_line(int left, int y, int wide) {
    if (measuring || !make_room(&pieces, piece_count, &piece_room, sizeof *pieces))
        return;
    pieces[piece_count++] = (struct piece){ .x = left, .y = y, .wide = wide, .high = 1, .source = now, .kind = LINE,
                                            .ink = DARK };
    flow.first = piece_count;
}

static size_t add_link(const char *address, size_t length, size_t menu) {
    if (measuring || !make_room(&links, link_count, &link_room, sizeof *links))
        return 1;
    links[link_count] = (struct link){ address, length, menu };
    return link_count++;
}

// The name of a menu can be the text in another tag, which has this id. It's mostly right at the start of the menu.
// Returns 0 if it isn't.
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
    at = tag_read(at, &tag);
    for (const char *stop = at ? at + 500 : NULL; at && at < stop && at < end;) {
        const char *next = *at == '<' ? tag_read(at, &inner) : NULL;
        if (next && inner.closes && inner.length == tag.length)
            break;
        at = next ? next : add_next(at);
    }
    return 1;
}

// Menus are often longer than the page itself, so they are closed at first: you only see their name, and can click on it.
// If there's nothing between two of them, they share a line.
static void start_menu(const struct tag *tag) {
    size_t number = menu_count++, link = look.link, length, id_length;
    const char *name = tag_find(tag, "aria-label", &length), *id = tag_find(tag, "aria-labelledby", &id_length);
    look.in_menu = number < MENUS && menu_open[number];
    end_word();
    if (!measuring && after_menu.first == piece_count && after_menu.left == flow.left && after_menu.right == flow.right
        && after_menu.y < flow.y)
        flow = after_menu;
    flow.space = 1;
    look.link = add_link(NULL, 0, number);
    add_text(look.in_menu ? "[- " : "[+ ", 3);
    if (name && length) {
        const char *stop = memchr(name, '.', length);  // some have whole sentences
        add_text(name, smaller(stop ? stop - name : (int)length, 60));
    } else if (!id || !id_length || number >= MENUS || !add_name(tag, id, id_length)) {
        add_text(look.folded ? "More" : "Menu", 4);
    }
    end_word();
    flow.space = 0;
    add_text("]", 1);
    end_word();
    flow.space = 1;
    look.link = link;
    look.hidden = !look.in_menu;
    if (look.in_menu) {
        break_line();
    } else if (!measuring) {
        after_menu = flow;
        after_menu.first = piece_count;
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

static void end_cell(const struct element *element) {
    struct table *table = &tables[table_count - 1];
    int *wide = &table->wide[element->column], *narrow = &table->narrow[element->column];
    break_line();
    if (measuring && element->columns == 1) {
        *wide = larger(*wide, smaller(widest, WIDEST_CELL) + BETWEEN);
        *narrow = larger(*narrow, smaller(longest, WIDEST_CELL) + BETWEEN);
    } else if (measuring) {
        table->least = larger(table->least, longest + BETWEEN);
    }
    table->bottom = larger(table->bottom, flow.bottom);
}

// Measures the cells of a flat table as if they stood next to each other.
static void start_flat_cell(const struct tag *tag) {
    struct element *element = push(tag, FLAT_CELL);
    element->widest = widest;
    element->longest = longest;
    look.bold |= tag_is(tag, " th ");
    widest = longest = 0;
    flow = (struct flow){ .right = ENDLESS };
}

static void end_flat_cell(const struct element *element) {
    break_line();
    flow = element->flow;
    flow.x += widest + BETWEEN;
    flow.narrow += longest + BETWEEN;
    widest = larger(element->widest, flow.x);
    longest = larger(element->longest, flow.narrow);
}

// What comes after a table goes below it.
static void end_table(const struct element *element) {
    int bottom = tables[--table_count].bottom;
    flow = element->flow;
    flow.first = piece_count;
    flow.y = flow.bottom = larger(bottom, flow.y);
}

// What comes after a box goes next to it.
static void end_box(const struct element *element) {
    int bottom = larger(flow.y, flow.bottom), side = element->left - BETWEEN;
    flow = element->flow;
    flow.first = piece_count;
    flow.side = flow.y < flow.side_end ? smaller(flow.side, side) : side;
    flow.side_end = bottom + BETWEEN / 2;
}

// Ends the tag that was opened last.
static void pop(void) {
    end_word();
    const struct element *element = &open[--depth];
    look = element->look;
    if (is_measured())
        return;
    if (element->kind == BLOCK || element->kind == INDENTED)
        break_line();
    if (flow.high && !strcmp(element->name, "li"))
        end_line();  // there is only a mark on it
    if (element->kind == INDENTED) {
        flow.x += element->flow.left - flow.left;
        flow.left = element->flow.left;
        flow.right = element->flow.right;
    }
    if (element->kind == CELL)
        end_cell(element);
    if (element->kind == FLAT_CELL)
        end_flat_cell(element);
    if (element->kind == TABLE)
        end_table(element);
    if (element->kind == BOX && element->left)
        end_box(element);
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

static int is_inside(const char *name) {
    return depth && !strcmp(open[depth - 1].name, name);
}

// Goes through what's in the tag that was just opened, without putting it on the page. Afterwards, `widest` and `longest`
// say how wide it is.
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

// Whether this belongs at the right side of the page, with the text next to it.
// shortcut: these are the names that Wikipedia uses, add others when a page needs them
static int is_box(const struct tag *tag) {
    static const char *names[] = { "infobox", "sidebar", "tright", "tleft", "floatright", "floatleft" };
    if (measuring || depth >= DEPTH - 2 || table_count || look.boxes == BOXES)
        return 0;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (tag_says(tag, "class", names[i]))
            return 1;
    return tag_says(tag, "typeof", "mw:file/thumb") || tag_says(tag, "typeof", "mw:file/frame")
        || tag_says(tag, "style", "float:right") || tag_says(tag, "style", "float: right")
        || tag_says(tag, "align", "right");
}

// Moves to the right side, for what's in the tag that was just opened. There is an element of the kind BOX around it.
static void start_box(int wide) {
    int right = flow.right, y = larger(flow.y, flow.side_end);
    if (wide > (right - flow.left) * 2 / 3)
        return;
    open[depth - 2].left = right - wide;
    flow = (struct flow){ .left = right - wide, .right = right, .x = right - wide, .y = y, .bottom = y - 100,
                          .first = piece_count };
}

// Shares the room out to the columns of a table. If there isn't enough, those that need more than they must have get less.
static void place_columns(struct table *table, int wide, int narrow) {
    const int room = edge() + BETWEEN - flow.left;  // the last column doesn't need the space after it
    int x = table->place[0] = flow.left;
    for (int i = 0; i < COLUMNS; i++) {
        x += wide <= room ? table->wide[i] : narrow >= room ? table->narrow[i] * room / narrow
            : table->narrow[i] + (table->wide[i] - table->narrow[i]) * (room - narrow) / (wide - narrow);
        table->place[i + 1] = x;
    }
    if (x < flow.left + table->least)
        table->place[table->columns] = flow.left + smaller(table->least, room);
}

static void start_table(const struct tag *tag, const char *at) {
    int box = is_box(tag), wide = 0, narrow = 0;
    gap(GAP);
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
    for (int i = 0; i < table->columns; i++) {
        wide += table->wide[i];
        narrow += table->narrow[i];
    }
    if (box)
        start_box(larger(smaller(wide, SIDE), smaller(larger(table->least, narrow), SIDE * 3 / 2)));
    else if (flow.y < flow.side_end && edge() + BETWEEN - flow.left < larger(wide * 2 / 3, narrow))
        flow.y = flow.side_end;  // next to the box, it would get too tight
    place_columns(table, wide, narrow);
    table->top = table->bottom = flow.y;
    table->rows = 0;
    memset(table->busy, 0, sizeof table->busy);
}

// Returns the table that we're in, or NULL if there is none, or if its rows are just lines.
static struct table *current_table(void) {
    return table_count && !look.flat ? &tables[table_count - 1] : NULL;
}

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

static void start_cell(struct table *table, const struct tag *tag) {
    int is_caption = tag_is(tag, " caption ");  // that's a row of its own, with a single cell
    if (is_caption || !table->rows)
        start_row(table);
    while (table->column < COLUMNS - 1 && table->taken[table->column])
        table->column++;
    int column = table->column, most = (measuring ? COLUMNS : table->columns) - column;
    int columns = larger(smaller(tag_number(tag, "colspan", is_caption ? COLUMNS : 1, COLUMNS), most), 1);
    int rows = tag_number(tag, "rowspan", 1, 1000);
    for (int i = column; i < column + columns; i++)
        table->busy[i] = larger(table->busy[i], rows - 1);
    table->column = smaller(column + columns, COLUMNS - 1);
    if (measuring && !is_caption)
        table->columns = larger(table->columns, column + columns);
    table->has_heads |= tag_is(tag, " th ");

    struct element *element = push(tag, CELL);
    element->column = column;
    element->columns = columns;
    look.bold |= tag_is(tag, " th caption ");
    widest = longest = 0;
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
    int is_whole = wide && high;
    pictures[picture_count] = (struct picture){ .source = source, .length = length, .asked_wide = wide, .asked_high = high,
        .wide = is_whole ? wide : 0, .high = is_whole ? high : 0, .state = is_known(source, length) ? NEW : BROKEN };
    return &pictures[picture_count++];
}

// Shows the text that stands for a picture. Formulas have one in a language of their own, but it's better than nothing.
static void add_description(const struct tag *tag, int wide) {
    static const char formula[] = "{\\displaystyle ";
    size_t length;
    const char *text = tag_find(tag, "alt", &length);
    if (!text && wide > 50) {  // it isn't just decoration, so say that there is something
        text = "picture";
        length = strlen(text);
    }
    if (!text || !length)
        return;
    if (length > sizeof formula && starts(text, formula)) {
        text += sizeof formula - 1;
        length -= sizeof formula;
    }
    int faint = look.faint;
    look.faint = 1;
    longest = larger(longest, smaller(wide, SIDE));  // a box without its picture doesn't get narrow
    add_text("[", 1);
    add_text(text, length);
    add_text("]", 1);
    end_word();
    look.faint = faint;
}

static void add_picture(const struct tag *tag) {
    size_t length;
    const char *source = tag_find(tag, "src", &length);
    int wide = tag_number(tag, "width", 0, 4000), high = tag_number(tag, "height", 0, 4000);
    if (wide == 1 || high == 1)
        return;  // nobody can see those. They only tell someone that you're here
    struct picture *picture = source ? picture_of(source, length, wide, high) : NULL;
    if (picture && !measuring) {
        picture->top = picture->bottom ? smaller(picture->top, flow.y) : flow.y;
        picture->bottom = larger(picture->bottom, flow.y + picture->high + 1);
    }
    if (!picture || !picture->wide || picture->state == BROKEN) {
        add_description(tag, wide);
        return;
    }
    wide = smaller(picture->wide, larger(flow.right - flow.left, LETTER_W));
    struct piece *piece = place(wide, larger((int64_t)picture->high * wide / picture->wide, 1));
    piece->kind = PICTURE;
    piece->first = picture - pictures;
}

// Some tags end others that nobody ended: a new paragraph also ends the last one.
static void end_others(const struct tag *tag) {
    if (tag_is(tag, blocks))
        end_tags(" p ", " td th caption table button ");
    if (tag_is(tag, " li "))
        end_tags(" li ", " ul ol menu table ");
    if (tag_is(tag, " dt dd "))
        end_tags(" dt dd ", " dl table ");
    if (tag_is(tag, " a "))
        end_tags(" a ", " td th caption table ");
    if (tag_is(tag, " option "))
        end_tags(" option ", " select ");
    if (tag_is(tag, " td th "))
        end_tags(" td th caption ", " table ");
    if (tag_is(tag, " tr "))
        end_tags(" tr caption ", " table ");
    if (tag_is(tag, " thead tbody tfoot caption "))
        end_tags(" thead tbody tfoot tr caption ", " table ");
}

static int is_hidden(const struct tag *tag) {
    size_t length;
    return (tag_is(tag, unread) && !look.typed) || tag_find(tag, "hidden", &length) || tag_says(tag, "style", "display:none")
        || tag_says(tag, "style", "display: none") || tag_says(tag, "class", "mw-editsection")
        || tag_says(tag, "class", "mw-jump-link") || tag_says(tag, "class", "mw-indicators");
}

// Whether this has a place of its own inside a table, like a name on a map. Without that place, it makes no sense.
static int is_placed(const struct tag *tag) {
    return table_count && (tag_says(tag, "style", "position:absolute") || tag_says(tag, "style", "position: absolute"));
}

static void open_single(const struct tag *tag) {
    if (tag_is(tag, " br ")) {
        flow.high = larger(flow.high, LINE_H);
        end_line();
    } else if (tag_is(tag, " hr ")) {
        gap(GAP);
        add_line(flow.left, flow.y, edge() - flow.left);
        flow.bottom = flow.y + 1;
        gap(GAP);
    } else if (tag_is(tag, " img ")) {
        add_picture(tag);
    } else if (tag_is(tag, " input ") && tag_says(tag, "aria-haspopup", "true") && !look.in_menu) {
        start_menu(tag);  // it goes up to the end of the tag that this is in
    } else if (tag_is(tag, " base ") && !page_base) {
        page_base = tag_find(tag, "href", &page_base_length);
    }
}

// Puts a dot or a number in front of a list item.
static void add_mark(struct element *list) {
    char mark[16] = "\xe2\x80\xa2";
    int count = 1, left = flow.left;
    if (!strcmp(list->name, "ol"))
        count = snprintf(mark, sizeof mark, "%d.", ++list->number);
    flow.x = flow.left = larger(left - (count + 1) * LETTER_W, 0);
    add_text(mark, strlen(mark));
    end_word();
    flow.left = left;
    flow.x = larger(left, flow.x);
    flow.space = 1;
}

// Changes how the text in this tag looks.
static void dress(const struct tag *tag) {
    size_t length;
    const char *address = tag_is(tag, " a ") ? tag_find(tag, "href", &length) : NULL;
    look.link = address ? add_link(address, length, 0) : look.link;
    look.bold |= tag_is(tag, " b strong th dt caption ") || tag_is(tag, headings);
    look.slanted |= tag_is(tag, " i em var dfn ");
    look.typed |= tag_is(tag, " pre ");
    look.folded |= tag_says(tag, "class", "mw-collapsed");
    look.scale = tag_is(tag, " h1 ") ? 2 : look.scale;
    if (tag_is(tag, " sup sub ")) {
        look.faint = 1;
        look.rise = tag_is(tag, " sup ") ? 4 : -3;
    }
}

// Opens a tag that isn't special: it may start a new line, and change how text looks.
static void open_usual(const struct tag *tag) {
    int is_heading = tag_is(tag, headings), is_block = tag_is(tag, blocks);
    int is_inner = tag_is(tag, " ul ol ") && is_inside("li"), is_indented = tag_is(tag, " ul ol menu dd blockquote ");
    if (is_heading || tag_is(tag, spaced))
        gap(is_heading ? LINE_H : is_inner ? 0 : GAP);
    else if (is_block || tag_is(tag, " tr caption "))
        break_line();
    flow.space |= tag_is(tag, " td th ");
    struct element *element = push(tag, is_indented ? INDENTED : is_block ? BLOCK : PLAIN);
    if (is_indented && flow.right - flow.left > 4 * INDENT) {
        flow.left += INDENT;
        flow.x = flow.left;
        flow.right -= tag_is(tag, " blockquote ") ? INDENT : 0;
    }
    if (tag_is(tag, " ol "))
        element->number = tag_number(tag, "start", 1, 1000000) - 1;
    if (tag_is(tag, " li ") && depth > 1)
        add_mark(&open[depth - 2]);
    dress(tag);
}

static int is_menu(const struct tag *tag) {
    return tag_is(tag, " nav ") || tag_says(tag, "role", "navigation")
        || (look.folded && tag_says(tag, "class", "mw-collapsible-content"));
}

// Whether this is the part of the page that someone is looking for.
static int is_wanted(const struct tag *tag) {
    if (!wanted || wanted_at >= 0 || measuring)
        return 0;
    size_t length;
    const char *id = tag_find(tag, "id", &length);
    if (!id && tag_is(tag, " a "))
        id = tag_find(tag, "name", &length);
    return id && length == strlen(wanted) && !memcmp(id, wanted, length);
}

static void open_tag(const struct tag *tag, const char *at) {
    end_word();
    end_others(tag);
    if (is_measured())
        return;
    struct table *table = current_table();
    if (!look.hidden && is_wanted(tag))
        wanted_at = flow.y;
    if (tag_is(tag, singles)) {
        if (!look.hidden)
            open_single(tag);
    } else if (look.hidden || is_hidden(tag) || is_placed(tag)) {
        push(tag, PLAIN);
        look.hidden = 1;
    } else if (!look.in_menu && is_menu(tag)) {
        push(tag, PLAIN);
        start_menu(tag);
    } else if (tag_is(tag, " table ")) {
        start_table(tag, at);
    } else if (table && tag_is(tag, " tr ")) {
        start_row(table);
        push(tag, PLAIN);
    } else if (table && tag_is(tag, " td th caption ")) {
        start_cell(table, tag);
    } else if (measuring && look.flat && tag_is(tag, " td th ") && depth < DEPTH) {
        start_flat_cell(tag);
    } else if (tag_is(tag, blocks) && is_box(tag)) {
        gap(0);
        push(NULL, BOX);
        push(tag, BLOCK);
        look.boxes++;
        measure(at);
        start_box(larger(longest, SIDE * 2 / 5));
    } else {
        open_usual(tag);
    }
}

static void close_tag(const struct tag *tag) {
    char name[16];
    if (snprintf(name, sizeof name, " %.*s ", (int)smaller(tag->length, sizeof name), tag->name) >= (int)sizeof name)
        return;
    for (char *c = name; *c; c++)
        *c = tolower((unsigned char)*c);
    end_word();
    size_t before = depth;
    int left = flow.left, right = edge(), hidden = look.hidden;
    end_tags(name, tag_is(tag, " table tr td th caption thead tbody tfoot ") ? " table " : " td th caption table ");
    if (depth == before || hidden || is_measured())
        return;
    if (tag_is(tag, " h1 h2 ") && !measuring && !table_count) {
        add_line(left, flow.y, right - left);
        flow.y = flow.bottom = flow.y + 2;
    }
    if (tag_is(tag, headings) || tag_is(tag, spaced))
        gap(tag_is(tag, " ul ol ") && is_inside("li") ? 0 : GAP);
}

// Skips what's in a tag like <script>, but keeps the title. Returns where the end tag starts.
static const char *skip(const struct tag *tag, const char *at) {
    const char *start = at, *end = page + page_length;
    while (at < end && !(at[0] == '<' && at[1] == '/' && !strncasecmp(at + 2, tag->name, tag->length)))
        at++;
    if (tag_is(tag, " title ") && !*page_title)
        read_text(page_title, sizeof page_title, start, at - start);
    return at;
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
        const char *next = page_is_html && *at == '<' ? tag_read(at, &tag) : NULL;
        now = at;
        if (!next) {
            next = add_next(at);
        } else if (tag.closes) {
            close_tag(&tag);
        } else if (tag_is(&tag, raw)) {
            next = skip(&tag, next);
        } else if (tag.length) {
            open_tag(&tag, next);
        }
        at = next;
    }
}

int page_lay_out(int wide, const char *part, int scroll) {
    size_t first = 0;
    while (first < piece_count && pieces[first].y < scroll)
        first++;
    const char *source = scroll && first < piece_count ? pieces[first].source : NULL;
    const int above = source ? pieces[first].y - scroll : 0;

    depth = base = table_count = piece_count = letter_count = word = menu_count = link_count = 0;
    look = (struct look){ .scale = 1, .typed = !page_is_html };
    flow = (struct flow){ .right = wide, .bottom = -100 };
    after_menu = (struct flow){ 0 };
    wanted = part;
    wanted_at = -1;
    started = clock();
    is_late = 0;
    add_link(NULL, 0, 0);  // 0 means that something isn't a link
    for (size_t i = 0; i < picture_count; i++)
        pictures[i].top = pictures[i].bottom = 0;
    walk(page);
    while (depth)
        pop();
    break_line();
    page_height = larger(flow.y, flow.side_end);

    for (first = 0; source && first < piece_count && pieces[first].source < source;)
        first++;
    return wanted_at >= 0 ? wanted_at : source && first < piece_count ? pieces[first].y - above : scroll;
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
    selected = selected_end = 0;
}

// Finds out which letters of a piece are selected. Returns how many.
static size_t selected_in(const struct piece *piece, size_t *from) {
    const size_t end = piece->first + piece->count;
    *from = piece->first > selected ? piece->first : selected;
    return piece->kind != LETTERS || *from >= end || *from >= selected_end ? 0
        : (end < selected_end ? end : selected_end) - *from;
}

// Turns the colours around where letters are selected. Between two words that's up to the next one.
static void draw_selected(const struct piece *piece, int left, int top) {
    const struct piece *next = piece + 1;
    const int wide = LETTER_W * piece->scale;
    size_t from, count = selected_in(piece, &from), unused;
    if (!count)
        return;
    const int start = (from - piece->first) * wide, is_next = next < pieces + piece_count && next->y == piece->y
        && next->x > piece->x && selected_in(next, &unused);
    draw_box(left + start, top, is_next ? next->x - piece->x - start : (int)count * wide, piece->high, GREY);
    draw_letters(left + start, top + (LINE_H - LETTER_H) / 2 * piece->scale, letters + from, count, piece->scale,
                 piece->slanted, BLACK);
}

void page_draw(int x, int y, int high) {
    for (const struct piece *piece = pieces; piece < pieces + piece_count; piece++) {
        int left = x + piece->x, top = y + piece->y;
        if (top >= high || top + piece->high < 0)
            continue;
        const struct picture *picture = piece->kind == PICTURE ? &pictures[piece->first] : NULL;
        if (piece->kind == LETTERS) {
            draw_letters(left, top + (LINE_H - LETTER_H) / 2 * piece->scale, letters + piece->first, piece->count,
                         piece->scale, piece->slanted, piece->ink);
            draw_selected(piece, left, top);
        } else if (picture && picture->state == READY)
            draw_picture(left, top, piece->wide, piece->high, picture);
        else
            draw_box(left, top, piece->wide, piece->high, picture ? SHADE : piece->ink);
    }
}

const struct link *page_link(int x, int y) {
    for (const struct piece *piece = pieces; piece < pieces + piece_count; piece++)
        if (piece->link && x >= piece->x && x < piece->x + piece->wide && y >= piece->y && y < piece->y + piece->high)
            return &links[piece->link];
    return NULL;
}

int page_letter(int x, int y) {
    const struct piece *closest = NULL;
    int64_t least = INT64_MAX;
    for (const struct piece *piece = pieces; piece < pieces + piece_count; piece++) {
        const int above = larger(piece->y - y, y - piece->y - piece->high + 1);
        const int beside = larger(piece->x - x, x - piece->x - piece->wide + 1);
        const int64_t distance = (int64_t)larger(above, 0) * ENDLESS + larger(beside, 0);
        if (piece->kind == LETTERS && distance < least) {
            least = distance;
            closest = piece;
        }
    }
    if (!closest)
        return 0;
    return closest->first + smaller(larger(x - closest->x, 0) / (LETTER_W * closest->scale), closest->count - 1);
}

void page_select(int from, int to) {
    selected = smaller(from, to);
    selected_end = from == to ? selected : (size_t)larger(from, to) + 1;
}

size_t page_copy(char *to, size_t room) {
    const struct piece *last = NULL;
    size_t length = 0, from;
    int before = NOTHING;
    for (const struct piece *piece = pieces; piece < pieces + piece_count; piece++) {
        const size_t count = selected_in(piece, &from);
        before = larger(before, piece->before);
        if (!count)
            continue;
        // What's next to each other in a table stays on one line.
        const int is_beside = last && piece->x >= last->x + last->wide && piece->y < last->y + last->high;
        if (last && before != NOTHING && length < room)
            to[length++] = before == BREAK && !is_beside ? '\n' : ' ';
        for (size_t i = from; i < from + count && length < room; i++)
            to[length++] = plain(character_of(letters[i]));
        last = piece;
        before = NOTHING;
    }
    return length;
}

void page_menu(size_t number) {
    if (number < MENUS)
        menu_open[number] ^= 1;
    selected = selected_end = 0;  // the letters after it get other numbers
}

size_t page_picture(int from, int to) {
    size_t i = 0;
    for (; i < picture_count; i++) {
        const struct picture *picture = &pictures[i];
        if (picture->state == NEW && picture->bottom && picture->bottom >= from && picture->top <= to)
            break;
    }
    return i;
}
