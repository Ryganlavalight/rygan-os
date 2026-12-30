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
        mistake.line = line;
    }
    for (const char *at = said; *at; at++)
        if (begins(at, is_error) && !*mistake.what)
            memcpy(mistake.what, at + sizeof is_error - 1, strlen(at + sizeof is_error - 1) + 1);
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

// shortcut: programs made of several files need the other command, until RYGAN can build everything that's in a folder
void compiler_try(const char *file, const char *typed) {
    char name[NAME_ROOM];
    const char *problem = compile(file, name, 1);
    if (!problem) {
        program_run(name, typed);
        return;
    }
    print(problem);
    editor_mistake(mistake.file, mistake.line, *mistake.what ? mistake.what
        : *problem ? problem : "That didn't work. The terminal says why.");
}
