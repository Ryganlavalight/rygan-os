// Standard programs take their window for Linux's console. They move the cursor, clear and scroll parts of the window and choose
// colors with codes that start with Esc. And they can ask for every key right away, where the arrows and the like are codes, too.
#include "linux.h"

#define PLAIN  -1                   // in place of a color: the usual one
#define MIXED  (1 << 24)            // added to one that isn't from Linux's list

enum { ENTER_ENDS_LINE = 0400 };                                   // the bits in choices.in that matter here,
enum { CHANGES = 1, LINE_GOES_BACK = 4 };                          // in choices.out
enum { STOPS = 1, WAITS_FOR_ENTER = 2, SHOWS_KEYS = 8 };           // and in choices.local.
enum { INTERRUPTS, QUITS, ERASES, CLEARS, ENDS_INPUT, TIME, LEAST, PAUSES = 10 };  // And these are places in choices.special

void console_start(struct program *p) {
    const struct looks plain = { .ink = PLAIN, .paper = PLAIN };
    p->console = (struct console){ .ink = p->text->ink, .looks = plain, .kept_looks = plain, .choices = {
        0x500, 5, 0xbf, 0x8a3b, 0, { 3, 28, 127, 21, 4, 0, 1, 0, 17, 19, 26, 0, 18, 15, 23, 22 } } };
}

// Whoever prints after the program does that in the usual colors.
void console_end(struct program *p) {
    p->text->ink = p->console.ink;
    p->text->paper = BLACK;
    if (p->text == terminal)
        text_cursor(terminal, 1);
}

static void move_to(struct program *p, int column, int row) {
    struct text *text = p->text;
    const int columns = text->columns, rows = text->rows, before = text->row;
    column = column < 0 ? 0 : column < columns ? column : columns - 1;
    row = row < 0 ? 0 : row < rows ? row : rows - 1;
    if (row != before)
        log_char('\n');
    text_move(text, (row - before) * columns + column - (int)text->column);
    p->console.is_full = 0;
}

// Where the part ends that scrolls. A window may get another size at any time.
static size_t end_of(const struct program *p) {
    return p->console.end && p->console.end < p->text->rows ? p->console.end : p->text->rows;
}

// Moves the rows from this one on up, or down if it's negative. They end where the part ends that scrolls.
static void shift_rows(struct program *p, size_t top, int by) {
    struct text *text = p->text;
    const size_t end = end_of(p), rows = top < end ? end - top : 0, wish = by < 0 ? -by : by, count = wish < rows ? wish : rows;
    text_copy(text, 0, by < 0 ? top : top + count, 0, by < 0 ? top + count : top, text->columns, rows - count);
    text_wipe(text, 0, by < 0 ? top : top + rows - count, text->columns, count, p->console.paper);
}

// The same for the characters from the cursor on, to the left.
static void shift_characters(struct program *p, int by) {
    struct text *text = p->text;
    const size_t column = text->column, row = text->row, left = text->columns - column;
    const size_t wish = by < 0 ? -by : by, count = wish < left ? wish : left;
    text_copy(text, by < 0 ? column : column + count, row, by < 0 ? column + count : column, row, left - count, 1);
    text_wipe(text, by < 0 ? column : text->columns - count, row, count, 1, p->console.paper);
}

static void next_row(struct program *p) {
    struct text *text = p->text;
    struct console *k = &p->console;
    const int all_scrolls = !k->top && end_of(p) == text->rows, column = text->column;
    if (!all_scrolls && text->row + 1 == end_of(p)) {
        shift_rows(p, k->top, 1);
    } else if (all_scrolls) {
        const uint32_t paper = text->paper;
        text->paper = k->paper;
        text_char(text, '\n');  // a window that remembers older text does that here
        text->paper = paper;
        text_move(text, column);
    } else {
        move_to(p, column, text->row + 1);
    }
    k->is_full = 0;
}

static void put(struct program *p, char c) {
    struct text *text = p->text;
    struct console *k = &p->console;
    if (k->is_full) {
        text_move(text, -(int)text->column);
        next_row(p);
    }
    text_put(text, text->column, text->row, c, text->ink);
    if (text->column + 1 < text->columns)
        text_move(text, 1);
    else
        k->is_full = !k->stays;  // a new row only starts with the next character, so that programs can fill the last one
}

// A color from Linux's list: 16 with names, 216 mixed ones and 24 greys. On black, the first ones are RYGAN's, because Linux's
// blue is hard to read there.
static uint32_t color(int number, int is_on_black) {
    static const uint32_t ours[] = { DARK, RED, LIT, YELLOW, BLUE, PURPLE, CYAN, GREY },
        names[] = { BLACK, 0xaa0000, 0x00aa00, 0xaa5500, 0x0000aa, 0xaa00aa, 0x00aaaa, GREY,
                    0x555555, 0xff5555, 0x55ff55, 0xffff55, 0x5555ff, 0xff55ff, 0x55ffff, WHITE },
        parts[] = { 0, 95, 135, 175, 215, 255 };
    if (number >= MIXED)
        return number - MIXED;
    if (number < 16)
        return number < 8 && is_on_black ? ours[number] : names[number];
    if (number >= 232)
        return (8 + 10 * (number - 232)) * 0x10101;
    number -= 16;
    return parts[number / 36] << 16 | parts[number / 6 % 6] << 8 | parts[number % 6];
}

static void use_looks(struct program *p) {
    const struct looks *l = &p->console.looks;
    const uint32_t paper = l->paper == PLAIN ? BLACK : color(l->paper, 0);
    const uint32_t ink = l->is_underlined ? WHITE : l->is_dim ? DIM : l->ink != PLAIN ? color(l->ink + (l->is_bold && l->ink < 8 ? 8 : 0), !paper)
        : l->is_bold ? WHITE : p->console.ink;
    p->console.paper = paper;
    p->text->ink = l->is_swapped ? paper : ink;
    p->text->paper = l->is_swapped ? ink : paper;
}

static void choose_looks(struct program *p) {
    struct looks *l = &p->console.looks;
    const int *code = p->console.code, *end = code + p->console.codes + 1;
    for (; code < end; code++) {
        const int c = *code, kind = c / 10;
        int *const place = kind == 3 || kind == 9 ? &l->ink : &l->paper;
        if (!c)
            *l = (struct looks){ .ink = PLAIN, .paper = PLAIN };
        else if (c == 1)
            l->is_bold = 1;
        else if (c == 2)
            l->is_dim = 1;
        else if (c == 4 || c == 24)
            l->is_underlined = c == 4;
        else if (c == 7 || c == 27)
            l->is_swapped = c == 7;
        else if (c == 21 || c == 22)
            l->is_bold = l->is_dim = 0;
        else if ((c == 38 || c == 48) && end - code > 2 && code[1] == 5)
            *place = code[2] & 0xff, code += 2;
        else if ((c == 38 || c == 48) && end - code > 4 && code[1] == 2)
            *place = MIXED | (code[2] & 0xff) << 16 | (code[3] & 0xff) << 8 | (code[4] & 0xff), code += 4;
        else if (c == 39 || c == 49)
            *place = PLAIN;
        else if ((kind == 3 || kind == 4) && c % 10 < 8)
            *place = c % 10;
        else if ((kind == 9 || kind == 10) && c % 10 < 8)
            *place = 8 + c % 10;
    }
    use_looks(p);
}

static void keep_place(struct program *p) {
    struct console *k = &p->console;
    k->kept_looks = k->looks;
    k->kept_column = p->text->column;
    k->kept_row = p->text->row;
}

static void go_back(struct program *p) {
    struct console *k = &p->console;
    k->looks = k->kept_looks;
    use_looks(p);
    move_to(p, k->kept_column, k->kept_row);
}

static void clear(struct program *p) {
    text_wipe(p->text, 0, 0, p->text->columns, p->text->rows, p->console.paper);
}

// Codes of two characters, Esc and this one.
static void short_code(struct program *p, char c) {
    struct console *k = &p->console;
    if (c == '7')
        keep_place(p);
    if (c == '8')
        go_back(p);
    if (c == 'E')
        move_to(p, 0, p->text->row);
    if (c == 'D' || c == 'E')
        next_row(p);
    if (c == 'M' && p->text->row == k->top)
        shift_rows(p, k->top, -1);
    else if (c == 'M')
        move_to(p, p->text->column, (int)p->text->row - 1);
    if (c == 'c') {
        k->looks = (struct looks){ .ink = PLAIN, .paper = PLAIN };
        k->top = k->end = k->stays = 0;
        use_looks(p);
        text_cursor(p->text, 1);
        clear(p);
        move_to(p, 0, 0);
    }
}

// Codes with a question mark switch something on or off.
static void change(struct program *p, int what, int on) {
    if (what == 7) {
        p->console.stays = !on;
        p->console.is_full &= on;
    }
    if (what == 25)
        text_cursor(p->text, on);
    if (what == 1049 && on)
        keep_place(p);
    if (what == 47 || what == 1047 || what == 1049)  // another page for a while. RYGAN doesn't keep the first one
        clear(p);
    if (what == 1049 && !on)
        go_back(p);
}

// Most codes start with Esc and [, then have numbers, and end with a letter that says what it's about.
static void long_code(struct program *p, char letter) {
    struct text *text = p->text;
    struct console *k = &p->console;
    const int a = k->code[0], b = k->code[1], n = a ? a : 1, column = text->column, row = text->row;
    const int columns = text->columns, rows = text->rows;
    if (k->mark == '?' && (letter == 'h' || letter == 'l'))
        for (int i = 0; i <= k->codes; i++)
            change(p, k->code[i], letter == 'h');
    if (k->mark)
        return;
    switch (letter) {
    case 'A': move_to(p, column, row - n); break;
    case 'B': case 'e': move_to(p, column, row + n); break;
    case 'C': case 'a': move_to(p, column + n, row); break;
    case 'D': move_to(p, column - n, row); break;
    case 'E': move_to(p, 0, row + n); break;
    case 'F': move_to(p, 0, row - n); break;
    case 'G': case '`': move_to(p, n - 1, row); break;
    case 'd': move_to(p, column, n - 1); break;
    case 'H': case 'f': move_to(p, b - 1, n - 1); break;
    case 'J': case 'K':  // 0 clears what comes after the cursor, 1 what's before it, and 2 both. K only does that in its row
        text_wipe(text, a ? 0 : column, row, (a == 1 ? column + 1 : columns) - (a ? 0 : column), 1, k->paper);
        if (letter == 'J' && a != 1)
            text_wipe(text, 0, row + 1, columns, rows - row - 1, k->paper);
        if (letter == 'J' && a)
            text_wipe(text, 0, 0, columns, row, k->paper);
        break;
    case 'L': shift_rows(p, row, -n); break;
    case 'M': shift_rows(p, row, n); break;
    case 'S': shift_rows(p, k->top, n); break;
    case 'T': shift_rows(p, k->top, -n); break;
    case '@': shift_characters(p, -n); break;
    case 'P': shift_characters(p, n); break;
    case 'X': text_wipe(text, column, row, n < columns - column ? n : columns - column, 1, k->paper); break;
    case 'm': choose_looks(p); break;
    case 'r':  // from now on, only these rows scroll
        if (n < (b && b < rows ? b : rows)) {
            k->top = n - 1;
            k->end = b;
            move_to(p, 0, 0);
        }
        break;
    case 's': keep_place(p); break;
    case 'u': go_back(p); break;
    }
}

void console_print(struct program *p, char c) {
    enum { TEXT, AFTER_ESCAPE, IN_CODE, IN_NAME, ONE_MORE };
    struct text *text = p->text;
    struct console *k = &p->console;
    if (c == '\x1b') {
        k->state = AFTER_ESCAPE;
    } else if (k->state == AFTER_ESCAPE) {
        k->state = c == '[' ? IN_CODE : c == ']' ? IN_NAME : c >= ' ' && c < '0' ? ONE_MORE : TEXT;
        memset(k->code, 0, sizeof k->code);
        k->codes = k->mark = 0;
        if (k->state == TEXT)
            short_code(p, c);
    } else if (k->state == IN_CODE) {
        int *const number = &k->code[k->codes];
        if (c >= '0' && c <= '9')
            *number = *number < 10000 ? *number * 10 + c - '0' : *number;
        else if ((c == ';' || c == ':') && k->codes < CONSOLE_CODES - 1)
            k->codes++;
        else if (c >= '@')
            k->state = TEXT, long_code(p, c);
        else if (c != ';' && c != ':')
            k->mark = c;
    } else if (k->state == IN_NAME) {  // a name for the window, up to \a. Or one of Linux's own codes: P with 7 digits, or R
        k->mark = k->codes++ ? k->mark : c;
        if (c == '\a' || k->mark == 'R' || (k->mark == 'P' && k->codes == 8))
            k->state = TEXT;
    } else if (k->state == ONE_MORE) {
        k->state = TEXT;
    } else if (c == '\n') {
        log_char(c);
        if (k->choices.out & CHANGES && k->choices.out & LINE_GOES_BACK)
            text_move(text, -(int)text->column);
        next_row(p);
    } else if (c == '\t') {
        log_char(' ');
        move_to(p, (text->column / 8 + 1) * 8, text->row);
    } else if (c == '\b' || c == '\r') {
        move_to(p, c == '\r' ? 0 : (int)text->column - 1, text->row);
    } else if ((uint8_t)c >= ' ' && c != 127) {
        log_char(c);
        if (text->parts && (c & 0xc0) != 0x80) {
            text->parts = 0;
            put(p, '?');
        }
        if (text_whole(text, &c))
            put(p, c);
    }
}

// Remembers what you type, for the names of files.
static void note(struct console *k, uint8_t key) {
    size_t length = strlen(k->typed);
    if (key >= ' ') {
        if (length == sizeof k->typed - 1)
            memmove(k->typed, k->typed + 1, length--);
        k->typed[length] = key;
        k->typed[length + 1] = 0;
    } else if (key == '\b' && length) {
        k->typed[length - 1] = 0;
    } else if (key == '\b') {
        k->cut++;
    } else {
        if (key == '\n') {
            memcpy(k->entered, k->typed, sizeof k->entered);
            k->entered_cut = k->cut;
        }
        memset(k->typed, 0, sizeof k->typed);
        k->cut = 0;
    }
}

static int console_wants_all(const struct program *p) {
    return !(p->console.choices.local & WAITS_FOR_ENTER);
}

// Someone pressed a key. As long as the program waits for whole lines, only text matters. Otherwise it gets what Linux's console
// sends for this key.
void console_key(struct program *p, uint8_t key) {
    static const char *const codes[] = {
        [KEY_UP] = "\x1b[A", [KEY_DOWN] = "\x1b[B", [KEY_RIGHT] = "\x1b[C", [KEY_LEFT] = "\x1b[D", [KEY_HOME] = "\x1b[1~",
        [KEY_DELETE] = "\x1b[3~", [KEY_END] = "\x1b[4~", [KEY_PAGE_UP] = "\x1b[5~", [KEY_PAGE_DOWN] = "\x1b[6~", [KEY_F5] = "\x1b[[E",
        [KEY_F6] = "\x1b[17~",
        ['\b'] = "\x7f", [KEY_ALL] = "\x01", [KEY_COPY] = "\x03", [KEY_LINE] = "\x0c", [KEY_PASTE] = "\x16", [KEY_CUT] = "\x18",
        [KEY_UNDO] = "\x1a",
    };
    static const char *const more_codes[] = { "\x1b[[A", "\x1b[[B", "\x1b[[C", "\x1b[[D", "", "", "\x1b[18~", "\x1b[19~", "\x1b[20~",
        "\x1b[21~", "\x1b[23~", "\x1b[24~" };  // for F1 to F12, without F5 and F6
    const uint8_t *special = p->console.choices.special;
    const int wants_all = console_wants_all(p), kind = key & ~KEY_SHIFT, is_marked = key != kind;
    if (kind == KEY_PASTE && (is_marked || !wants_all)) {
        for (size_t i = 0; i < clipboard_length; i++) {
            note(&p->console, clipboard[i]);
            program_add_key(p, clipboard[i] != '\n' || p->console.choices.in & ENTER_ENDS_LINE ? (uint8_t)clipboard[i] : '\r');
        }
        return;
    }
    note(&p->console, is_marked ? 0 : kind);
    const int signal = kind == KEY_COPY && special[INTERRUPTS] == 3 ? SIGINT : key == ('\\' | KEY_SHIFT) && special[QUITS] == 28 ? SIGQUIT
        : kind == KEY_UNDO && special[PAUSES] == 26 && p->is_linux ? SIGTSTP : 0;  // nobody could let other programs go on
    if (signal && p->console.choices.local & STOPS) {
        p->taken = p->added;
        p->console.line_length = p->console.line_at = p->console.is_done = 0;
        signal_group(p->group, signal, p);
        p->stop |= !p->process;       // it has only just started
    } else if (!wants_all && p->sees_keys) {
        program_add_key(p, kind);
    } else if (!wants_all) {
        if (kind >= ' ' || kind == '\n' || kind == '\b' || kind == KEY_ESCAPE)  // which ends programs that are made for RYGAN. Arrows have no use
            program_add_key(p, is_marked && kind > ' ' ? kind & 31 : kind);
    } else if (is_marked && kind > ' ' && kind <= ' ' + 12) {
        for (const char *code = more_codes[kind - ' ' - 1]; *code; code++)
            program_add_key(p, (uint8_t)*code);
    } else if (is_marked && kind > ' ') {
        if (kind >= 'A' && kind <= 'Z')    // with Alt
            program_add_key(p, KEY_ESCAPE);
        program_add_key(p, kind >= 'A' && kind <= 'Z' ? kind + 32 : kind == '/' ? 31 : kind & 31);
    } else if (kind < (int)(sizeof codes / sizeof *codes) && codes[kind]) {
        for (const char *code = codes[kind]; *code; code++)
            program_add_key(p, (uint8_t)*code);
    } else {
        program_add_key(p, kind != '\n' || p->console.choices.in & ENTER_ENDS_LINE ? kind : '\r');
    }
}

// Takes what was typed, up to the end of a line. The program only gets that once it's whole.
static void read_line(struct program *w) {
    struct console *k = &w->console;
    const int shows = k->choices.local & SHOWS_KEYS;
    for (uint8_t key; !k->is_done && (key = program_read_key(w));) {
        key = key == '\r' ? '\n' : key == k->choices.special[ERASES] ? '\b' : key;  // from when it still wanted every key
        do {
            if ((key == '\b' || key == k->choices.special[CLEARS]) && k->line_length) {
                k->line_length--;
                if (shows) {
                    text_move(w->text, -1);
                    text_put(w->text, w->text->column, w->text->row, ' ', GREY);
                }
            } else if (key == k->choices.special[ENDS_INPUT] && !w->sees_keys) {  // there, 4 is an arrow
                k->is_done = 1;
            } else if (key == '\n' || (key >= ' ' && k->line_length < sizeof k->line - 1)) {
                k->line[k->line_length++] = key;
                k->is_done = key == '\n';
                if (shows || key == '\n')
                    print_to(w->text, key);
            }
        } while (key == k->choices.special[CLEARS] && k->line_length);  // that's Ctrl+U, which takes all of it away
    }
}

int console_has_keys(struct program *w) {
    struct console *k = &w->console;
    if (console_wants_all(w))
        return k->line_at < k->line_length || program_has_key(w);
    read_line(w);
    return k->is_done;
}

// Gives the program what was typed, or as much of it as it wants.
int64_t console_read(struct program *p, uint8_t *to, size_t room, int waits) {
    struct program *w = p->window;
    struct console *k = &w->console;
    const uint64_t end = console_wants_all(w) && !k->choices.special[LEAST] ? ticks + k->choices.special[TIME] * (TICKS_PER_SECOND / 10) : FOREVER;
    while (!console_has_keys(w)) {
        if (!waits)
            return EAGAIN;
        const int64_t problem = wait_step(p, end);
        if (problem)
            return problem == EINTR ? EINTR : 0;  // it may not want to wait for longer
    }
    size_t size = 0;
    if (k->is_done || k->line_at < k->line_length) {
        const size_t left = k->line_length - k->line_at;
        size = left < room ? left : room;
        memcpy(to, k->line + k->line_at, size);
        k->line_at += size;
        if (k->line_at == k->line_length)
            k->line_at = k->line_length = k->is_done = 0;
        return size;
    }
    while (size < room && program_has_key(w))
        to[size++] = program_read_key(w);
    return size;
}

// The size of the window, and what the program chooses about it. The numbers are Linux's, like everything here.
int64_t console_asks(struct program *p, uint64_t what, uint64_t at) {
    enum { GET = 0x5401, SET, SET_AFTER_TEXT, SET_WITHOUT_KEYS, EMPTY = 0x540b, TAKE = 0x540e, GROUP, SET_GROUP, SIZE = 0x5413, SET_SIZE,
           LET_GO = 0x5422, SESSION = 0x5429 };
    struct program *w = p->window;
    struct choices *choices = &w->console.choices;
    const uint16_t size[4] = { w->text->rows, w->text->columns };
    switch (what) {
    case SIZE: return give(p, at, size, sizeof size);
    case GET: return give(p, at, choices, sizeof *choices);
    case GROUP: return give(p, at, &w->group, 4);
    case SESSION: return give(p, at, &p->process->session, 4);
    case SET_GROUP:
        if (!gets(p, at, 4))
            return EFAULT;
        w->group = *(const int *)at;
        return 0;
    case SET: case SET_AFTER_TEXT: case SET_WITHOUT_KEYS:
        if (!gets(p, at, sizeof *choices))
            return EFAULT;
        memcpy(choices, (const void *)at, sizeof *choices);
        w->drew |= console_wants_all(w);
        if (what == SET_WITHOUT_KEYS)
            w->taken = w->added;
        return 0;
    case EMPTY:
        if (at != 1)
            w->taken = w->added;
        return 0;
    case TAKE: case LET_GO: case SET_SIZE: return 0;
    }
    return ENOTTY;
}
