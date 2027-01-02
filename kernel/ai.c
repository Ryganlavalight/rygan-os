// RYGAN's side of the app with the AI. The app itself is a program (programs/ai.c), and the AI runs on a computer in your home. This
// keeps the app away from the internet and from your files, and turns the code that the AI writes into programs.
#include "program.h"

#define KEPT       SETTINGS "ai"  // where the AI is, and which one
#define MOST_KEPT  1024
#define CODE_ROOM  (64 << 10)
#define LINES      15             // the AI gets to see so many lines before the one with the mistake, and after it
#define MOST_SHOWN 6000           // and not more than so many bytes of all of them

static char lock;                 // for the problem, which comes from any job
static struct {
    char file[NAME_ROOM], what[LINE_SIZE];
    size_t line;
} problem;

void ai_start(void) {
    if (files_problem() || file_exists(KEPT))
        return;                   // if someone has removed the app, it stays away
    if (!file_exists(AI PROGRAM_ENDING))
        programs_start(AI PROGRAM_ENDING);
    file_save(KEPT, "\n", 1);
}

static void copy(char *to, size_t room, const char *from) {
    size_t length = 0;
    for (; from[length] && from[length] != '\n' && length < room - 1; length++)
        to[length] = from[length];
    to[length] = 0;
}

static void join(char to[NAME_ROOM], const char *name, const char *ending) {
    memcpy(to, name, strlen(name));
    memcpy(to + strlen(name), ending, strlen(ending) + 1);
}

void ai_problem(const char *file, size_t line, const char *what) {
    HOLD(lock);
    copy(problem.file, sizeof problem.file, line ? file : "");
    copy(problem.what, sizeof problem.what, what);
    problem.line = line;
}

void ai_crash(const char *program, const char *what) {
    char file[NAME_ROOM], text[LINE_SIZE];
    join(file, program, ".c");    // there is room, because the ending of a program is longer
    join(text, program, " crashed. ");
    memcpy(text + strlen(text), what, strlen(what) + 1);
    ai_problem("", 0, text);
    HOLD(lock);
    if (file_exists(file))
        memcpy(problem.file, file, sizeof file);
}

static size_t add(char *to, size_t at, size_t room, const char *text, size_t length) {
    length = length < room - 1 - at ? length : room - 1 - at;
    memcpy(to + at, text, length);
    to[at + length] = 0;
    return at + length;
}

// Writes down what went wrong, and behind that the code around it.
static size_t tell(char *to, size_t room) {
    HOLD(lock);
    char number[21] = { 0 };
    size_t at = 0, size = 0;
    if (!room || !*problem.what)
        return 0;
    if (problem.line) {
        const char *start = digits(number + 20, problem.line, 10);
        at = add(to, at, room, problem.file, strlen(problem.file));
        at = add(to, at, room, ", line ", 7);
        at = add(to, at, room, start, strlen(start));
        at = add(to, at, room, ": ", 2);
    }
    at = add(to, at, room, problem.what, strlen(problem.what));
    if (!*problem.file || !file_exists(problem.file))
        return at;
    file_load(problem.file, NULL, 0, &size);
    const size_t block = (size / SECTOR + 1) * SECTOR;
    char *text = size < CODE_ROOM ? memory_take(block) : NULL;
    if (text && !file_load(problem.file, text, block, &size)) {
        const size_t first = problem.line > LINES ? problem.line - LINES : 1;
        const char *start = text;
        for (size_t line = 1; line < first && *start; start++)
            line += *start == '\n';
        size_t length = 0, lines = 0;
        while (start[length] && length < MOST_SHOWN && (!problem.line || lines <= 2 * LINES))
            lines += start[length++] == '\n';
        at = add(to, at, room, "\n\n```c\n", 7);
        at = add(to, at, room, start, length);
        at = add(to, at, room, "\n```", 4);
    }
    if (text)
        memory_give_back(text);
    return at;
}

// Finds a name that no file and no program has yet, like calculator-2. Returns 0 if there is none.
static int find_name(char name[NAME_ROOM], const char *wish) {
    char file[NAME_ROOM], program[NAME_ROOM], number[8] = { 0 };
    size_t length = 0;
    for (const char *c = wish; *c; c++)
        if ((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || (*c == '-' && length))
            name[length++] = *c;
    name[length] = 0;
    if (!length)
        join(name, "app", ""), length = 3;
    for (int i = 2; i < 100; i++) {
        join(file, name, ".c");
        join(program, name, PROGRAM_ENDING);
        if (!same(name, AI) && !file_exists(file) && !file_exists(program))
            return 1;
        name[length] = '-';
        join(name + length + 1, digits(number + 7, i, 10), "");
    }
    return 0;
}

static uint64_t make(struct program *p, uint64_t code, uint64_t size, struct ai_made *to) {
    if (size > CODE_ROOM || !program_owns(p, code, size) || !program_owns(p, (uint64_t)to, sizeof *to))
        program_end(NOT_ITS_MEMORY);
    char *name = p->made, file[NAME_ROOM];
    const char *why = NULL;
    to->name[sizeof to->name - 1] = 0;
    if ((!to->again || !*name) && !find_name(name, to->name))
        why = "There are too many programs with that name already.\n";
    memset(to, 0, sizeof *to);
    join(file, name, ".c");
    why = why ? why : file_save(file, (const char *)code, size);
    if (why) {
        *name = 0;
        copy(to->problem, sizeof to->problem, why);
        return NOT_MADE;
    }
    copy(to->name, sizeof to->name, name);
    ai_problem("", 0, "");
    const int result = compiler_make(file, to);
    if (result != MADE)
        ai_problem(file, to->line, to->problem);
    return result;
}

// What's in that file now, because someone may have changed it since.
static uint64_t give_code(struct program *p, char *to, size_t room) {
    char file[NAME_ROOM];
    size_t size = 0;
    if (!program_owns(p, (uint64_t)to, room))
        program_end(NOT_ITS_MEMORY);
    join(file, p->made, ".c");
    if (*p->made)
        file_load(file, NULL, 0, &size);
    char *text = size && size <= room ? memory_take((size + SECTOR - 1) / SECTOR * SECTOR) : NULL;
    if (!text || file_load(file, text, (size + SECTOR - 1) / SECTOR * SECTOR, &size) || size > room)
        size = 0;
    if (size)
        memcpy(to, text, size);
    if (text)
        memory_give_back(text);
    return size;
}

// The settings of the app.
static uint64_t give_kept(struct program *p, char *to, size_t room) {
    char kept[2 * SECTOR];
    size_t size;
    if (!program_owns(p, (uint64_t)to, room))
        program_end(NOT_ITS_MEMORY);
    if (file_load(KEPT, kept, sizeof kept, &size))
        return 0;
    size = size < room ? size : room;
    memcpy(to, kept, size);
    return size;
}

uint64_t ai_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c) {
    switch (what) {
    case ASK_FETCH: case ASK_FETCHED: case ASK_MORE: case ASK_COPY:
        return browser_asks(p, number, what, a, b, c);
    case ASK_KEPT:
        return give_kept(p, (char *)b, c);
    case ASK_KEEP:
        if (c > MOST_KEPT || !program_owns(p, b, c))
            program_end(NOT_ITS_MEMORY);
        file_save(KEPT, (const char *)b, c);
        return 0;
    case ASK_MAKE:
        return make(p, a, b, (struct ai_made *)c);
    case ASK_CODE:
        return give_code(p, (char *)a, b);
    case ASK_PROBLEM:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        return tell((char *)a, b);
    default:
        program_end(UNKNOWN_WISH);
    }
}
