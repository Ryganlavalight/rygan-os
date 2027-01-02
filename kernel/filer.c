// The Files app: shows what's in a folder, and lets you open, make, rename, copy, move and delete things with the mouse. It also
// shows the trash and the older versions of a file, and gets things back from there.
#include "kernel.h"

#define LIST 3           // the first row of the list. Above it are the folder's name and the buttons

struct text *filer_page;

enum { NOTHING, NEW_FOLDER, NEW_FILE, RENAME, COPY, CUT, PASTE, DELETE, CHOOSE, CANCEL, TRASH, OLDER, BACKUP, RESTORE, EMPTY,
       LEAVE };
static const struct button {
    const char *name;
    int what;
} usual[] = {
    { "New folder", NEW_FOLDER }, { "New file", NEW_FILE }, { "Rename", RENAME }, { "Copy", COPY }, { "Cut", CUT },
    { "Paste", PASTE }, { "Delete", DELETE }, { 0 }
}, for_choice[] = { { "Choose", CHOOSE }, { "Cancel", CANCEL }, { 0 } },
  for_trash[] = { { "Get it back", RESTORE }, { "Delete for good", DELETE }, { "Empty the trash", EMPTY }, { "Leave", LEAVE }, { 0 } },
  for_older[] = { { "Get it back", RESTORE }, { "Leave", LEAVE }, { 0 } },
  more[] = { { "Trash", TRASH }, { "Older versions", OLDER }, { "Save everything on your PC", BACKUP }, { 0 } }, none[] = { { 0 } };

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

static int shows;                    // TRASH, OLDER for the older versions of the file `old`, or NOTHING for a folder
static char old[NAME_ROOM];
static uint64_t picked;              // the time of the item there that the buttons are about, or 0

// Those in the first row under the folder's name, or in the second one.
static const struct button *buttons(size_t row) {
    return row == 2 ? shows || asker >= 0 ? none : more
        : shows == TRASH ? for_trash : shows == OLDER ? for_older : asker < 0 ? usual : for_choice;
}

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

static int is_chosen(const struct item *item) {
    return shows ? item->when == picked : same(item->name, chosen);
}

static void choose(const struct item *item) {
    if (shows)
        picked = item->when;
    else
        set(chosen, item->name);
}

static size_t find_chosen(void) {
    size_t i = 0;
    while (i < count && !is_chosen(&items[i]))
        i++;
    return i;
}

static void read_folder(void) {
    size_t above = *folder != 0 && !shows;
    seen = file_changes;
    count = shows == TRASH ? trash_list(items) : shows == OLDER ? older_list(old, items) : above + folder_list(folder, items + above);
    if (above)
        items[0] = (struct item){ .name = ".." };
    if (find_chosen() == count && shows)
        picked = 0;
    else if (find_chosen() == count)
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

static void show_kept(int what) {
    shows = what;
    picked = 0;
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
    char name[NAME_ROOM], before[NAME_ROOM];
    int what = asks, opens = FILER_STAYS;
    asks = NOTHING;
    message = NULL;
    editor_save();  // it may be about the file in there
    if (shows) {  // the question was whether something should go for good
        if (what == EMPTY || picked)
            message = trash_delete(what == EMPTY ? 0 : picked);
    } else if (what == DELETE) {
        if (whole_name(name, chosen))
            message = file_trash(name, 1);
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
            else if (what == RENAME && whole_name(before, chosen) && !same(before, name))
                move(before, name, 0);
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

// Brings back what someone has picked, and shows where it is now.
static void restore(void) {
    const int from = shows;
    const struct item item = items[find_chosen()];
    editor_save();
    message = from == TRASH ? trash_restore(picked) : older_restore(old, picked);
    if (!message) {
        size_t start = strlen(item.name);
        while (start && (item.name[start - 1] != '/' || !item.name[start]))
            start--;
        shows = NOTHING;
        set(folder, item.name);
        folder[start] = 0;
        set(chosen, item.name + start);
        message = from == TRASH ? "It's back.\n" : "It's back. What was in there until now is an older version.\n";
    }
    read_folder();
}

static int press(int what) {
    *typed = 0;
    message = "";
    if (what == CANCEL)
        return give(NULL);
    if (what == TRASH || what == LEAVE) {
        show_kept(what == TRASH ? TRASH : NOTHING);
        return FILER_STAYS;
    }
    if (what == BACKUP) {
        keyboard_type("pc\n");
        return FILER_TERMINAL;
    }
    if (shows) {
        if (what == EMPTY ? !count : !picked)
            message = what == EMPTY ? "The trash is empty already.\n" : "Click on one of them first.\n";
        else if (what == RESTORE)
            restore();
        else
            asks = what;
        return FILER_STAYS;
    }
    if (what == PASTE) {
        paste();
    } else if (what == NEW_FOLDER || what == NEW_FILE) {
        asks = what;
    } else if (!*chosen || same(chosen, "..")) {
        message = "Click on a file or a folder first.\n";
    } else if (what == CHOOSE) {
        return open_chosen();
    } else if (what == OLDER) {
        if (ends_with(chosen, "/"))
            message = "Only files have older versions. Click on one.\n";
        else if (whole_name(old, chosen))
            show_kept(OLDER);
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
    if (row == 1 || row == 2)
        for (const struct button *b = buttons(row); b->name; column -= strlen(b++->name) + 3)
            if (column < strlen(b->name) + 2)  // left of the button, it's a huge number
                return press(b->what);
    if (row < LIST || row >= filer_page->rows - 2)
        return FILER_STAYS;
    size_t place = first + row - LIST;
    if (place >= count) {
        *chosen = 0;
        picked = 0;
    } else if (is_chosen(&items[place]) && !shows) {
        return open_chosen();
    } else {
        choose(&items[place]);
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
        else if (key >= ' ' && key != '/' && asks != DELETE && asks != EMPTY && length < NAME_ROOM - 1) {
            typed[length] = key == ' ' ? '-' : key;  // the terminal takes a space for the end of a name
            typed[length + 1] = 0;
        }
        return FILER_STAYS;
    }
    size_t place = find_chosen(), rows = filer_page->rows - LIST - 2;
    message = "";
    if (key == '\n' && !shows)
        return open_chosen();
    if (shows && (key == '\n' || key == '\b' || key == KEY_ESCAPE))
        return press(key == '\n' ? RESTORE : LEAVE);
    if (key == '\b')
        go_up();
    if (asker >= 0 && key == KEY_ESCAPE)
        return give(NULL);
    if (asker >= 0 && key != KEY_UP && key != KEY_DOWN)
        return FILER_STAYS;
    if (key == KEY_DELETE && shows != OLDER)
        press(DELETE);
    if (shows && key != KEY_UP && key != KEY_DOWN)
        return FILER_STAYS;
    if (key == KEY_COPY || key == KEY_CUT)
        press(key == KEY_COPY ? COPY : CUT);
    if (key == KEY_PASTE)
        press(PASTE);
    if ((key == KEY_UP || key == KEY_DOWN) && count) {
        place = place == count ? 0 : key == KEY_UP ? place - (place > 0) : place + (place + 1 < count);
        choose(&items[place]);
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
    put(put(0, 0, shows == TRASH ? "Trash" : shows ? "Older versions of " : "Folder: ", DIM), 0,
        shows == TRASH ? "" : shows ? old : *folder ? folder : "all files", WHITE);
    filer_page->paper = DARK;
    for (size_t row = 1, column = 0; row <= 2; row++, column = 0)
        for (const struct button *b = buttons(row); b->name; b++)
            column = put(put(put(column, row, " ", WHITE), row, b->name, WHITE), row, " ", WHITE) + 1;
    const size_t rows = filer_page->rows - LIST - 2, end = filer_page->columns;
    for (size_t row = 0; row < rows && first + row < count; row++) {
        const struct item *item = &items[first + row];
        int is_marked = is_chosen(item), is_folder = ends_with(item->name, "/") || same(item->name, "..");
        uint32_t ink = is_marked ? BLACK : is_folder ? WHITE : GREY;
        filer_page->paper = is_marked ? GREY : BLACK;
        for (size_t column = 0; is_marked && column < end; column++)
            text_put(filer_page, column, LIST + row, ' ', ink);
        char day[CLOCK_DAY + 1] = " ";
        if (shows)
            clock_say(day + 1, item->when);
        put(shows == OLDER ? put(1, LIST + row, "Until", ink) : 1, LIST + row,
            shows == OLDER ? day : same(item->name, "..") ? ".. (go back)" : item->name, ink);
        if (shows == TRASH) {
            put(end - 1 - strlen(day), LIST + row, day, ink);
        } else if (!is_folder) {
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
    if (asks && shows) {
        put(0, last - 1, asks == EMPTY ? "Delete everything in the trash for good? Esc keeps it." : "Delete this for good? Esc keeps it.",
            WHITE);
        put(0, last, "Click here or press Enter to delete it.", WHITE);
    } else if (asks == DELETE) {
        put(0, last - 1, ends_with(chosen, "/") ? "Put this folder and everything in it into the trash? Esc keeps it."
            : "Put this file into the trash? Esc keeps it.", WHITE);
        put(0, last, "Click here or press Enter to delete it.", WHITE);
    } else if (asks) {
        const char *question = asks == NEW_FOLDER ? "Name of the new folder: "
            : asks == NEW_FILE ? "Name of the new file: " : "New name: ";
        put(0, last - 1, "Type a name, then press Enter or click on it. Esc stops.", DIM);
        put(put(put(0, last, question, WHITE), last, typed, WHITE), last, "_", WHITE);
    } else if (problem || *message) {
        put(0, last, problem ? problem : message, WHITE);
    } else if (shows) {
        put(0, last, !count ? shows == TRASH ? "The trash is empty." : "There are none yet." : "Click on one of them, and then on a button.", DIM);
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
    if (shows)
        show_kept(NOTHING);
    changed = 1;
    if (before >= 0 && before != FOR_SETTINGS && before != program)  // only one can wait for a file at a time
        tell(before, NULL);
}

const char *filer_title(void) {
    return asker == FOR_SETTINGS ? "Choose a picture" : asker >= 0 ? "Choose a file" : "Files";
}
