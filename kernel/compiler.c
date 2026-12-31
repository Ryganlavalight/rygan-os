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
    // You didn't write the compiler's own headers and those in memory (compiler/build.c), so the line that includes them
    // counts.
    if (line && size < NAME_ROOM && !begins(file, OWN) && !begins(file, "memory/")) {
        memcpy(mistake.file, file, size);
        mistake.file[size] = 0;
        shorten(mistake.file);
        mistake.line = line;
    }
    for (const char *at = said; *at; at++)
        if (begins(at, is_error) && !*mistake.what)
            memcpy(mistake.what, at + sizeof is_error - 1, strlen(at + sizeof is_error - 1) + 1);
}

// Adds a word made of these two parts to a list for a program. It may have spaces in it. Returns where the next one goes.
static size_t add_word(char *words, size_t at, const char *start, const char *end) {
    memcpy(words + at, start, strlen(start));
    memcpy(words + at + strlen(start), end, strlen(end) + 1);
    return at + strlen(start) + strlen(end) + 1;
}

// The folder with the compiler and all that it needs. If you have built all of RYGAN, that's one of your own.
static const char *folder(void) {
    return IS_YOURS && file_exists(YOUR_HOME "compiler/tcc") ? YOUR_HOME "compiler" : HOME "compiler";
}

static int run_compiler(const char words[WORDS_ROOM]) {
    char file[NAME_ROOM];
    add_word(file, 0, folder(), "/tcc");
    return program_compiler(file, words);
}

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
    const char *problem = file_exists(HOME "compiler/tcc") ? NULL : folder_from_cd(HOME "compiler/");
    if (problem)
        return problem;
    memcpy(file, name, length);
    memcpy(file + length, PROGRAM_ENDING, sizeof PROGRAM_ENDING);
    // Calling a function that doesn't exist is a mistake here. Otherwise it would be one at the end, when there are no lines.
    size_t at = add_word(words, 0, "-B", folder());
    at = add_word(words, at, folder(), "/lib/start.o");
    at += program_words(words + at, "-static -Wall -Werror=implicit-function-declaration -o");
    at = add_word(words, at, file, "");
    program_words(words + at, files);
    if (run_compiler(words))
        return mistake.line ? "The number is the line.\n" : "";  // it's in the terminal already why
    return file_exists(file) ? NULL : "The program can't be saved. The disk may be full.\n";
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

#define LIST SETTINGS "files"  // the names of all files with RYGAN's code, for the builder

static int is_building;

int compiler_may_write(const char *name) {
    return is_building && begins(name, YOUR_HOME);
}

// Copies the files with RYGAN's code that aren't in your folder yet, and counts them. If you delete one of them later, you get
// the original back. Returns what went wrong, or NULL.
static const char *copy_code(size_t *count) {
    char name[NAME_ROOM], copy[NAME_ROOM];
    const char *problem = NULL;
    for (size_t place = 0; !problem && files_next(&place, name);) {
        const char *rest = name + sizeof HOME "code/" - 1;
        if (!begins(name, HOME "code/"))
            continue;
        add_word(copy, 0, CODE, rest);
        if (file_exists(copy))
            continue;
        problem = file_move(name, copy, 1);
        ++*count;
    }
    return problem;
}

// Makes a new RYGAN from your copy of the code. The builder is a part of the compiler's program (compiler/build.c). It puts the
// new files into YOUR_HOME, and there, the one that starts RYGAN comes last. Returns why there is no new RYGAN now, or NULL.
static const char *build(int all, int *is_same) {
    char name[NAME_ROOM], words[WORDS_ROOM] = "", *list = memory_take(FILES * NAME_ROOM);
    size_t length = 0;
    if (!list)
        return "There isn't enough memory to build RYGAN.\n";
    for (size_t place = 0; files_next(&place, name);)
        if (begins(name, CODE))
            length = add_word(list, length, name, "\n") - 1;
    const char *problem = file_save(LIST, list, length);
    memory_give_back(list);
    if (problem)
        return problem;
    length = program_words(words, all ? "-build all" : "-build kernel");
    length += program_words(words + length, BASE " " CODES BASE " " OWN BASE " " LIST);
    add_word(words, length, OWN BASE YOURS, "");
    is_building = 1;
    const int result = run_compiler(words);
    is_building = 0;
    file_delete(LIST, 0);
    *is_same = result == 2;
    return !result || *is_same ? NULL : mistake.line ? "The number is the line.\n" : "";
}

void compiler_build(const char *what) {
    const int all = same(what, "all");
    size_t copied = 0;
    int is_same;
    const char *problem = files_problem();
    mistake.line = *mistake.what = 0;
    if (same(what, "undo")) {
        problem = file_unbuild();
        print(problem ? problem : "Done. The RYGAN from the CD starts from now on. Your code is still in " CODE ".\n");
        return;
    }
    if (*what && !all) {
        print("Type build to make a new kernel, build all for all of RYGAN, or build undo to go\n"
              "back to the one from the CD.\n");
        return;
    }
    if (!problem && !file_exists(HOME "start"))
        problem = "All of RYGAN has to be on the disk for that, and there was no room for it.\n";
    if (!problem)
        problem = copy_code(&copied);
    if (!problem && copied) {
        print("RYGAN's code is in the folder " CODE " now. It's your own copy, so change\n"
              "whatever you like. The greeting is at the top of " CODE "kernel/main.c, for\n"
              "example.\n");
        if (!all) {
            print("After that, type build again.\n");
            if (editor_page) {
                editor_open(CODE "kernel/main.c");
                desktop_edit();
            }
            return;
        }
    }
    if (!problem)
        problem = build(all, &is_same);
    if (problem) {
        explain(problem);
        return;
    }
    print(is_same ? "It's exactly the same RYGAN as the one you had, down to the last byte.\n" : "");
    print("Your RYGAN is ready. To start it, type: reboot\n"
          "If it doesn't work, press 2 in the menu. That starts the one from the CD.\n"
          "To go back to that one and stay there, type: build undo\n");
    desktop_terminal();
}
