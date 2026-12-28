// The command line: reads what you type and runs the command with that name.
#include "kernel.h"

#define REMEMBERED 10   // how many commands the up arrow can bring back

static char next_key(void) {
    char key;
    while (!(key = keyboard_read(FOR_TERMINAL)))
        job_sleep(1);
    return key;
}

// Lets you type a line and change it, until you press Enter.
static char *read_line(void) {
    static char line[LINE_SIZE], history[REMEMBERED][LINE_SIZE];
    static int entered;     // how many lines have gone into the history
    int selected = entered; // the line that the arrows picked, where `entered` stands for a new one
    int length = 0, cursor = 0;

    for (char key; (key = next_key()) != '\n';) {
        int old_length = length, old_cursor = cursor;
        if (key == KEY_LEFT) {
            if (cursor)
                cursor--;
        } else if (key == KEY_RIGHT) {
            if (cursor < length)
                cursor++;
        } else if (key == KEY_UP || key == KEY_DOWN) {
            int wanted = key == KEY_UP ? selected - 1 : selected + 1;
            if (wanted < 0 || wanted < entered - REMEMBERED || wanted > entered)
                continue;
            selected = wanted;
            const char *old = wanted < entered ? history[wanted % REMEMBERED] : "";
            for (length = 0; old[length]; length++)
                line[length] = old[length];
            cursor = length;
        } else if (key == '\b') {
            if (!cursor)
                continue;
            cursor--;
            length--;
            for (int i = cursor; i < length; i++)
                line[i] = line[i + 1];
        } else if (key == KEY_HOME) {
            cursor = 0;
        } else if (key == KEY_END) {
            cursor = length;
        } else if (key == KEY_DELETE) {
            if (cursor == length)
                continue;
            length--;
            for (int i = cursor; i < length; i++)
                line[i] = line[i + 1];
        } else if (key == KEY_PASTE) {  // up to the end of the line, so that nothing runs before you press Enter
            for (size_t i = 0; i < clipboard_length && clipboard[i] >= ' ' && length < LINE_SIZE - 1; i++) {
                memmove(line + cursor + 1, line + cursor, length++ - cursor);
                line[cursor++] = clipboard[i];
            }
        } else if (key >= ' ' && length < LINE_SIZE - 1) {
            for (int i = length++; i > cursor; i--)
                line[i] = line[i - 1];
            line[cursor++] = key;
        }

        // Show the line again, with spaces over what is left of a longer one.
        int end = length > old_length ? length : old_length;
        text_move(terminal, -old_cursor);
        for (int i = 0; i < end; i++)
            text_char(terminal, i < length ? line[i] : ' ');
        text_move(terminal, cursor - end);
    }

    line[length] = 0;
    text_move(terminal, -cursor);
    print(line);  // it's on the screen already, but this puts it in the log as well
    print("\n");
    if (length) {
        for (int i = 0; i <= length; i++)
            history[entered % REMEMBERED][i] = line[i];
        entered++;
    }
    return line;
}

static char *words;  // what comes after the command's name

// Takes the first word away from the others.
static char *take_word(void) {
    char *word = words;
    while (*words && *words != ' ')
        words++;
    while (*words == ' ')
        *words++ = 0;
    return word;
}

static void clear(void) {
    text_clear(terminal);
}

static void write(void) {
    char *name = take_word();
    size_t length = 0;
    while (words[length])
        length++;
    if (!length) {
        print("Type write, a name and your text, like: write shopping milk\n");
        return;
    }
    words[length++] = '\n';  // in place of the 0 that ended the line
    const char *problem = file_add(name, words, length);
    if (problem) {
        print(problem);
        return;
    }
    print("Saved in ");
    print(name);
    print(".\n");
}

static void read(void) {
    const char *problem = file_print(take_word());
    if (problem)
        print(problem);
}

static void delete(void) {
    const char *problem = file_delete(take_word(), 0);
    print(problem ? problem : "Deleted.\n");
}

static void files(void) {
    files_print(take_word());
}

static void folder(void) {
    const char *problem = folder_add(take_word());
    print(problem ? problem : "The folder is there.\n");
}

static void rename(void) {
    const char *from = take_word(), *to = take_word(), *problem = file_move(from, to, 0);
    if (!problem)
        editor_follow(from, to);
    print(problem ? problem : "Renamed.\n");
}

static void copy(void) {
    const char *from = take_word(), *problem = file_move(from, take_word(), 1);
    print(problem ? problem : "Copied.\n");
}

static void run_program(void) {
    const char *name = take_word();
    program_run(name, words);
}

static void compile(void) {
    compiler_run(words);
}

static void browse(void) {
    program_browse(words);
}

static void ping(void) {
    network_ping(take_word());
}

static void get(void) {
    char *url = take_word();
    web_get(url, take_word(), 0);
}

static void install(void) {
    char *name = take_word();
    for (const char *c = name; *c; c++)
        if (*c == '/' || *c == ':' || *c == '.') {  // it's an address
            web_get(name, take_word(), 1);
            return;
        }
    if (*name)
        store_install(name);
    else
        print("Type install and the name of a program. To see them all, type store.\n");
}

static void remove(void) {
    store_remove(take_word());
}

static void mem(void) {
    memory_print();
    print("\n");
}

static void show_uptime(void) {
    char text[32];
    print("RYGAN has been running for ");
    print(uptime(text));
    print(".\n");
}

// Never sleeps, so the other jobs only get a turn because the timer sees to it.
static void busy(void) {
    print("Working for 5 seconds without a break. The system monitor shows it.\n");
    for (uint64_t end = ticks + 5 * TICKS_PER_SECOND; ticks < end;)
        ;
    print("Done.\n");
}

// By the time this has waited a second, the VM should be off or restarting.
static void wait_for_the_end(void) {
    job_sleep(TICKS_PER_SECOND);
    print("That didn't work. Stop the VM in Proxmox instead.\n");
}

static void reboot(void) {
    outb(0x64, 0xfe);  // the keyboard controller can also press the reset button
    wait_for_the_end();
}

// shortcut: only knows the two places where QEMU puts the power switch, look it up in the ACPI tables if RYGAN ever runs elsewhere
static void shutdown(void) {
    outw(0x604, 0x2000);
    outw(0xb004, 0x2000);
    wait_for_the_end();
}

static void crash(void) {
    asm volatile("1: push $0\n"  // fill up the stack
                 "jmp 1b");
}

static void help(void);

static const struct {
    const char *name, *what_it_does;
    void (*run)(void);
} commands[] = {
    { "help", "shows this list", help },
    { "clear", "empties the terminal", clear },
    { "files", "lists your files, or those in a folder, like: files web", files },
    { "folder", "makes a folder, like: folder pictures", folder },
    { "write", "adds a line to a file, like: write shopping milk", write },
    { "read", "shows a file, like: read shopping", read },
    { "rename", "renames or moves a file, like: rename page web/index.html", rename },
    { "copy", "copies a file or a folder, like: copy shopping old", copy },
    { "delete", "deletes a file or an empty folder, like: delete shopping", delete },
    { "run", "starts a program in a window of its own, like: run snake", run_program },
    { "compile", "turns C code into a program, like: compile hello.c", compile },
    { "browse", "opens the web browser, like: browse en.wikipedia.org", browse },
    { "network", "shows RYGAN's address and its website", network_print },
    { "ping", "checks whether a computer answers, like: ping example.com", ping },
    { "get", "downloads a file, like: get http://example.com page", get },
    { "store", "lists the programs that you can install", store_print },
    { "install", "gets a program from the store, like: install guess", install },
    { "update", "gets the newest version of your programs", store_update },
    { "remove", "deletes a program, like: remove guess", remove },
    { "mem", "shows how much memory there is and how much is free", mem },
    { "uptime", "shows how long RYGAN has been running", show_uptime },
    { "busy", "keeps the processor busy for 5 seconds", busy },
    { "reboot", "restarts RYGAN", reboot },
    { "shutdown", "turns the VM off", shutdown },
    { "crash", "crashes RYGAN on purpose", crash },
};
#define COMMANDS (sizeof commands / sizeof *commands)

static void help(void) {
    for (size_t i = 0; i < COMMANDS; i++) {
        const char *name = commands[i].name;
        for (int place = 0; place < 10; place++)
            print_char(*name ? *name++ : ' ');
        print(commands[i].what_it_does);
        print("\n");
    }
}

// Returns what was typed after this name, or NULL if it was something else. Capitals don't matter.
static char *after(char *typed, const char *name) {
    for (; *name; typed++, name++)
        if ((*typed | 32) != *name)  // 32 is what separates small letters from capitals
            return NULL;
    if (*typed && *typed != ' ')
        return NULL;
    while (*typed == ' ')
        typed++;
    return typed;
}

static void run(char *typed) {
    editor_save();  // the command may be about that file, or turn RYGAN off
    for (size_t i = 0; i < COMMANDS; i++)
        if ((words = after(typed, commands[i].name))) {
            commands[i].run();
            return;
        }
    print("RYGAN doesn't know \"");
    print(typed);
    print("\". Type help to see what it can do.\n");
}

_Noreturn void shell(void) {
    for (;;) {
        print("> ");
        char *typed = read_line();
        while (*typed == ' ')
            typed++;
        if (*typed)
            run(typed);
    }
}
