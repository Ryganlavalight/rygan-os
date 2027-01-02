// The command line: runs the commands that you type.
#include "kernel.h"

#define WIDE 12  // how much room a command's name gets in lists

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

// Reads a whole number. Returns 0 if there is nothing, and -1 if it's something else or too big.
static int read_number(const char *text) {
    int number = 0;
    for (; *text >= '0' && *text <= '9' && number < 1000000; text++)
        number = number * 10 + *text - '0';
    return *text ? -1 : number;
}

static void print_count(uint64_t number, const char *what) {
    print_number(number);
    print(" ");
    print(what);
    print(number == 1 ? "" : "s");
}

// Prints something like 12.3 MB.
static void print_size(uint64_t bytes) {
    static const char *const units[] = { " bytes", " KB", " MB", " GB" };
    int unit = 0;
    uint64_t tenths = bytes * 10;
    for (; tenths >= 10240 && unit < 3; unit++)
        tenths /= 1024;
    print_number(tenths / 10);
    if (unit && tenths % 10) {
        print(".");
        print_number(tenths % 10);
    }
    print(units[unit]);
}

// Puts a file into a block of memory, with a 0 after it. Returns NULL if that doesn't work, after it printed why.
static char *load(const char *name, size_t *size) {
    const char *problem = files_problem();
    char *text = NULL;
    if (!problem && !file_exists(name))
        problem = "There is no file with that name. Type files to see them all.\n";
    if (!problem) {
        file_load(name, NULL, 0, size);
        const size_t room = (*size / SECTOR + 1) * SECTOR;  // at least one byte more than the file has
        text = memory_take(room);
        problem = text ? file_load(name, text, room, size) : "There isn't enough memory for that file.\n";
    }
    if (!problem)
        return text;
    if (text)
        memory_give_back(text);
    print(problem);
    return NULL;
}

static void write(void) {
    char *name = take_word();
    size_t length = strlen(words);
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

static void edit(void) {
    const char *name = take_word(), *problem = editor_page ? NULL : "The editor needs the desktop.\n";
    if (!problem && *name && !file_exists(name))
        problem = file_new(name);
    if (problem) {
        print(problem);
        return;
    }
    if (*name)
        editor_open(name);
    desktop_edit();
}

static void open(void) {
    if (!program_open(words))
        edit();
}

// Prints the lines of a file that have these words in them. Returns how many there are.
static int find_in(const char *name) {
    size_t size;
    int count = 0;
    char *text = load(name, &size);
    if (!text)
        return 0;
    const char *line = strlen(text) == size ? text : NULL;  // programs and pictures have 0 bytes in them
    for (const char *at = text; line && *at && !keyboard_escape; at++) {
        if (*at == '\n')
            line = at + 1;
        if (!begins(at, words))
            continue;
        count++;
        print(name);
        print(": ");
        const char *end = at + strlen(words);
        for (const char *c = at - line > 15 ? at - 15 : line; *c && *c != '\n'; c++)
            if (terminal->column < terminal->columns - 1)
                print_in(c >= at && c < end ? LIT : terminal->ink, (char[]){ *c, 0 });
        print("\n");
        while (at[1] && at[1] != '\n')
            at++;
    }
    memory_give_back(text);
    return count;
}

static void find(void) {
    char name[NAME_ROOM];
    int count = 0;
    if (!*words || files_problem()) {
        print(*words ? files_problem() : "Type find and what you're looking for, like: find milk\n");
        return;
    }
    for (size_t place = 0; files_next(&place, name) && !keyboard_escape;) {
        const char *c = name;
        while (*c && !begins(c, words))
            c++;
        if (*c) {
            print_in(LIT, name);
            print("\n");
            count++;
        }
        if (!begins(name, SETTINGS) && !begins(name, OWN))  // it remembers what you typed, so it would always find that
            count += find_in(name);
    }
    if (!count)
        print("That isn't in any of your files.\n");
}

static void count(void) {
    size_t size, lines = 0, all = 0;
    char *text = load(take_word(), &size);
    if (!text)
        return;
    for (size_t i = 0; i < size; i++) {
        lines += text[i] == '\n';
        all += (uint8_t)text[i] > ' ' && (!i || (uint8_t)text[i - 1] <= ' ');
    }
    memory_give_back(text);
    print_count(lines, "line");
    print(", ");
    print_count(all, "word");
    print(", ");
    print_count(size, "byte");
    print("\n");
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

static void delete(void) {
    const char *name = take_word(), *problem = file_trash(name, 0);
    print(problem ? problem : "Deleted.\n");
    if (problem || !file_is_yours(name))
        return;
    print("To get it back, type: restore ");
    print(name);
    print("\n");
}

static struct item items[FILES];  // for the next three

static void print_items(size_t count, int shows_names) {
    char day[CLOCK_DAY];
    for (size_t i = 0; i < count; i++) {
        clock_say(day, items[i].when);
        print_wide("", i < 9 ? 2 : i < 99 ? 1 : 0);
        print_number(i + 1);
        print("  ");
        print_wide(day, CLOCK_DAY);
        if (shows_names)
            print(items[i].name);
        else
            print_size(items[i].size);
        print("\n");
    }
}

static void trash(void) {
    const char *word = take_word();
    const size_t count = trash_list(items);
    if (files_problem()) {
        print(files_problem());
    } else if (!count) {
        print("The trash is empty.\n");
    } else if (*word && !same(word, "empty")) {
        print("Type trash to see what's in there, or: trash empty\n");
    } else if (*word) {
        const char *problem = trash_delete(0);
        print(problem ? problem : "The trash is empty now.\n");
    } else {
        print_items(count, 1);
        print("To get something back, type its name or its number, like: restore ");
        print(items[0].name);
        print("\n");
    }
}

static void restore(void) {
    const char *name = take_word();
    const size_t count = trash_list(items), length = strlen(name), number = read_number(name);
    size_t i = 0;
    while (i < count && !(length && begins(items[i].name, name) && (!items[i].name[length] || same(items[i].name + length, "/"))))
        i++;
    i = i == count && number - 1 < count ? number - 1 : i;  // without a number, that's huge
    const char *problem = files_problem() ? files_problem() : i < count ? trash_restore(items[i].when)
        : "That isn't in the trash. To see what is, type: trash\n";
    print(problem ? problem : items[i].name);
    print(problem ? "" : " is back.\n");
}

static void older(void) {
    const char *name = take_word();
    const size_t count = older_list(name, items), number = read_number(take_word());
    if (files_problem()) {
        print(files_problem());
    } else if (!count) {
        print(*name ? "RYGAN has no older versions of that file.\n" : "Type older and the name of a file, like: older shopping\n");
    } else if (number - 1 < count) {
        editor_save();
        const char *problem = older_restore(name, items[number - 1].when);
        print(problem ? problem : "That version is back. The one before it is number 1 now.\n");
    } else {
        print("What was in this file until then:\n");
        print_items(count, 0);
        print("To bring one back, type its number, like: older ");
        print(name);
        print(" 1\n");
    }
}

static void run_program(void) {
    const char *name = take_word();
    if (compiler_ending(name))
        compiler_try(name, words);
    else if (!program_run(name, words))
        print(NO_PROGRAM);
}

static void stop(void) {
    program_stop(take_word());
}

static void background(void) {
    background_run(words);
}

static void schedule(void) {
    const char *when = take_word();
    background_schedule(when, words);
}

static void page(void) {
    const char *name = take_word();
    pages_command(name, words);
}

static void phone(void) {
    phone_command(take_word());
}

static void compile(void) {
    compiler_run(words);
}

static void learn(void) {
    compiler_learn(take_word());
}

static void build(void) {
    char wish[LINE_SIZE + sizeof "make me "] = "make me ";
    const char *what = take_word();
    if (!same(what, "me")) {
        compiler_build(what);
        return;
    }
    memcpy(wish + strlen(wish), words, strlen(words) + 1);  // like "make me a calculator", and that's something for the AI
    if (!program_run(AI, wish))
        print("The app with the AI isn't on the disk any more. To get it back, type: install " AI "\n");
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

static void update(void) {
    store_update(take_word());
}

static void browse(void) {
    const char *problem = program_browse(words);
    if (problem)
        print(problem);
}

static void get(void) {
    char *url = take_word();
    web_get(url, take_word(), 0);
}

static void ping(void) {
    network_ping(take_word());
}

static void pc(void) {
    if (begins(take_word(), "off"))
        pc_close();
    else
        pc_open();
}

static void name(void) {
    friends_name(words);
}

static void lookup(void) {
    uint32_t address;
    const char *name = take_word();
    const char *problem = *name ? network_find(name, &address, &keyboard_escape)
        : "Type lookup and a name, like: lookup example.com\n";
    if (problem) {
        print(problem);
        return;
    }
    print(name);
    print(" has the address ");
    network_print_address(address);
    print(".\n");
}

static void time_zone(void) {
    clock_set_zone(take_word());
}

static void calendar(void) {
    const char *month = take_word();
    clock_print_calendar(month, read_number(take_word()));
}

static void calculate(void) {
    calc_print(words);
}

static void say(void) {
    print(words);
    print("\n");
}

static void wait(void) {
    const int seconds = read_number(take_word());
    if (seconds <= 0)
        print("Type how many seconds, like: wait 5\n");
    for (uint64_t end = ticks + seconds * TICKS_PER_SECOND; seconds > 0 && ticks < end && !keyboard_escape;)
        job_sleep(1);
}

static void clear(void) {
    text_clear(terminal);
}

static void mem(void) {
    memory_print();
    print("\n");
}

static void disk(void) {
    uint64_t count, size = files_size(&count), all = (uint64_t)disk_sectors * SECTOR;
    if (files_problem()) {
        print(files_problem());
        return;
    }
    print("Disk: ");
    print_size(all);
    print(", ");
    print_size(all - size);
    print(" free. ");
    print_count(count, "file");
    print(" with ");
    print_size(size);
    print(".\n");
}

static void lock(void) {
    lock_command(take_word());
}

static void show_uptime(void) {
    char text[32];
    print("RYGAN has been running for ");
    print(uptime(text));
    print(".\n");
}

// Asks the processor for its name.
static void print_processor(void) {
    uint32_t name[13] = { 0 };
    for (int i = 0; i < 3; i++) {
        uint32_t *part = name + 4 * i;
        asm volatile("cpuid" : "=a"(part[0]), "=b"(part[1]), "=c"(part[2]), "=d"(part[3]) : "a"(0x80000002 + i));
    }
    const char *text = (const char *)name;
    while (*text == ' ')
        text++;
    print("Processor: ");
    print(text);
    print("\n");
}

static void print_pc(void) {
    uint32_t wide, high;
    print_processor();
    mem();
    disk();
    screen_size(&wide, &high);
    print("Screen: ");
    print_number(wide);
    print(" x ");
    print_number(high);
    print(" dots\n");
}

void hardware(void) {
    print(uefi_is_here() ? "This PC has started with UEFI.\n" : "This PC has started with a BIOS.\n");
    print_pc();
    pci_print();
    usb_print();
}

static void about(void) {
    // The name like on the wallpaper. Two rows of dots fit in one row of text, with characters that have only an upper or
    // a lower half.
    static const char dots[10][46] = {
        "######   ##    ##   ####      #     ##   ##  ",
        " ##  ##  ##    ##  ##  ##    ###    ###  ##  ",
        " ##  ##  ##    ## ##    #   ## ##   #### ##  ",
        " ##  ##   ##  ##  ##       ##   ##  #######  ",
        " #####     ####   ##       ##   ##  ## ####  ",
        " ## ##      ##    ## ####  #######  ##  ###  ",
        " ##  ##     ##    ##   ##  ##   ##  ##   ##  ",
        " ##  ##     ##    ##   ##  ##   ##  ##   ##  ",
        " ##  ##     ##     ##  ##  ##   ##  ##   ##  ",
        "###  ##    ####     ### #  ##   ##  ##   ##  ",
    };
    print("\n");
    for (int row = 0; row < 10; row += 2) {
        for (int i = 0; i < 45; i++)
            print_in(LIT, (const char *[]){ " ", "▄", "▀", "█" }[(dots[row][i] == '#') * 2 + (dots[row + 1][i] == '#')]);
        print("\n");
    }
    print("\nRYGAN " VERSION ", an operating system made from scratch\n\n");
    print_pc();
    show_uptime();
}

// Never sleeps, so the other jobs only get a turn because the timer sees to it.
static void busy(void) {
    print("Working for 5 seconds without a break. The system monitor shows it.\n");
    for (uint64_t end = ticks + 5 * TICKS_PER_SECOND; ticks < end;)
        ;
    print("Done.\n");
}

// By the time this has waited a second, the PC should be off or restarting.
static void wait_for_the_end(void) {
    job_sleep(TICKS_PER_SECOND);
    print("That didn't work. Stop the VM in Proxmox instead, or hold the power button of a real PC for 5 seconds.\n");
}

void reboot(void) {
    programs_end();
    uefi_leave(0);
    outb(0x64, 0xfe);  // the keyboard controller can also press the reset button
    job_sleep(TICKS_PER_SECOND / 10);
    outb(0xcf9, 6);    // and newer PCs have this one
    wait_for_the_end();
}

// shortcut: without UEFI, this only knows the two places where QEMU puts the power switch. Look it up in the ACPI tables when RYGAN
// runs on real PCs with a BIOS
static void shutdown(void) {
    programs_end();
    uefi_leave(1);
    outw(0x604, 0x2000);
    outw(0xb004, 0x2000);
    wait_for_the_end();
}

static void crash(void) {
    asm volatile("1: push $0\n"  // fill up the stack
                 "jmp 1b");
}

static void keys(void) {
    print("While you type a command:\n"
          "Tab                 takes the grey text, finishes a word or shows what fits\n"
          "Up and Down         bring back what you typed before\n"
          "Ctrl+C or Esc       empties the line, or stops the command that's running\n"
          "Ctrl+L              empties the terminal\n"
          "Page Up, Page Down  show what has scrolled away, like the mouse wheel\n"
          "\nEverywhere:\n"
          "Ctrl+A              selects everything\n"
          "Ctrl+C, Ctrl+V      copies what you selected, and pastes it\n"
          "Alt+1 to Alt+5      opens an app from the menu, or brings it to the front\n"
          "Alt+0               opens Settings\n"
          "Alt+6 to Alt+9      brings a program to the front\n"
          "Alt+X               closes the window\n"
          "Alt+left or right   lets the window fill half of the screen, and Alt+up all of it\n"
          "Alt+down            puts it back to where it was\n"
          "\nIn the editor:\n"
          "Ctrl+X, Ctrl+Z      cuts what you selected, and takes the last change back\n"
          "F5                  runs code or builds RYGAN, or shows where a mistake is\n"
          "\nIn the browser:\n"
          "Ctrl+L              lets you type a new address\n"
          "Backspace, F5       goes back to the last page, and loads this one again\n"
          "Tab, Shift+Tab      goes to the next field, button or link, or to the one before\n"
          "\nIn programs from Linux that fill their window, like nano:\n"
          "Ctrl+Shift+V        pastes, because Ctrl+V means something else there\n");
}

static void do_file(void);
static void help(void);

static const struct command {
    const char *name, *on_linux;  // what else it's called there, with spaces between the names
    const char *takes;            // what comes after it, for Tab: c is a command, f a file, p a program and z a time zone
    void (*run)(void);            // NULL if this is the heading for those after it
    const char *what_it_does;
} commands[] = {
    { .name = "Files" },
    { "files", "ls dir", "f", files, "lists your files, or those in a folder, like: files web" },
    { "read", "cat less", "f", read, "shows a file, like: read shopping" },
    { "write", "", "f", write, "adds a line to a file, like: write shopping milk" },
    { "edit", "nano vi", "f", edit, "opens a file in the editor, like: edit shopping" },
    { "open", "xdg-open", "f", open, "opens a file like the Files app does, like: open song.mp3" },
    { "find", "grep", "", find, "finds words in all your files, like: find milk" },
    { "count", "wc", "f", count, "counts a file's lines, words and bytes, like: count shopping" },
    { "copy", "cp", "ff", copy, "copies a file or a folder, like: copy shopping old" },
    { "rename", "mv", "ff", rename, "renames or moves a file, like: rename page web/index.html" },
    { "delete", "rm", "f", delete, "puts a file or an empty folder into the trash, like: delete shopping" },
    { "trash", "", "", trash, "shows what you deleted, and deletes it for good with: trash empty" },
    { "restore", "", "", restore, "gets something back from the trash, like: restore shopping" },
    { "older", "", "f", older, "shows what was in a file before, and brings it back, like: older shopping 1" },
    { "folder", "mkdir", "f", folder, "makes a folder, like: folder pictures" },
    { .name = "Programs" },
    { "run", "", "pf", run_program, "starts a program or code in its own window, like: run snake" },
    { "running", "ps", "", programs_print, "shows which programs are running" },
    { "stop", "kill", "p", stop, "ends a program, like: stop snake" },
    { "background", "", "pfff", background, "starts a program without a window, like: background python log.py" },
    { "schedule", "crontab", "-pff", schedule, "starts one by itself, like: schedule hour python log.py" },
    { "compile", "cc gcc", "fffff", compile, "turns code into a program, like: compile hello.ry" },
    { "learn", "", "", learn, "teaches you to write programs in Ry, like: learn, or: learn 2" },
    { "store", "", "", store_print, "lists the programs that you can install" },
    { "install", "", "", install, "gets a program from the store, like: install guess" },
    { "update", "", "", update, "gets the newest version of RYGAN and of your programs" },
    { "remove", "", "p", remove, "deletes a program, like: remove guess" },
    { "do", "sh", "f", do_file, "runs the commands that are in a file, like: do morning" },
    { .name = "Internet" },
    { "browse", "", "", browse, "opens the web browser, like: browse en.wikipedia.org" },
    { "get", "wget curl", "", get, "downloads a file, like: get http://example.com page" },
    { "pc", "", "", pc, "lets your PC send files to RYGAN and get them back, like: pc" },
    { "phone", "", "", phone, "opens this terminal on your phone, behind a password" },
    { "page", "", "-pff", page, "lets a program make a page of your website, like: page hi hello" },
    { "network", "ip ifconfig", "", network_print, "shows RYGAN's address, its website and other RYGANs" },
    { "name", "hostname", "", name, "gives this RYGAN a name for the others at home, like: name kitchen" },
    { "ping", "", "", ping, "checks whether a computer answers, like: ping example.com" },
    { "lookup", "nslookup", "", lookup, "finds a computer's address, like: lookup example.com" },
    { .name = "Tools" },
    { "time", "date", "", clock_print, "shows the time and the date" },
    { "timezone", "", "z", time_zone, "sets the clock to the time where you are, like: timezone central" },
    { "calendar", "cal", "", calendar, "shows a month, like: calendar, or: calendar july 2027" },
    { "calc", "bc", "", calculate, "calculates, like: calc 3 * (4 + 5.5)" },
    { "say", "echo", "", say, "prints your words, like: say hello" },
    { "wait", "sleep", "", wait, "waits so many seconds, like: wait 5" },
    { "history", "", "", line_print_history, "shows what you typed before" },
    { "clear", "cls", "", clear, "empties the terminal" },
    { "keys", "", "", keys, "shows all key shortcuts" },
    { "help", "man", "c", help, "explains the commands, like: help copy, or all: help all" },
    { .name = "RYGAN" },
    { "build", "make", "", build, "builds RYGAN itself from its code, like: build all, or: build cd" },
    { "about", "uname neofetch", "", about, "shows RYGAN's version and what it runs on" },
    { "hardware", "lspci lsusb", "", hardware, "shows what's in this PC and what's plugged in" },
    { "mem", "free", "", mem, "shows how much memory there is and how much is free" },
    { "disk", "df", "", disk, "shows how big the disk is and how much is free" },
    { "lock", "", "", lock, "encrypts the disk, so RYGAN asks for a password when it starts" },
    { "uptime", "", "", show_uptime, "shows how long RYGAN has been running" },
    { "busy", "", "", busy, "keeps the processor busy for 5 seconds" },
    { "crash", "", "", crash, "crashes RYGAN on purpose" },
    { "reboot", "", "", reboot, "restarts RYGAN" },
    { "shutdown", "poweroff", "", shutdown, "turns the PC or the VM off" },
};
#define COMMANDS (sizeof commands / sizeof *commands)

// Whether this is one of the names. Capitals don't matter.
static int is_one_of(const char *names, const char *name) {
    const size_t size = strlen(name);
    while (*names) {
        if (begins(names, name) && (!names[size] || names[size] == ' '))
            return 1;
        while (*names && *names++ != ' ')
            ;
    }
    return 0;
}

static const struct command *find_command(const char *name) {
    for (const struct command *command = commands; command < commands + COMMANDS; command++)
        if (command->run && (is_one_of(command->name, name) || is_one_of(command->on_linux, name)))
            return command;
    return NULL;
}

static void explain(const struct command *command) {
    print_wide(command->name, WIDE);
    print(command->what_it_does);
    print("\n");
}

static void explain_all(void) {
    for (const struct command *command = commands; command < commands + COMMANDS; command++) {
        if (command->run) {
            explain(command);
        } else {
            print("\n");
            print_in(LIT, command->name);
            print("\n");
        }
    }
}

// Shows only the names, so that they fit in the window.
static void list_commands(void) {
    for (const struct command *command = commands; command < commands + COMMANDS; command++) {
        const size_t length = strlen(command->name);
        if (!command->run) {
            print(terminal->column ? "\n" : "");
            print_in(LIT, command->name);
            print_wide("", WIDE - 2 - length);
            continue;
        }
        if (terminal->column + 2 + length >= terminal->columns) {
            print("\n");
            print_wide("", WIDE - 2);
        }
        print("  ");
        print(command->name);
    }
    print("\n\nTo see what one of them does, type something like: help copy\n"
          "Tab finishes what you type. For all shortcuts, type: keys\n");
}

static void help(void) {
    const char *name = take_word();
    const struct command *command = find_command(name);
    if (begins(name, "all")) {
        explain_all();
    } else if (!command) {
        list_commands();
    } else {
        explain(command);
        if (!*command->on_linux)
            return;
        print_wide("", WIDE);
        print("If you know Linux, this works, too: ");
        print(command->on_linux);
        print("\n");
    }
}

static void run(char *typed) {
    while (*typed == ' ')
        typed++;
    if (!*typed)
        return;
    editor_save();  // the command may be about that file, or turn RYGAN off
    keyboard_escape = 0;
    words = typed;
    const char *name = take_word();
    const struct command *command = find_command(name);
    // The name of a program is enough to start it. One that you have installed also comes before what Linux calls our commands.
    if ((!command || !is_one_of(command->name, name)) && program_run(name, words))
        return;
    if (command) {
        command->run();
    } else {
        print("RYGAN doesn't know \"");
        print(name);
        print("\". Type help to see what it can do.\n");
    }
}

static void do_file(void) {
    static char line[LINE_SIZE];
    static int is_doing;
    size_t size;
    if (is_doing) {
        print("A file can't do another file.\n");
        return;
    }
    char *text = load(take_word(), &size);
    if (!text)
        return;
    is_doing = 1;
    for (const char *at = text; *at && !keyboard_escape;) {
        size_t length = 0;
        while (at[length] && at[length] != '\n' && at[length] != '\r')
            length++;
        if (length >= LINE_SIZE) {
            print("The next line is too long.\n");
            break;
        }
        memcpy(line, at, length);
        line[length] = 0;
        at += length + (at[length] != 0);
        run(line);
    }
    is_doing = 0;
    memory_give_back(text);
}

// RYGAN's own folders only come up once you type a part of their name.
static void suggest_files(const char *folder, int also_own) {
    static struct item items[FILES];
    for (size_t i = 0, count = folder_list(folder, items); i < count; i++) {
        const char *name = items[i].name, *c = name;
        while (*c > ' ')
            c++;
        if (!*c && (also_own || (!begins(name, SETTINGS) && !begins(name, OWN))))
            line_suggest(name);  // nobody can type those with a space, which are programs, or with something like é
    }
}

static void suggest_programs(void) {
    const size_t ending = sizeof PROGRAM_ENDING - 1;
    char name[NAME_ROOM];
    for (size_t place = 0; files_next(&place, name);) {
        const size_t length = strlen(name);
        if (length < ending || memcmp(name + length - ending, PROGRAM_ENDING, ending))
            continue;
        name[length - ending] = 0;
        line_suggest(name);
    }
}

static void suggest_commands(void) {
    for (size_t i = 0; i < COMMANDS; i++)
        if (commands[i].run)
            line_suggest(commands[i].name);
}

void shell_suggest(const char *line, int start, int part) {
    char first[LINE_SIZE] = "", folder[NAME_ROOM] = "";
    int number = 0;  // which word it is, from 0 on
    for (int i = 0, size = 0; i < start; i++) {
        if (line[i] != ' ' && !number)
            first[size++] = line[i];
        number += line[i] != ' ' && line[i + 1] == ' ';
    }
    const struct command *command = find_command(first);
    const char *takes = command ? command->takes : "f";  // programs may want files, too
    const char what = !number ? 'c' : (size_t)number <= strlen(takes) ? takes[number - 1] : 0;
    if (what == 'f' && part - start < NAME_ROOM) {
        memcpy(folder, line + start, part - start);
        suggest_files(folder, line[part] && line[part] != ' ');
    }
    if (part > start)
        return;
    if (what == 'c')
        suggest_commands();
    if (what == 'p' || !number)
        suggest_programs();
    for (size_t i = 0; what == 'z' && clock_zone(i); i++)
        line_suggest(clock_zone(i));
}

_Noreturn void shell(void) {
    for (;;) {
        run(line_read());
        editor_done();
    }
}
