// Turns C code into programs. The compiler is Fabrice Bellard's Tiny C (tinycc.org), a standard program that comes from RYGAN's
// CD, together with musl, the C library. It runs in the terminal, so that's where it says what's wrong with your code.
#include "kernel.h"

#define FOLDER "compiler/"

void compiler_run(const char *files) {
    char file[NAME_ROOM] = "", name[NAME_ROOM] = "", words[WORDS_ROOM] = "";
    size_t length = 0, start = 0;
    for (; files[length] && files[length] != ' ' && length < NAME_ROOM - sizeof PROGRAM_ENDING; length++) {
        file[length] = files[length];
        if (files[length] == '/')
            start = length + 1;
    }
    if (length < start + 3 || files[length - 2] != '.' || files[length - 1] != 'c') {
        print("Type compile and the name of a file with C code, like: compile hello.c\n");
        return;
    }
    if (!file_exists(file)) {
        print("There is no file with that name. Type files to see them all.\n");
        return;
    }
    // Without RYGAN's CD, the compiler that's on the disk already will do.
    const char *problem = cd_is_ours() || !file_exists(FOLDER "tcc") ? folder_from_cd(FOLDER) : NULL;
    if (problem) {
        print(problem);
        return;
    }

    // The program gets the name of the first file, without its folders and the .c at the end.
    length -= start + 2;
    memcpy(name, file + start, length);
    memcpy(name + length, PROGRAM_ENDING, sizeof PROGRAM_ENDING);
    size_t at = program_words(words, "-static -Wall " FOLDER "lib/start.o -o");
    memcpy(words + at, name, strlen(name));
    program_words(words + at + strlen(name) + 1, files);
    int result = program_compiler(FOLDER "tcc", words);
    if (result > 0) {
        print("The number is the line. The mistake may also be at the end of the line before.\n");
    } else if (!result && !file_exists(name)) {
        print("The program can't be saved. The disk may be full.\n");
    } else if (!result) {
        name[length] = 0;
        print("Compiled. To start it, type: run ");
        print(name);
        print("\n");
    }
}
