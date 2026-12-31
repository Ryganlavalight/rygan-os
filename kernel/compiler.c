// Turns C code into programs. The compiler is Fabrice Bellard's Tiny C (tinycc.org), a standard program that comes with RYGAN,
// together with musl, the C library. It runs in the terminal, so that's where it says what's wrong with your code.
#include "kernel.h"

static struct {
    char file[NAME_ROOM], what[LINE_SIZE];
    size_t line;                     // or 0 if the compiler didn't say where it is
} mistake;                           // the first one in the code

// Finds the first mistake in what the compiler prints. That's a line like this one:
// hello.c:7: error: ';' expected (got 'for')
void compiler_says(char c) {
    static const char includes[] = "In file included from ", is_error[] = ": error: ";
    static char said[LINE_SIZE];
    static size_t length;
    if (c != '\n') {
        if (length < sizeof said - 1)
            said[length++] = c;
        return;
    }
    said[length] = 0;
    length = 0;
    if (*mistake.what)
        return;

    const char *file = begins(said, includes) ? said + sizeof includes - 1 : said;
    size_t size = 0, line = 0;
    while (file[size] && file[size] != ':')
        size++;
    for (size_t i = size + 1; file[size] && file[i] >= '0' && file[i] <= '9'; i++)
        line = line * 10 + file[i] - '0';
    if (!line)
        mistake.line = 0;
    if (line && size < NAME_ROOM && !begins(file, COMPILER)) {  // you didn't write those, so the line that includes them counts
        memcpy(mistake.file, file, size);
        mistake.file[size] = 0;
        shorten(mistake.file);
        mistake.line = line;
    }
    for (const char *at = said; *at; at++)
        if (begins(at, is_error) && !*mistake.what)
            memcpy(mistake.what, at + sizeof is_error - 1, strlen(at + sizeof is_error - 1) + 1);
}

static const char no_room[] = "The program can't be saved. The disk may be full.\n";

// Makes a program from these files, with the name of the first one, but without its folders and the .c at the end. If it starts
// afterwards, the windows of older versions close first. Returns why there is no program now, or NULL.
static const char *compile(const char *files, char name[NAME_ROOM], int starts) {
    char file[NAME_ROOM] = "", words[WORDS_ROOM] = "";
    size_t length = 0, start = 0;
    mistake.line = *mistake.what = 0;
    for (; files[length] && files[length] != ' ' && length < NAME_ROOM - sizeof PROGRAM_ENDING; length++) {
        file[length] = files[length];
        if (files[length] == '/')
            start = length + 1;
    }
    if (length < start + 3 || !ends_with(file, ".c"))
        return "Type compile and the name of a file with C code, like: compile hello.c\n";
    if (!file_exists(file))
        return "There is no file with that name. Type files to see them all.\n";
    length -= start + 2;
    memcpy(name, file + start, length);
    name[length] = 0;
    while (starts && program_close_all(name))
        job_sleep(1);

    // It's only missing if the disk is too small for all of RYGAN.
    const char *problem = file_exists(COMPILER "tcc") ? NULL : folder_from_cd(COMPILER);
    if (problem)
        return problem;
    memcpy(file, name, length);
    memcpy(file + length, PROGRAM_ENDING, sizeof PROGRAM_ENDING);
    // Calling a function that doesn't exist is a mistake here. Otherwise it would be one at the end, when there are no lines.
    size_t at = program_words(words, "-static -Wall -Werror=implicit-function-declaration -B" HOME "compiler "
                                     COMPILER "lib/start.o -o");
    memcpy(words + at, file, strlen(file));
    program_words(words + at + strlen(file) + 1, files);
    int result = program_compiler(COMPILER "tcc", words);
    if (result)
        return mistake.line ? "The number is the line.\n" : "";  // it's in the terminal already why
    return file_exists(file) ? NULL : no_room;
}

void compiler_run(const char *files) {
    char name[NAME_ROOM];
    const char *problem = compile(files, name, 0);
    if (problem) {
        print(problem);
        return;
    }
    print("Compiled. To start it, type: run ");
    print(name);
    print("\n");
}

// Says why there's no program, and goes to the mistake if it knows where that is.
static void explain(const char *problem) {
    print(problem);
    editor_mistake(mistake.file, mistake.line, *mistake.what ? mistake.what
        : *problem ? problem : "That didn't work. The terminal says why.");
}

// shortcut: programs made of several files need the other command, until RYGAN can build everything that's in a folder
void compiler_try(const char *file, const char *typed) {
    char name[NAME_ROOM];
    const char *problem = compile(file, name, 1);
    if (problem)
        explain(problem);
    else
        program_run(name, typed);
}

#define LIST      SETTINGS "files"    // the names of all files with the kernel's code, for the compiler
#define KERNEL    SETTINGS "kernel"   // and what it makes of them
#define KERNEL_AT 516                 // at this byte, the file that starts RYGAN says where the kernel is in it (boot.S)
#define MOST      (0x90000 - 0x7c00)  // how big that file can be, because the bootloader has no more memory (boot.ld)

// Copies the files with RYGAN's code that aren't in your folder yet, and counts them. If you delete one of them later, you get
// the original back. Returns what went wrong, or NULL.
static const char *copy_code(size_t *count) {
    char name[NAME_ROOM], copy[NAME_ROOM];
    const char *problem = NULL;
    for (size_t place = 0; !problem && files_next(&place, name);) {
        const char *rest = name + sizeof HOME "code/" - 1;
        if (!begins(name, HOME "code/"))
            continue;
        memcpy(copy, CODE, sizeof CODE);
        memcpy(copy + strlen(copy), rest, strlen(rest) + 1);
        if (file_exists(copy))
            continue;
        problem = file_move(name, copy, 1);
        ++*count;
    }
    return problem;
}

// Makes a new kernel from your copy of the code, and puts it in the place of the one that this version came with. Everything
// else stays the same. Returns why there is no new RYGAN now, or NULL.
static const char *build(void) {
    static const char no_memory[] = "There isn't enough memory to build RYGAN.\n";
    char name[NAME_ROOM], words[WORDS_ROOM] = "", *list = memory_take(FILES * (NAME_ROOM + 2));
    size_t length = 0, count = 0, size;
    uint32_t at;
    if (!list)
        return no_memory;
    for (size_t place = 0; files_next(&place, name);)
        if (begins(name, CODE "kernel/") && ends_with(name, ".c")) {
            const char *parts[] = { "\"", name, "\"\n" };
            for (int i = 0; i < 3; length += strlen(parts[i++]))
                memcpy(list + length, parts[i], strlen(parts[i]));
            count++;
        }
    const char *problem = file_save(LIST, list, length);
    memory_give_back(list);
    if (problem)
        return problem;

    print("Compiling ");
    print_number(count);
    print(" files...\n");
    file_delete(KERNEL, 0);  // there may be one if the power went off the last time
    program_words(words, "-static -nostdlib -mno-sse -Wall -Werror=implicit-function-declaration "
                         "-fno-asynchronous-unwind-tables -Wl,-Ttext=0xffffffff80000000 -Wl,-e,start -Wl,-z,noexecstack "
                         "-DBASE=\"" BASE "\" -B" HOME "compiler -o " KERNEL " @" LIST " "
                         COMPILER "lib/bearssl.a " COMPILER "lib/libtcc1.a");
    if (program_compiler(COMPILER "tcc", words))
        return mistake.line ? "The number is the line.\n" : "";

    uint8_t *start = memory_take(MOST);
    if (!start)
        return no_memory;
    problem = file_load(HOME "start", start, MOST, &size);
    memcpy(&at, start + KERNEL_AT, sizeof at);
    if (!problem)
        problem = file_load(KERNEL, start + at, MOST - at, &size);
    if (size > MOST - at)
        problem = "This RYGAN is too big for the bootloader.\n";
    if (!problem)
        problem = size ? file_start(start, at + size) : no_room;
    memory_give_back(start);
    return problem;
}

void compiler_build(void) {
    size_t copied = 0;
    const char *problem = files_problem();
    mistake.line = *mistake.what = 0;
    if (!problem && !file_exists(HOME "start"))
        problem = "All of RYGAN has to be on the disk for that, and there was no room for it.\n";
    if (!problem)
        problem = copy_code(&copied);
    if (!problem && copied) {
        print("RYGAN's code is in the folder " CODE " now. It's your own copy, so change\n"
              "whatever you like. The greeting is at the top of " CODE "kernel/main.c, for\n"
              "example. After that, type build again.\n");
        if (editor_page) {
            editor_open(CODE "kernel/main.c");
            desktop_edit();
        }
        return;
    }
    if (!problem) {
        problem = build();
        file_delete(LIST, 0);
        file_delete(KERNEL, 0);
    }
    if (problem) {
        explain(problem);
        return;
    }
    print("Your RYGAN is ready. To start it, type: reboot\n"
          "If it doesn't work, press 2 in the menu. That starts the one from the CD.\n");
    desktop_terminal();
}
