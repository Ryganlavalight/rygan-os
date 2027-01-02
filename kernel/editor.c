// The editor: shows a text file, lets you change it and saves it by itself. It starts with your notes, in the file "notes".
// Code has colors, and F5 compiles and runs it, or builds RYGAN if it's a part of that. The editor also keeps the clipboard:
// the text that was copied last.
// shortcut: only one file at a time, open more windows when that's not enough
#include "kernel.h"

#define ROOM (64 << 10)  // the biggest file that fits, in bytes
#define GUTTER 6         // how many columns at the left are for the line numbers, because compilers talk about those
#define TAB 4            // a tab goes on to the next column that's a multiple of this
#define WRONG 0x551111   // what's behind a line with a mistake

struct text *editor_page;
char clipboard[ROOM];
size_t clipboard_length;

static char lock;                        // whoever works with these has it, because saving is a job of its own:
static char name[NAME_ROOM] = "notes";
static char text[ROOM];
static size_t length, cursor;
static size_t mark;                      // what's between this and the cursor is selected
static char before[ROOM];                // for undo: the text before the last big change or break in typing
static size_t before_length, before_cursor;
static uint64_t last_key;                // when the last key came, in ticks
static size_t first_row;                 // the one at the top of the window
static int follow;                       // 1 if the window has to show the cursor, because it moved
static int ready;                        // 0 as long as RYGAN doesn't know what's in the file, so it mustn't change it
static int changed;                      // 1 if the window has to show something new
static uint64_t opened;                  // how many files were opened
static uint64_t seen = -1;               // which change of the files the text is from
static volatile uint64_t edits, saved;   // how many changes there were, and how many of them are on the disk
static volatile uint64_t save_at;        // when to save, in ticks
static const char *volatile problem;     // why the file can't be read or saved, or NULL
static int compiles;                     // 1 after F5, until the terminal is done with it
static char note[LINE_SIZE];             // what's wrong with the code, or nothing,
static size_t wrong_line;                // and in which line that is, or 0

void clipboard_set(const char *from, size_t size) {
    clipboard_length = size < ROOM ? size : ROOM;
    memcpy(clipboard, from, clipboard_length);
}

// Goes over the character at this place, which can have several bytes. Returns where the next one is, and in which column.
static size_t next_char(size_t place, size_t *column) {
    char looks;
    *column += text[place] == '\t' ? TAB - *column % TAB : 1;
    return place + font_char(text + place, length - place, &looks);
}

// Finds where the character before this place starts.
static size_t last_char(size_t place) {
    size_t size = place < 4 ? place : 4;
    char looks;
    while (size > 1 && font_char(text + place - size, size, &looks) != size)
        size--;
    return place - size;
}

// Tells in which column this place is, if the row starts there.
static size_t find_column(size_t start, size_t place) {
    size_t column = 0;
    while (start < place)
        start = next_char(start, &column);
    return column;
}

// Finds where the next row starts, or a place past the end if there is none. A row ends with a line break or the last word
// that fits. It's one character shorter than there is room for, so that the cursor always fits, too.
static size_t next_row(size_t start) {
    size_t word = 0;
    for (size_t i = start, column = 0; i < length;) {
        const size_t at = column, next = next_char(i, &column);
        if (text[i] == '\n')
            return next;
        if (text[i] == ' ' || text[i] == '\t')
            word = next;
        if (at >= editor_page->columns - GUTTER - 1)
            return word ? word : i;
        i = next;
    }
    return length + 1;
}

// Tells which row this place is in, and where that starts.
static size_t find_row(size_t place, size_t *start) {
    size_t row = 0, next;
    for (*start = 0; (next = next_row(*start)) <= place; *start = next)
        row++;
    return row;
}

// Finds the place for the cursor that's closest to this row and column.
static size_t find_place(size_t row, size_t column) {
    size_t start = 0, next, after;
    while ((next = next_row(start)) <= length && row--)
        start = next;
    for (size_t at = 0; start < length && (after = next_char(start, &at)) < next && at <= column;)
        start = after;
    return start;
}

// Puts this in place of a part of the text, and the cursor behind it.
static void replace(size_t from, size_t to, const char *with, size_t size) {
    size_t kept = length - (to - from), room = kept < ROOM - 1 ? ROOM - 1 - kept : 0;  // a last line break may need a place
    size = size < room ? size : room;
    memmove(text + from + size, text + to, length - to);
    memcpy(text + from, with, size);
    length = kept + size;
    cursor = mark = from + size;
    wrong_line = *note = 0;
    if (edits++ == saved)
        save_at = ticks + TICKS_PER_SECOND;  // so no more than this second gets lost if the power goes out
}

static void remember(void) {
    memcpy(before, text, length);
    before_length = length;
    before_cursor = cursor;
}

static void undo(void) {
    size_t most = length > before_length ? length : before_length, old = length, to = before_cursor;
    for (size_t i = 0; i < most; i++) {  // the two change places, so a second undo takes the first one back
        char c = text[i];
        text[i] = before[i];
        before[i] = c;
    }
    length = before_length;
    before_length = old;
    before_cursor = cursor;
    replace(to, to, "", 0);
}

static int is_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_digit(char c) {
    return c >= '0' && c <= '9';
}

static int is_ry(void) {
    return ends_with(name, ".ry");
}

// Whether this word belongs to the language itself, C or Ry. In Ry, capitals don't matter.
static int is_keyword(const char *word, size_t size) {
    static const char c[] = " auto bool break case char const continue default do double else enum extern false float for "
        "goto if inline int long register restrict return short signed sizeof static struct switch true typedef union unsigned "
        "void volatile while ";
    static const char ry[] = " if then else end repeat times while for each in from to by function return stop skip and or not mod is "
        "yes no nothing add remove item ";
    const char *words = is_ry() ? ry : c;
    for (size_t i = 0, last = strlen(words) - size; size < strlen(words) && i < last; i++) {
        size_t same = 0;
        while (same < size && (word[same] | (is_ry() ? 0x20 : 0)) == words[i + 1 + same])
            same++;
        if (words[i] == ' ' && same == size && words[i + 1 + size] == ' ')
            return 1;
    }
    return 0;
}

// Finds the end of the piece of code that starts here, and the color for it. That's a comment, a text, a word, a number or
// just one character.
static size_t next_piece(size_t at, uint32_t *ink) {
    const size_t start = at;
    const char first = text[at++];
    *ink = GREY;
    if (is_ry() ? first == '#' : first == '/' && at < length && text[at] == '/') {
        while (at < length && text[at] != '\n')
            at++;
        *ink = DIM;
    } else if (!is_ry() && first == '/' && at < length && text[at] == '*') {
        for (at++; at < length && (at < start + 4 || text[at - 2] != '*' || text[at - 1] != '/');)
            at++;
        *ink = DIM;
    } else if (first == '"' || first == '\'') {
        while (at < length && text[at] != first && text[at] != '\n')
            at += text[at] == '\\' && at + 1 < length ? 2 : 1;
        at += at < length && text[at] == first;
        *ink = LIT;
    } else if (is_letter(first)) {
        while (at < length && (is_letter(text[at]) || is_digit(text[at])))
            at++;
        *ink = is_keyword(text + start, at - start) ? BLUE : at < length && text[at] == '(' ? CYAN : GREY;
    } else if (is_digit(first)) {
        while (at < length && (is_letter(text[at]) || is_digit(text[at]) || text[at] == '.'))
            at++;
        *ink = YELLOW;
    } else if (first == '#') {  // like #include
        while (at < length && is_letter(text[at]))
            at++;
        *ink = PURPLE;
    } else if (first & 0x80) {  // C only has these in comments and texts, so it may be what's wrong
        *ink = RED;
    }
    return at;
}

static void set_note(size_t line, const char *what) {
    char number[21] = "";
    const char *parts[] = { "Line ", digits(number + 20, line, 10), ": ", what };
    size_t size = 0;
    for (size_t i = line ? 0 : 3; i < 4; i++)
        for (const char *c = parts[i]; *c && *c != '\n' && size < sizeof note - 1; c++)
            note[size++] = *c;
    note[size] = 0;
    wrong_line = line;
    changed = 1;
}

// Whether this is RYGAN's own code, maybe from another version. Each one has a folder with its number.
static int is_rygan(void) {
    const char *at = name + sizeof CODES - 1;
    while (is_digit(*at) || *at == '.')
        at++;
    return begins(name, CODES) && *at == '/' && at > name + sizeof CODES - 1;
}

// The button at the bottom right, or an empty text if there is none.
static const char *button(void) {
    return is_rygan() ? " Build (F5) " : compiler_ending(name) ? " Run (F5) " : "";
}

// Compiles and runs the code by typing that in the terminal, like the Files app does it for programs.
static void run(void) {
    if (!*button()) {
        set_note(0, "F5 runs code. Give the file a name that ends with .ry or .c, like hello.ry.");
    } else if (is_rygan() && !begins(name, CODE)) {
        set_note(0, "This is from another version. The code of this one is in " CODE ".");
    } else if (!compiles) {
        set_note(0, "");
        compiles = 1;
        keyboard_type((char[]){ KEY_ESCAPE, 0 });  // whatever is in the line there
        keyboard_type(!is_rygan() ? "run " : begins(name, CODE "kernel/") ? "build" : "build all");
        keyboard_type(is_rygan() ? "" : name);
        keyboard_type("\n");
    }
}

void editor_key(char key) {
    HOLD(lock);
    if (!ready)
        return;
    const int selects = key & KEY_SHIFT;
    const size_t from = mark < cursor ? mark : cursor, to = mark < cursor ? cursor : mark, page = editor_page->rows - 3;
    const size_t left = last_char(cursor), right = cursor < length ? next_char(cursor, &(size_t){ 0 }) : cursor;
    size_t start, row = find_row(cursor, &start), column = find_column(start, cursor);
    int moves = 1;
    switch (key & 0x7f) {  // without KEY_SHIFT
    case KEY_LEFT:
        cursor = from != to && !selects ? from : left;
        break;
    case KEY_RIGHT:
        cursor = from != to && !selects ? to : right;
        break;
    case KEY_UP:
        if (row)
            cursor = find_place(row - 1, column);
        break;
    case KEY_DOWN:
        cursor = find_place(row + 1, column);
        break;
    case KEY_PAGE_UP:
        cursor = find_place(row > page ? row - page : 0, column);
        break;
    case KEY_PAGE_DOWN:
        cursor = find_place(row + page, column);
        break;
    case KEY_HOME:
        cursor = start;
        break;
    case KEY_END:
        cursor = find_place(row, -1);
        break;
    default:
        moves = 0;
    }
    follow = changed = 1;
    int after_break = ticks - last_key > 2 * TICKS_PER_SECOND;
    last_key = ticks;
    if (moves) {
        if (!selects)
            mark = cursor;
        return;
    }

    if (from != to && (key == KEY_COPY || key == KEY_CUT))
        clipboard_set(text + from, to - from);
    int edits_text = key == KEY_CUT || key == KEY_PASTE || key == '\b' || key == KEY_DELETE || key == '\n' || key == '\t'
        || key >= ' ';
    if ((edits_text || key == KEY_UNDO) && begins(name, OWN)) {  // nobody could save that, or open another file afterwards
        set_note(0, NOT_YOURS);
        return;
    }
    if (edits_text && (from != to || key == KEY_PASTE || after_break))
        remember();
    if (key == KEY_F5) {
        run();
    } else if (key == KEY_ALL) {
        mark = 0;
        cursor = length;
    } else if (key == KEY_UNDO) {
        undo();
    } else if (key == KEY_PASTE) {
        replace(from, to, clipboard, clipboard_length);
    } else if (key == '\t') {
        find_row(from, &start);
        replace(from, to, "    ", TAB - find_column(start, from) % TAB);
    } else if (key == '\n' || key >= ' ') {
        replace(from, to, &key, 1);
    } else if (from != to && (key == KEY_CUT || key == '\b' || key == KEY_DELETE)) {
        replace(from, to, "", 0);
    } else if (key == '\b' && cursor) {
        replace(left, cursor, "", 0);
    } else if (key == KEY_DELETE && cursor < length) {
        replace(cursor, right, "", 0);
    }
}

void editor_click(size_t column, size_t row, int selects) {
    static int is_below;  // 1 if the button went down below the text
    HOLD(lock);
    if (!selects)
        is_below = row >= editor_page->rows - 2;
    if (is_below) {
        const int is_button = row == editor_page->rows - 1 && column >= editor_page->columns - strlen(button());
        if (is_button && !selects)
            run();
        return;
    }
    cursor = find_place(first_row + row, column < GUTTER ? 0 : column - GUTTER);
    if (!selects)
        mark = cursor;
    changed = 1;
}

void editor_scroll(int rows) {
    HOLD(lock);
    size_t start, last = find_row(length, &start);
    int to = (int)first_row + rows;
    first_row = to < 0 ? 0 : (size_t)to > last ? last : (size_t)to;
    follow = 0;
    changed = 1;
}

static void write(size_t column, size_t row, const char *from, uint32_t ink) {
    for (char looks; *from && *from != '\n'; text_put(editor_page, column++, row, looks, ink))
        from += font_char(from, sizeof note, &looks);
}

void editor_show(void) {
    HOLD(lock);
    if (!changed)
        return;
    changed = 0;
    const size_t rows = editor_page->rows - 2, columns = editor_page->columns;
    size_t start, row = find_row(cursor, &start), column = find_column(start, cursor);
    if (follow && row < first_row)
        first_row = row;
    if (follow && row >= first_row + rows)
        first_row = row - rows + 1;
    editor_page->cursor = row >= first_row && row < first_row + rows;
    text_clear(editor_page);
    if (editor_page->cursor)  // before anything else, because a line with a mistake has another color behind the cursor
        text_move(editor_page, (row - first_row) * editor_page->columns + GUTTER + column);
    start = find_place(first_row, 0);
    const int is_code = compiler_ending(name) || ends_with(name, ".h");
    size_t line = 1, piece = 0;  // the piece of code that starts there hasn't been read yet
    uint32_t ink = GREY;         // of the one before it
    for (size_t i = 0; i < start; i++)
        line += text[i] == '\n';
    for (size_t i = 0; i < rows && start <= length; i++) {
        const size_t next = next_row(start);
        const uint32_t paper = line == wrong_line ? WRONG : BLACK;
        char number[GUTTER + 1] = "      ";
        if (!start || text[start - 1] == '\n')  // a long line has more rows, but only one number
            digits(number + GUTTER - 1, line, 10);
        editor_page->paper = paper;
        for (size_t at = 0; at < (line == wrong_line ? columns : GUTTER); at++)
            text_put(editor_page, at, i, at < GUTTER ? number[at] : ' ', DIM);
        for (size_t place = start, at = 0, after; place < next && place < length; place = after) {
            while (piece <= place)
                piece = is_code ? next_piece(piece, &ink) : length;
            size_t end = at;
            char looks;
            after = next_char(place, &end);
            font_char(text + place, length - place, &looks);
            if (looks == text[place] && looks < ' ')
                looks = ' ';
            const int selected = (place >= mark) != (place >= cursor);
            editor_page->paper = selected ? GREY : paper;
            for (; at < end; at++)
                if (text[place] != '\n' || selected)
                    text_put(editor_page, GUTTER + at, i, looks, selected ? BLACK : ink);
        }
        line += next <= length && text[next - 1] == '\n';
        start = next;
    }
    editor_page->paper = BLACK;
    write(0, rows, note, RED);
    write(0, rows + 1, problem ? problem : compiles ? "Compiling..." : edits != saved ? "Saving..." : "Everything is saved.",
          problem ? WHITE : DIM);
    editor_page->paper = DARK;  // like the buttons in the Files app
    write(columns - strlen(button()), rows + 1, button(), WHITE);
    editor_page->paper = BLACK;
}

void editor_save(void) {
    save_at = 0;
    while (edits != saved && !problem)
        job_sleep(1);
}

void editor_open(const char *file) {
    editor_save();
    HOLD(lock);
    follow = changed = 1;
    if (edits != saved)
        return;  // the page says why the old file can't be saved, and nothing of it gets lost
    memcpy(name, file, strlen(file) + 1);
    length = cursor = mark = before_length = before_cursor = 0;
    ready = 0;
    problem = NULL;
    wrong_line = *note = 0;
    seen = -1;
    opened++;
}

void editor_follow(const char *old, const char *new) {
    HOLD(lock);
    size_t old_length = strlen(old), new_length = strlen(new);
    old_length -= old_length && old[old_length - 1] == '/';
    new_length -= new_length && new[new_length - 1] == '/';
    if (old_length >= NAME_ROOM || memcmp(name, old, old_length) || (name[old_length] && name[old_length] != '/'))
        return;
    memmove(name + new_length, name + old_length, strlen(name + old_length) + 1);  // file_move() checked that it fits
    memcpy(name, new, new_length);
    seen = -1;
    opened++;
    changed = 1;
}

const char *editor_name(void) {
    return name;
}

void editor_done(void) {
    HOLD(lock);
    changed |= compiles;
    compiles = 0;
}

void editor_mistake(const char *file, size_t line, const char *what) {
    if (!editor_page || (!line && !compiles))  // the terminal says what's wrong, too, so without a line that's enough there
        return;
    if (line && !same(file, name)) {
        editor_open(file);
        while (!ready && !problem)
            job_sleep(1);
    }
    HOLD(lock);
    if (line && ready && same(file, name)) {
        size_t start = 0, end;
        for (size_t i = 1; i < line && start < length; start++)
            i += text[start] == '\n';
        for (end = start; end < length && text[end] != '\n';)
            end++;
        // The cursor goes behind the last piece of code in this line, because that's where something may be missing.
        cursor = start;
        uint32_t ink;
        for (size_t at = 0, next; at < end; at = next) {
            next = next_piece(at, &ink);
            if (at >= start && (uint8_t)text[at] > ' ' && ink != DIM)
                cursor = next < end ? next : end;
        }
        mark = cursor;
        const size_t rows = editor_page->rows - 2, row = find_row(cursor, &start);
        if (row < first_row || row >= first_row + rows)
            first_row = row > rows / 2 ? row - rows / 2 : 0;  // so that you see what's around it, too
        set_note(line, what);
    } else {
        set_note(0, what);
    }
    desktop_edit();
}

// Reads and writes the file, while everything else goes on. The terminal may change the file too.
static void work(void) {
    static char copy[ROOM];
    char file[NAME_ROOM];
    uint64_t version, last;  // which of the text's own changes this is, and which of the opened files
    size_t size;
    for (;; job_sleep(TICKS_PER_SECOND / 10)) {
        int saves = edits != saved && ticks >= save_at;
        if (!saves && (edits != saved || seen == file_changes))
            continue;
        {
            HOLD(lock);
            memcpy(file, name, sizeof file);
            version = edits;
            last = opened;
            size = length;
            if (saves)
                memcpy(copy, text, size);
            else
                seen = file_changes;
        }
        if (saves) {
            if (size && copy[size - 1] != '\n')
                copy[size++] = '\n';  // or the terminal's next line would end up right behind the last word
            const char *why_not = file_save(file, copy, size);
            HOLD(lock);
            problem = why_not;
            save_at = ticks + TICKS_PER_SECOND;  // for what came in meanwhile, or the next try if there was a problem
            if (!problem) {
                saved = version;
                seen++;
            }
            changed = 1;
        } else {
            const char *why_not = file_load(file, copy, ROOM, &size);
            for (size_t i = 0; !why_not && i < size; i++)
                if (!copy[i])
                    why_not = "This isn't a text file, so the editor can't show it.\n";
            HOLD(lock);
            if (edits != version || opened != last)
                continue;
            problem = why_not;
            if (!problem) {
                if ((!ready && !opened) || cursor > size)
                    cursor = mark = size;
                mark = mark > size ? size : mark;
                if (size != length || memcmp(text, copy, size))
                    wrong_line = *note = 0;
                memcpy(text, copy, size);
                length = size;
                if (!ready)
                    remember();
            }
            ready = !problem;
            changed = 1;
        }
    }
}

void editor_start(void) {
    job_start(work, NULL);
}
