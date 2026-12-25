// Notes: a page of text that saves itself, in the file "notes".
// shortcut: only one page, let people pick a file when that's not enough
#include "kernel.h"

#define ROOM (64 << 10)  // the biggest file that fits, in bytes
#define DIM  0x777777

struct text *notes_page;
static char lock;                        // whoever works with these has it, because saving is a job of its own:
static char text[ROOM];
static size_t length, cursor;
static size_t first_row;                 // the one at the top of the window
static int ready;                        // 0 as long as RYGAN doesn't know what's in the file, so it mustn't change it
static int changed;                      // 1 if the window has to show something new
static volatile uint64_t edits, saved;   // how many changes there were, and how many of them are on the disk
static volatile uint64_t save_at;        // when to save, in ticks
static const char *volatile problem;     // why the notes can't be read or saved, or NULL

// Finds where the next row starts, or a place past the end if there is none. A row ends with a line break or the last word
// that fits. It's one character shorter than the page is wide, so that there is always room for the cursor.
static size_t next_row(size_t start) {
    size_t word = 0;
    for (size_t i = start; i < length; i++) {
        if (text[i] == '\n')
            return i + 1;
        if (text[i] == ' ')
            word = i + 1;
        if (i - start == notes_page->columns - 1)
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

void notes_key(char key) {
    HOLD(lock);
    if (!ready)
        return;
    size_t start, row = find_row(cursor, &start), old_length = length;
    switch (key) {
    case KEY_LEFT:
        cursor -= cursor > 0;
        break;
    case KEY_RIGHT:
        cursor += cursor < length;
        break;
    case KEY_UP:
        if (row)
            cursor = find_place(row - 1, cursor - start);
        break;
    case KEY_DOWN:
        cursor = find_place(row + 1, cursor - start);
        break;
    case '\b':
        if (!cursor)
            break;
        cursor--;
        length--;
        for (size_t i = cursor; i < length; i++)
            text[i] = text[i + 1];
        break;
    default:
        if (length >= ROOM - 1)
            break;
        for (size_t i = length++; i > cursor; i--)
            text[i] = text[i - 1];
        text[cursor++] = key;
    }
    if (length != old_length && edits++ == saved)
        save_at = ticks + TICKS_PER_SECOND;  // so no more than this second gets lost if the power goes out
    changed = 1;
}

void notes_click(size_t column, size_t row) {
    HOLD(lock);
    cursor = find_place(first_row + row, column);
    changed = 1;
}

void notes_show(void) {
    HOLD(lock);
    if (!changed)
        return;
    changed = 0;
    size_t start, row = find_row(cursor, &start), column = cursor - start, rows = notes_page->rows - 2;
    if (row < first_row)
        first_row = row;
    if (row >= first_row + rows)
        first_row = row - rows + 1;
    text_clear(notes_page);
    start = find_place(first_row, 0);
    for (size_t i = 0; i < rows && start <= length; i++) {
        size_t next = next_row(start);
        for (size_t place = start; place < next && place < length; place++)
            if (text[place] != '\n')
                text_put(notes_page, place - start, i, text[place], GREY);
        start = next;
    }
    const char *status = problem ? problem : edits != saved ? "Saving...\n" : "Everything is saved.\n";
    for (size_t i = 0; status[i] != '\n'; i++)
        text_put(notes_page, i, notes_page->rows - 1, status[i], problem ? WHITE : DIM);
    text_move(notes_page, (row - first_row) * notes_page->columns + column);
}

void notes_save(void) {
    save_at = 0;
    while (edits != saved && !problem)
        job_sleep(1);
}

// Reads and writes the file, while everything else goes on. The terminal may change the file too.
static void work(void) {
    static char copy[ROOM];
    uint64_t seen = -1, version;  // which change of the files the notes are from, and which one of their own
    size_t size;
    for (;; job_sleep(TICKS_PER_SECOND / 10)) {
        if (edits != saved && ticks >= save_at) {
            {
                HOLD(lock);
                version = edits;
                size = length;
                memcpy(copy, text, size);
            }
            if (size && copy[size - 1] != '\n')
                copy[size++] = '\n';  // or the terminal's next line would end up right behind the last word
            problem = file_save("notes", copy, size);
            save_at = ticks + TICKS_PER_SECOND;  // for what came in meanwhile, or the next try if there was a problem
            if (!problem) {
                saved = version;
                seen++;
            }
            changed = 1;
        } else if (edits == saved && seen != file_changes) {
            seen = file_changes;
            const char *why_not = file_load("notes", copy, ROOM, &size);
            HOLD(lock);
            if (edits != saved)
                continue;
            problem = why_not;
            if (!problem) {
                if (!ready || cursor > size)
                    cursor = size;
                memcpy(text, copy, size);
                length = size;
            }
            ready = !problem;
            changed = 1;
        }
    }
}

void notes_start(void) {
    job_start(work);
}
