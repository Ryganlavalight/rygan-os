// Turns code into programs, in C or in RYGAN's own language, Ry. The compiler is Fabrice Bellard's Tiny C (tinycc.org), a standard
// program that comes with RYGAN, together with musl, the C library. It runs in the terminal, so that's where it says what's wrong with your code.
#include "kernel.h"

static struct {
    char file[NAME_ROOM], what[LINE_SIZE];
    size_t line;                     // or 0 if the compiler didn't say where it is
} mistake;                           // the first one in the code
static char lock;                    // for that. The AI compiles, too, while someone does it in the terminal
volatile int compiler_is_quiet;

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

// How long the ending of a file with code is, or 0 if it's another kind of file. Ry is RYGAN's own language (compiler/ry.c).
size_t compiler_ending(const char *name) {
    return ends_with(name, ".c") ? 2 : ends_with(name, ".ry") ? 3 : 0;
}

// Makes a program from these files, with the name of the first one, but without its folders and the .c or .ry at the end. If it starts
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
    const size_t ending = compiler_ending(file);
    if (!ending || length <= start + ending)
        return "Type compile and the name of a file with code, like: compile hello.ry\n";
    if (!file_exists(file))
        return "There is no file with that name. Type files to see them all.\n";
    length -= start + ending;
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
        return !mistake.line ? ""  // it's in the terminal already why
            : ends_with(mistake.file, ".ry") ? "The number is the line.\n"  // the AI doesn't know Ry, and Ry explains its mistakes itself
            : "The number is the line. The AI explains it if you type: ai explain\n";
    return file_exists(file) ? NULL : "The program can't be saved. The disk may be full.\n";
}

// Tells the AI about the mistake, in case someone asks it.
static void remember(const char *problem) {
    ai_problem(mistake.file, mistake.line, *mistake.what ? mistake.what : problem);
}

#define LESSONS HOME "code/compiler/learn/"  // programs in Ry that explain themselves. Their names start with their numbers

void compiler_learn(const char *number) {
    char name[NAME_ROOM], copy[NAME_ROOM], first[NAME_ROOM] = "";
    const char *problem = files_problem();
    if (!problem && !file_exists(LESSONS "1-hello.ry"))  // the disk is too small for all of RYGAN
        problem = folder_from_cd(LESSONS);
    for (size_t place = 0; !problem && files_next(&place, name);) {
        const char *rest = name + sizeof LESSONS - 1;
        if (!begins(name, LESSONS))
            continue;
        add_word(copy, 0, "learn/", rest);
        if (begins(rest, *number ? number : "1") && rest[*number ? strlen(number) : 1] == '-')
            memcpy(first, copy, sizeof first);
        if (!file_exists(copy))  // what you've changed stays
            problem = file_move(name, copy, 1);
    }
    if (!problem && !*first)
        problem = "There's no lesson with that number. Type learn for the first one.\n";
    if (problem) {
        print(problem);
        return;
    }
    print("The lessons are in the folder learn. This one is ");
    print(first);
    print("\n");
    if (editor_page) {
        editor_open(first);
        desktop_edit();
    }
}

void compiler_run(const char *files) {
    char name[NAME_ROOM];
    HOLD(lock);
    const char *problem = compile(files, name, 0);
    if (problem) {
        remember(problem);
        print(problem);
        return;
    }
    print("Compiled. To start it, type: run ");
    print(name);
    print("\n");
}

// Says why there's no program, and goes to the mistake if it knows where that is.
static void explain(const char *problem) {
    remember(problem);
    print(problem);
    editor_mistake(mistake.file, mistake.line, *mistake.what ? mistake.what
        : *problem ? problem : "That didn't work. The terminal says why.");
}

// shortcut: programs made of several files need the other command, until RYGAN can build everything that's in a folder
void compiler_try(const char *file, const char *typed) {
    char name[NAME_ROOM];
    HOLD(lock);
    const char *problem = compile(file, name, 1);
    if (problem)
        explain(problem);
    else
        program_run(name, typed);
}

int compiler_make(const char *file, struct ai_made *made) {
    char name[NAME_ROOM];
    HOLD(lock);
    compiler_is_quiet = 1;
    const char *problem = compile(file, name, 1);
    compiler_is_quiet = 0;
    const int is_mistake = problem && *mistake.what;
    if (!problem && program_run(name, "") <= 0)
        problem = "";
    if (!problem)
        return MADE;
    problem = is_mistake ? mistake.what : *problem ? problem : "It can't start. The terminal says why.";
    const size_t length = strlen(problem) < sizeof made->problem ? strlen(problem) : sizeof made->problem - 1;
    memcpy(made->problem, problem, length);
    made->problem[length] = 0;
    made->line = is_mistake ? mistake.line : 0;
    return is_mistake ? HAS_MISTAKE : NOT_MADE;
}

#define LIST SETTINGS "files"  // the names of all files with RYGAN's code, for the builder
#define CD   "/my-rygan.iso"   // on the website. Proxmox has a rygan.iso already, and doesn't replace a file that it downloads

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
// new files into the folder `to`, and there, the one that starts RYGAN comes last. A CD is only one file. Returns why there is
// no new RYGAN now, or NULL.
static const char *build(const char *what, const char *to, int *is_same) {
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
    length = add_word(words, 0, "-build", "");
    length = add_word(words, length, what, "");
    length = add_word(words, length, BASE, "");
    length = add_word(words, length, CODES BASE, "");
    length = add_word(words, length, OWN BASE, "");
    length = add_word(words, length, LIST, "");
    add_word(words, length, to, "");
    is_building = 1;
    const int result = run_compiler(words);
    is_building = 0;
    file_delete(LIST, 0);
    *is_same = result == 2;
    return !result || *is_same ? NULL : mistake.line ? "The number is the line.\n" : "";
}

void compiler_build(const char *what) {
    const int cd = same(what, "cd") || same(what, "CD"), all = cd || same(what, "all");
    size_t copied = 0;
    int is_same;
    HOLD(lock);
    const char *problem = files_problem();
    mistake.line = *mistake.what = 0;
    if (same(what, "undo")) {
        problem = file_unbuild();
        print(problem ? problem : "Done. The RYGAN from the CD starts from now on. Your code is still in " CODE ".\n");
        return;
    }
    if (*what && !all) {
        print("Type build to make a new kernel, build all for all of RYGAN, build cd for a CD\n"
              "with all of it, or build undo to go back to the one from the last CD.\n");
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
        problem = cd ? build("cd", "web" CD, &is_same) : build(all ? "all" : "kernel", OWN BASE YOURS, &is_same);
    if (problem) {
        explain(problem);
        return;
    }
    if (cd) {
        print("Your CD is ready, with your code on it. It's the file web" CD ".\n");
        problem = network_problem();
        if (problem) {
            print(problem);
            return;
        }
        print("Everyone on your network can download it, until you delete that file:\n");
        network_print_website();
        print(CD "\n");
        return;
    }
    print(is_same ? "It's exactly the same RYGAN as the one you had, down to the last byte.\n" : "");
    print("Your RYGAN is ready. To start it, type: reboot\n"
          "If it doesn't work, press 2 in the menu. That starts the one from the CD.\n"
          "To go back to that one and stay there, type: build undo\n");
    desktop_terminal();
}
