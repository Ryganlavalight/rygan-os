// The Files app: shows what's in a folder, and lets you open, make, rename, copy, move and delete things with the mouse.
#include "kernel.h"

#define LIST 3           // the first row of the list. Above it are the folder's name and the buttons

struct text *filer_page;

enum { NOTHING, NEW_FOLDER, NEW_FILE, RENAME, COPY, CUT, PASTE, DELETE, CHOOSE, CANCEL };
static const struct button {
    const char *name;
    int what;
} usual[] = {
    { "New folder", NEW_FOLDER }, { "New file", NEW_FILE }, { "Rename", RENAME }, { "Copy", COPY }, { "Cut", CUT },
    { "Paste", PASTE }, { "Delete", DELETE }, { 0 }
}, for_choice[] = { { "Choose", CHOOSE }, { "Cancel", CANCEL }, { 0 } };

static char folder[NAME_ROOM];       // with a / at the end, or empty for the outermost one
static struct item items[FILES + 1];
static size_t count, first;          // how many there are, and which one is at the top of the list
static char chosen[NAME_ROOM];       // the name of the item that the buttons are about, or nothing
static char taken[NAME_ROOM];        // what was copied or cut, with all its folders
static int cut;
static int asks;                     // what the question at the bottom is about
static char typed[NAME_ROOM];        // the answer so far
static const char *message = "";     // what went wrong
static uint64_t seen = -1;           // which change of the files the list is from
static volatile int changed;
static volatile int asker = -1;      // the program that waits for a file, or -1

static const struct button *buttons(void) { return asker < 0 ? usual : for_choice; }

static void set(char to[NAME_ROOM], const char *from) {
    memcpy(to, from, strlen(from) + 1);
}

// Adds the name to the folder. Returns 0 if that's too long.
static int whole_name(char to[NAME_ROOM], const char *name) {
    size_t start = strlen(folder);
    if (start + strlen(name) >= NAME_ROOM)
        return 0;
    memcpy(to, folder, start);
    set(to + start, name);
    return 1;
}

static size_t find_chosen(void) {
    size_t i = 0;
    while (i < count && !same(items[i].name, chosen))
        i++;
    return i;
}

static void read_folder(void) {
    size_t above = *folder != 0;
    seen = file_changes;
    count = above + folder_list(folder, items + above);
    if (above)
        items[0] = (struct item){ .name = ".." };
    if (find_chosen() == count)
        *chosen = 0;
    if (first >= count)
        first = 0;
    changed = 1;
}

static void enter(const char *name) {
    set(folder, name);
    *chosen = 0;
    first = 0;
    read_folder();
}

static void go_up(void) {
    size_t length = strlen(folder);
    length -= length > 0;  // the / at the end
    while (length && folder[length - 1] != '/')
        length--;
    char outer[NAME_ROOM] = "";
    memcpy(outer, folder, length);
    enter(outer);
}

// Tells the program which file someone has chosen, or NULL if it's none.
static void tell(int program, const char *name) {
    (program_is_browser(program) ? browser_gets_file : friends_get_file)(program, name);
}

// The same, and then that one comes to the front again.
static int give(const char *name) {
    const int program = asker;
    asker = -1;
    message = "";
    if (program == FOR_SETTINGS)
        settings_get_file(name);
    else
        tell(program, name);
    return FILER_PROGRAM + program;
}

static int open_chosen(void) {
    char name[NAME_ROOM];
    if (same(chosen, "..")) {
        go_up();
    } else if (*chosen && whole_name(name, chosen)) {
        if (ends_with(name, "/")) {
            enter(name);
        } else if (asker >= 0) {
            return give(name);
        } else if (ends_with(name, PROGRAM_ENDING)) {
            name[strlen(name) - strlen(PROGRAM_ENDING)] = 0;
            keyboard_type("run ");
            keyboard_type(name);
            keyboard_type("\n");
            return FILER_TERMINAL;
        } else {
            const int opens = program_open(name);
            if (opens)
                return opens > 0 ? FILER_STAYS : FILER_TERMINAL;
            editor_open(name);
            return FILER_EDITOR;
        }
    }
    return FILER_STAYS;
}

// Moves or copies something, and tells the editor if it was moved.
static void move(const char *from, const char *to, int keep) {
    message = file_move(from, to, keep);
    if (!message && !keep)
        editor_follow(from, to);
}

// Does what the question was about.
static int answer(void) {
    char name[NAME_ROOM], old[NAME_ROOM];
    int what = asks, opens = FILER_STAYS;
    asks = NOTHING;
    message = NULL;
    editor_save();  // it may be about the file in there
    if (what == DELETE) {
        if (whole_name(name, chosen))
            message = file_delete(name, 1);
    } else if (*typed) {
        // The names of programs keep their ending, and folders their /.
        const char *ending = what == NEW_FOLDER || (what == RENAME && ends_with(chosen, "/")) ? "/"
            : what == RENAME && ends_with(chosen, PROGRAM_ENDING) ? PROGRAM_ENDING : "";
        if (strlen(folder) + strlen(typed) + strlen(ending) >= NAME_ROOM) {
            message = "That name is too long.\n";
        } else {
            set(typed + strlen(typed), ending);
            whole_name(name, typed);
            if (what == NEW_FOLDER)
                message = folder_add(name);
            else if (what == RENAME && whole_name(old, chosen) && !same(old, name))
                move(old, name, 0);
            else if (what == NEW_FILE && !(message = file_new(name))) {
                editor_open(name);
                opens = FILER_EDITOR;
            }
            if (!message)
                set(chosen, typed);
        }
    }
    message = message ? message : "";
    read_folder();
    return opens;
}

static void paste(void) {
    size_t start = strlen(taken);
    while (start && (taken[start - 1] != '/' || !taken[start]))
        start--;
    char name[NAME_ROOM];
    editor_save();
    if (!*taken)
        message = "Copy or cut something first.\n";
    else if (!whole_name(name, taken + start))
        message = "That name is too long.\n";
    else
        move(taken, name, !cut);
    if (!message) {
        set(chosen, taken + start);
        if (cut)
            *taken = 0;
    }
    message = message ? message : "";
    read_folder();
}

static int press(int what) {
    *typed = 0;
    message = "";
    if (what == CANCEL)
        return give(NULL);
    if (what == PASTE) {
        paste();
    } else if (what == NEW_FOLDER || what == NEW_FILE) {
        asks = what;
    } else if (!*chosen || same(chosen, "..")) {
        message = "Click on a file or a folder first.\n";
    } else if (what == CHOOSE) {
        return open_chosen();
    } else if (what == COPY || what == CUT) {
        cut = what == CUT;
        whole_name(taken, chosen);
        message = "Now open the folder where it should go, and click on Paste.\n";
    } else {
        asks = what;
        if (what == RENAME) {
            set(typed, chosen);
            if (ends_with(typed, "/"))
                typed[strlen(typed) - 1] = 0;
            if (ends_with(typed, PROGRAM_ENDING))
                typed[strlen(typed) - strlen(PROGRAM_ENDING)] = 0;
        }
    }
    return FILER_STAYS;
}

int filer_click(size_t column, size_t row) {
    changed = 1;
    if (asks && row == filer_page->rows - 1)
        return answer();
    asks = NOTHING;
    message = "";
    if (row == 1)
        for (const struct button *b = buttons(); b->name; column -= strlen(b++->name) + 3)
            if (column < strlen(b->name) + 2)  // left of the button, it's a huge number
                return press(b->what);
    if (row < LIST || row >= filer_page->rows - 2)
        return FILER_STAYS;
    size_t place = first + row - LIST;
    if (place >= count) {
        *chosen = 0;
    } else if (same(items[place].name, chosen)) {
        return open_chosen();
    } else {
        set(chosen, items[place].name);
    }
    return FILER_STAYS;
}

int filer_key(char key) {
    changed = 1;
    if (asks) {
        size_t length = strlen(typed);
        if (key == '\n')
            return answer();
        if (key == KEY_ESCAPE)
            asks = NOTHING;
        else if (key == '\b' && length)
            typed[length - 1] = 0;
        else if (key >= ' ' && key != '/' && asks != DELETE && length < NAME_ROOM - 1) {
            typed[length] = key == ' ' ? '-' : key;  // the terminal takes a space for the end of a name
            typed[length + 1] = 0;
        }
        return FILER_STAYS;
    }
    size_t place = find_chosen(), rows = filer_page->rows - LIST - 2;
    message = "";
    if (key == '\n')
        return open_chosen();
    if (key == '\b')
        go_up();
    if (asker >= 0 && key == KEY_ESCAPE)
        return give(NULL);
    if (asker >= 0 && key != KEY_UP && key != KEY_DOWN)
        return FILER_STAYS;
    if (key == KEY_DELETE)
        press(DELETE);
    if (key == KEY_COPY || key == KEY_CUT)
        press(key == KEY_COPY ? COPY : CUT);
    if (key == KEY_PASTE)
        press(PASTE);
    if ((key == KEY_UP || key == KEY_DOWN) && count) {
        place = place == count ? 0 : key == KEY_UP ? place - (place > 0) : place + (place + 1 < count);
        set(chosen, items[place].name);
        first = place < first ? place : place >= first + rows ? place - rows + 1 : first;
    }
    return FILER_STAYS;
}

void filer_scroll(int rows) {
    int to = (int)first + rows, last = (int)count - (int)(filer_page->rows - LIST - 2);
    first = to < 0 || last < 0 ? 0 : to > last ? (size_t)last : (size_t)to;
    changed = 1;
}

// Writes at this place and returns the column after it. The text ends at a line break, too.
static size_t put(size_t column, size_t row, const char *text, uint32_t ink) {
    for (char looks; *text && *text != '\n'; text_put(filer_page, column++, row, looks, ink))
        text += font_char(text, NAME_ROOM, &looks);
    return column;
}

void filer_show(void) {
    if (seen != file_changes && !files_are_busy())  // otherwise everything on the screen would have to wait
        read_folder();
    if (!changed)
        return;
    changed = 0;
    text_clear(filer_page);
    put(put(0, 0, "Folder: ", DIM), 0, *folder ? folder : "all files", WHITE);
    filer_page->paper = DARK;
    size_t column = 0;
    for (const struct button *b = buttons(); b->name; b++)
        column = put(put(put(column, 1, " ", WHITE), 1, b->name, WHITE), 1, " ", WHITE) + 1;
    const size_t rows = filer_page->rows - LIST - 2, end = filer_page->columns;
    for (size_t row = 0; row < rows && first + row < count; row++) {
        const struct item *item = &items[first + row];
        int is_chosen = same(item->name, chosen), is_folder = ends_with(item->name, "/") || same(item->name, "..");
        uint32_t ink = is_chosen ? BLACK : is_folder ? WHITE : GREY;
        filer_page->paper = is_chosen ? GREY : BLACK;
        for (size_t column = 0; is_chosen && column < end; column++)
            text_put(filer_page, column, LIST + row, ' ', ink);
        put(1, LIST + row, same(item->name, "..") ? ".. (go back)" : item->name, ink);
        if (!is_folder) {
            char size[21] = { 0 };
            const char *unit = item->size < 1000 ? " bytes" : " KB   ";
            char *start = digits(size + 20, item->size < 1000 ? item->size : (item->size + 1023) / 1024, 10);
            put(end - 14, LIST + row, "              ", ink);  // in case the name is that long
            put(put(end - 7 - strlen(start), LIST + row, start, ink), LIST + row, unit, ink);
        }
    }
    filer_page->paper = BLACK;

    const size_t last = filer_page->rows - 1;
    const char *problem = files_problem();
    if (asks == DELETE) {
        put(0, last - 1, ends_with(chosen, "/") ? "Delete this folder and everything in it? Esc keeps it."
            : "Delete this file? Esc keeps it.", WHITE);
        put(0, last, "Click here or press Enter to delete it.", WHITE);
    } else if (asks) {
        const char *question = asks == NEW_FOLDER ? "Name of the new folder: "
            : asks == NEW_FILE ? "Name of the new file: " : "New name: ";
        put(0, last - 1, "Type a name, then press Enter or click on it. Esc stops.", DIM);
        put(put(put(0, last, question, WHITE), last, typed, WHITE), last, "_", WHITE);
    } else if (problem || *message) {
        put(0, last, problem ? problem : message, WHITE);
    } else if (asker >= 0) {
        put(0, last - 1, asker == FOR_SETTINGS ? "It can be a JPEG, PNG, GIF or WebP picture. Esc stops."
            : "Only the file that you choose gets sent. Esc stops.", DIM);
        put(0, last, !*chosen ? "Click on a file." : ends_with(chosen, "/") || same(chosen, "..") ? "Click on it again to open it."
            : "Click on it again to choose it.", DIM);
    } else {
        put(0, last, *chosen ? "Click on it again to open it." : "Click on a file or a folder.", DIM);
    }
}

void filer_ask(int program) {
    const int before = asker;
    asks = NOTHING;
    message = "";
    asker = program;
    changed = 1;
    if (before >= 0 && before != FOR_SETTINGS && before != program)  // only one can wait for a file at a time
        tell(before, NULL);
}

const char *filer_title(void) {
    return asker == FOR_SETTINGS ? "Choose a picture" : asker >= 0 ? "Choose a file" : "Files";
}
