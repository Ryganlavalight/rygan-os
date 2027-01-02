// Lets you type a line in the terminal. The up arrow brings back old ones. While you type, RYGAN shows in grey what probably
// comes next, and Tab takes that. If there are several words that would fit, Tab lists them.
#include "kernel.h"

#define REMEMBERED   50           // how many lines the up arrow can bring back
#define HISTORY_FILE SETTINGS "history"  // they are in this file, too
#define PROMPT       "> "

static char line[LINE_SIZE], history[REMEMBERED][LINE_SIZE];
static int entered;               // how many lines have gone into the history
static int length, cursor;        // how long the line is, and where in it you are
static char guess[LINE_SIZE];     // what probably comes after the line, or nothing
static int shown, shown_cursor;   // how much of the two is on the screen, and where the cursor is in there

static char typed[LINE_SIZE];     // the start of the word that Tab would finish, without the folders in it
static char common[NAME_ROOM];    // how all words start that would fit there
static int found, lists;          // how many there are, and whether to print them

static char next_key(void) {
    char key;
    while (!(key = keyboard_read(FOR_TERMINAL)))
        job_sleep(1);
    return key;
}

static void insert(const char *text, size_t size) {
    for (size_t i = 0; i < size && length < LINE_SIZE - 1; i++) {
        memmove(line + cursor + 1, line + cursor, length++ - cursor);
        line[cursor++] = text[i];
    }
}

static void take_out(int at) {
    memmove(line + at, line + at + 1, --length - at);
}

// Shows the line again, with the guess behind it, and spaces over what is left of a longer one.
static void show(void) {
    const uint32_t ink = terminal->ink;
    const int all = length + strlen(guess), end = all > shown ? all : shown;
    text_move(terminal, -shown_cursor);
    for (int i = 0; i < end; i++) {
        terminal->ink = i < length ? ink : DIM;
        text_char(terminal, i < length ? line[i] : i < all ? guess[i - length] : ' ');
    }
    terminal->ink = ink;
    text_move(terminal, cursor - end);
    shown = all;
    shown_cursor = cursor;
}

void line_suggest(const char *word) {
    int same = 0;
    const size_t size = strlen(word);
    if (size >= sizeof common || !begins(word, typed))
        return;
    if (lists && terminal->column + size > terminal->columns)
        print("\n");
    if (lists)
        print_wide(word, size + 2);
    if (!found++)
        memcpy(common, word, size + 1);
    while (common[same] && small(common[same]) == small(word[same]))
        same++;
    common[same] = 0;
}

// Asks the shell which words could be where the cursor is.
static void find_words(void) {
    int start = cursor, part = cursor;
    while (start && line[start - 1] != ' ')
        start--;
    while (part > start && line[part - 1] != '/')
        part--;
    memcpy(typed, line + part, cursor - part);
    typed[cursor - part] = 0;
    found = 0;
    *common = 0;
    shell_suggest(line, start, part);
}

// Works out what probably comes next: what came the last time after a line started like this, or else the rest of a word if
// only one fits.
static void make_guess(void) {
    *guess = 0;
    line[length] = 0;
    if (!length || cursor < length)
        return;
    const char *old = NULL;
    for (int i = entered - 1; !old && i >= 0 && i >= entered - REMEMBERED; i--)
        if (begins(history[i % REMEMBERED], line) && history[i % REMEMBERED][length])
            old = history[i % REMEMBERED];
    if (old) {
        memcpy(guess, old + length, strlen(old + length) + 1);
        return;
    }
    find_words();
    if (found != 1)
        return;
    const size_t rest = strlen(common) - strlen(typed);
    memcpy(guess, common + strlen(typed), rest);
    guess[rest] = rest && guess[rest - 1] == '/' ? 0 : ' ';
    guess[rest + 1] = 0;
}

static void press_tab(void) {
    if (*guess) {
        insert(guess, strlen(guess));
        return;
    }
    find_words();
    if (strlen(common) > strlen(typed)) {
        insert(common + strlen(typed), strlen(common) - strlen(typed));
    } else if (found > 1) {
        text_move(terminal, shown - shown_cursor);
        print("\n");
        lists = 1;
        find_words();
        lists = 0;
        print("\n" PROMPT);
        shown = shown_cursor = 0;
    }
}

static void press(char key) {
    if (key == KEY_LEFT) {
        cursor -= cursor > 0;
    } else if (key == KEY_RIGHT && cursor < length) {
        cursor++;
    } else if (key == KEY_HOME) {
        cursor = 0;
    } else if (key == KEY_END) {
        cursor = length;
    } else if (key == '\b' && cursor) {
        take_out(--cursor);
    } else if (key == KEY_DELETE && cursor < length) {
        take_out(cursor);
    } else if (key == KEY_ESCAPE) {
        length = cursor = 0;
    } else if (key == KEY_LINE) {
        text_clear(terminal);
        print(PROMPT);
        shown = shown_cursor = 0;
    } else if (key == KEY_PASTE) {  // up to the end of the line, so that nothing runs before you press Enter
        size_t size = 0;
        while (size < clipboard_length && clipboard[size] >= ' ')
            size++;
        insert(clipboard, size);
    } else if (key == '\t' || (key == KEY_RIGHT && *guess)) {
        press_tab();
    } else if (key >= ' ') {
        insert(&key, 1);
    }
}

static void save_history(void) {
    static char all[sizeof history];
    static int is_saved;
    size_t size = 0;
    if (is_saved && !file_exists(HISTORY_FILE)) {  // someone deleted it, so RYGAN forgets those lines, too
        memcpy(history[0], history[(entered - 1) % REMEMBERED], LINE_SIZE);
        entered = 1;
    }
    for (int i = entered > REMEMBERED ? entered - REMEMBERED : 0; i < entered; i++) {
        const char *old = history[i % REMEMBERED];
        memcpy(all + size, old, strlen(old));
        size += strlen(old);
        all[size++] = '\n';
    }
    is_saved = !file_save(HISTORY_FILE, all, size);
}

void line_start(void) {
    static char all[sizeof history + SECTOR];
    size_t size;
    if (file_load(HISTORY_FILE, all, sizeof all, &size))
        return;
    for (size_t i = 0, column = 0; i < size; i++) {
        if (all[i] >= ' ' && column < LINE_SIZE - 1) {
            history[entered % REMEMBERED][column++] = all[i];
        } else if (all[i] == '\n' && column) {
            history[entered++ % REMEMBERED][column] = 0;
            column = 0;
        }
    }
}

void line_print_history(void) {
    for (int i = entered > REMEMBERED ? entered - REMEMBERED : 0; i < entered; i++) {
        print(history[i % REMEMBERED]);
        print("\n");
    }
}

int line_secret(const char *question, char *to, size_t room) {
    size_t size = 0;
    print(question);
    char key;
    while ((key = next_key()) != '\n' && key != KEY_ESCAPE) {
        if (key == '\b' && size) {
            size--;
            text_move(terminal, -1);
            text_put(terminal, terminal->column, terminal->row, ' ', terminal->ink);
        } else if (key >= ' ' && size < room - 1) {
            to[size++] = key;
            print("*");
        }
    }
    to[size] = 0;
    print("\n");
    return key == '\n';
}

char *line_read(void) {
    int selected = entered;  // the line that the arrows picked, where `entered` stands for a new one
    length = cursor = shown = shown_cursor = 0;
    print(PROMPT);
    for (char key; (key = next_key()) != '\n'; show()) {
        if (key != KEY_UP && key != KEY_DOWN) {
            press(key);
            make_guess();
            continue;
        }
        int wanted = key == KEY_UP ? selected - 1 : selected + 1;
        if (wanted < 0 || wanted < entered - REMEMBERED || wanted > entered)
            continue;
        selected = wanted;
        const char *old = wanted < entered ? history[wanted % REMEMBERED] : "";
        length = cursor = strlen(old);
        memcpy(line, old, length);
        *guess = 0;
    }

    *guess = 0;
    show();
    text_move(terminal, -cursor);
    line[length] = 0;
    print(line);  // it's on the screen already, but this puts it in the log as well
    print("\n");
    const char *last = entered ? history[(entered - 1) % REMEMBERED] : "";
    if (length && (strlen(last) != (size_t)length || memcmp(last, line, length))) {
        memcpy(history[entered++ % REMEMBERED], line, length + 1);
        save_history();
    }
    return line;
}
