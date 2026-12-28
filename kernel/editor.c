// The editor: shows a text file, lets you change it and saves it by itself. It starts with your notes, in the file "notes".
// It also keeps the clipboard: the text that was copied last.
// shortcut: only one file at a time, open more windows when that's not enough
#include "kernel.h"

#define ROOM (64 << 10)  // the biggest file that fits, in bytes
#define DIM  0x777777
#define GUTTER 6         // how many columns at the left are for the line numbers, because compilers talk about those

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

void clipboard_set(const char *from, size_t size) {
    clipboard_length = size < ROOM ? size : ROOM;
    memcpy(clipboard, from, clipboard_length);
}

// Finds where the next row starts, or a place past the end if there is none. A row ends with a line break or the last word
// that fits. It's one character shorter than there is room for, so that the cursor always fits, too.
static size_t next_row(size_t start) {
    size_t word = 0;
    for (size_t i = start; i < length; i++) {
        if (text[i] == '\n')
            return i + 1;
        if (text[i] == ' ')
            word = i + 1;
        if (i - start == editor_page->columns - GUTTER - 1)
            return word ? word : i;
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
    size_t start = 0, next;
    while ((next = next_row(start)) <= length && row--)
        start = next;
    return start + column < next ? start + column : next - 1;
}

// Puts this in place of a part of the text, and the cursor behind it.
static void replace(size_t from, size_t to, const char *with, size_t size) {
    size_t kept = length - (to - from), room = kept < ROOM - 1 ? ROOM - 1 - kept : 0;  // a last line break may need a place
    size = size < room ? size : room;
    memmove(text + from + size, text + to, length - to);
    memcpy(text + from, with, size);
    length = kept + size;
    cursor = mark = from + size;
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

void editor_key(char key) {
    HOLD(lock);
    if (!ready)
        return;
    const int selects = key & KEY_SHIFT;
    const size_t from = mark < cursor ? mark : cursor, to = mark < cursor ? cursor : mark, page = editor_page->rows - 3;
    size_t start, row = find_row(cursor, &start);
    int moves = 1;
    switch (key & 0x7f) {  // without KEY_SHIFT
    case KEY_LEFT:
        cursor = from != to && !selects ? from : cursor - (cursor > 0);
        break;
    case KEY_RIGHT:
        cursor = from != to && !selects ? to : cursor + (cursor < length);
        break;
    case KEY_UP:
        if (row)
            cursor = find_place(row - 1, cursor - start);
        break;
    case KEY_DOWN:
        cursor = find_place(row + 1, cursor - start);
        break;
    case KEY_PAGE_UP:
        cursor = find_place(row > page ? row - page : 0, cursor - start);
        break;
    case KEY_PAGE_DOWN:
        cursor = find_place(row + page, cursor - start);
        break;
    case KEY_HOME:
        cursor = start;
        break;
    case KEY_END:
        cursor = next_row(start) - 1;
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
    int edits_text = key == KEY_CUT || key == KEY_PASTE || key == '\b' || key == KEY_DELETE || key == '\n' || key >= ' ';
    if (edits_text && (from != to || key == KEY_PASTE || after_break))
        remember();
    if (key == KEY_ALL) {
        mark = 0;
        cursor = length;
    } else if (key == KEY_UNDO) {
        undo();
    } else if (key == KEY_PASTE) {
        replace(from, to, clipboard, clipboard_length);
    } else if (key == '\n' || key >= ' ') {
        replace(from, to, &key, 1);
    } else if (from != to && (key == KEY_CUT || key == '\b' || key == KEY_DELETE)) {
        replace(from, to, "", 0);
    } else if (key == '\b' && cursor) {
        replace(cursor - 1, cursor, "", 0);
    } else if (key == KEY_DELETE && cursor < length) {
        replace(cursor, cursor + 1, "", 0);
    }
}

void editor_click(size_t column, size_t row, int selects) {
    HOLD(lock);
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

void editor_show(void) {
    HOLD(lock);
    if (!changed)
        return;
    changed = 0;
    size_t start, row = find_row(cursor, &start), column = cursor - start, rows = editor_page->rows - 2;
    if (follow && row < first_row)
        first_row = row;
    if (follow && row >= first_row + rows)
        first_row = row - rows + 1;
    editor_page->cursor = row >= first_row && row < first_row + rows;
    text_clear(editor_page);
    start = find_place(first_row, 0);
    size_t line = 1;
    for (size_t i = 0; i < start; i++)
        line += text[i] == '\n';
    for (size_t i = 0; i < rows && start <= length; i++) {
        size_t next = next_row(start);
        char number[GUTTER + 1] = "      ";
        editor_page->paper = BLACK;
        if (!start || text[start - 1] == '\n')  // a long line has more rows, but only one number
            digits(number + GUTTER - 1, line++, 10);
        for (size_t column = 0; column < GUTTER; column++)
            text_put(editor_page, column, i, number[column], DIM);
        for (size_t place = start; place < next && place < length; place++) {
            int selected = (place >= mark) != (place >= cursor);
            editor_page->paper = selected ? GREY : BLACK;
            if (text[place] != '\n' || selected)
                text_put(editor_page, GUTTER + place - start, i, text[place] >= 0 && text[place] < ' ' ? ' ' : text[place],
                         selected ? BLACK : GREY);
        }
        start = next;
    }
    editor_page->paper = BLACK;
    const char *status = problem ? problem : edits != saved ? "Saving...\n" : "Everything is saved.\n";
    for (size_t i = 0; status[i] != '\n'; i++)
        text_put(editor_page, i, editor_page->rows - 1, status[i], problem ? WHITE : DIM);
    if (editor_page->cursor)
        text_move(editor_page, (row - first_row) * editor_page->columns + GUTTER + column);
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
