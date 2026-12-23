// The command line: reads what you type and runs the command with that name.
#include "kernel.h"

#define LINE_SIZE  200  // the longest command, which is a few rows on the screen
#define REMEMBERED 10   // how many commands the up arrow can bring back

// Waits for the next key. Meanwhile, the clock at the top right keeps going.
static char next_key(void) {
    static uint64_t shown = -1;
    for (;;) {
        if (shown != ticks / TICKS_PER_SECOND) {
            shown = ticks / TICKS_PER_SECOND;
            screen_bar("RYGAN 0.1", uptime());
        }
        char key = keyboard_read();
        if (key)
            return key;
        asm volatile("hlt");  // sleep until the next tick or key
    }
}

// Lets you type a line and change it, until you press Enter.
static const char *read_line(void) {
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
        } else if (length < LINE_SIZE - 1) {
            for (int i = length++; i > cursor; i--)
                line[i] = line[i - 1];
            line[cursor++] = key;
        }

        // Show the line again, with spaces over what is left of a longer one.
        int end = length > old_length ? length : old_length;
        screen_move(-old_cursor);
        for (int i = 0; i < end; i++)
            screen_char(i < length ? line[i] : ' ');
        screen_move(cursor - end);
    }

    line[length] = 0;
    screen_move(-cursor);
    print(line);  // it's on the screen already, but this puts it in the log as well
    print("\n");
    if (length) {
        for (int i = 0; i <= length; i++)
            history[entered % REMEMBERED][i] = line[i];
        entered++;
    }
    return line;
}

static void mem(void) {
    memory_print();
    print("\n");
}

static void show_uptime(void) {
    print("RYGAN has been running for ");
    print(uptime());
    print(".\n");
}

// By the time this has waited a second, the VM should be off or restarting.
static void wait_for_the_end(void) {
    for (uint64_t end = ticks + TICKS_PER_SECOND; ticks < end;)
        asm volatile("hlt");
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
    { "clear", "empties the screen", screen_clear },
    { "mem", "shows how much memory there is and how much is free", mem },
    { "uptime", "shows how long RYGAN has been running", show_uptime },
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

// Capitals and spaces at the end don't matter.
static int matches(const char *typed, const char *name) {
    for (; *name; typed++, name++)
        if ((*typed | 32) != *name)  // 32 is what separates small letters from capitals
            return 0;
    while (*typed == ' ')
        typed++;
    return !*typed;
}

static void run(const char *typed) {
    for (size_t i = 0; i < COMMANDS; i++)
        if (matches(typed, commands[i].name)) {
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
        const char *typed = read_line();
        while (*typed == ' ')
            typed++;
        if (*typed)
            run(typed);
    }
}
