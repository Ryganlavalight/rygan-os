// Builds RYGAN from its code, on RYGAN itself or on Linux. This is one program together with the compiler, Fabrice Bellard's
// Tiny C, because it compiles almost 2,000 files, and starting a program for each of them would take much longer. All of that
// happens in memory. Only what's done goes to the disk, and only if it's different from what's there already.
//
// tcc -build all VERSION CODE HOME LIST TO      builds everything
// tcc -build kernel VERSION CODE HOME LIST TO   builds only the kernel. The rest stays as it is
//
// CODE is the folder with our own code, and the file LIST has the names of all files in there. HOME is the folder of the
// version that they come from, with libraries.tar, which has the code that others wrote. The new files go to the folder TO.
#define _GNU_SOURCE
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// The files in memory. Tiny C can work with them like with any other file.
#define MEMORY "memory/"     // their names start with this
#define NEW    MEMORY "new/" // and what's done is in here
#define MOST   4096          // how many there can be
#define FIRST  1000          // open files in memory have numbers from here on

static struct thing {
    char *name, *data;
    size_t size;
} things[MOST];                    // number 0 isn't in use
static int count;
static uint16_t places[4 * MOST];  // where to look for a name, or 0 if there's nothing

static struct {
    struct thing *file;
    size_t at;
} opened[64];

static _Noreturn void fail(const char *what, const char *name) {
    fprintf(stderr, "%s%s\n", what, name);
    exit(1);
}

static int begins(const char *text, const char *start) {
    return !strncmp(text, start, strlen(start));
}

static int ends(const char *text, const char *end) {
    return strlen(text) >= strlen(end) && !strcmp(text + strlen(text) - strlen(end), end);
}

// Finds a file in memory, or adds an empty one if `is_new` is 1. Returns NULL if there is none.
static struct thing *find(const char *path, int is_new) {
    char name[1024], *end = name;
    unsigned at = 0;
    for (const char *from = path; *from && end < name + sizeof name - 1;)
        if (begins(from, "/../")) {
            while (end > name && *--end != '/')
                ;
            from += 3;
        } else if (begins(from, "/./")) {
            from += 2;
        } else {
            *end++ = *from++;
        }
    *end = 0;
    for (const char *c = name; *c; c++)
        at = at * 31 + *c;
    while (places[at %= 4 * MOST] && strcmp(things[places[at]].name, name))
        at++;
    if (!places[at] && is_new) {
        if (count == MOST - 1)
            fail("There are too many files in memory: ", name);
        places[at] = ++count;
        things[count].name = strdup(name);
    }
    return places[at] ? &things[places[at]] : NULL;
}

static int memory_open(const char *name, int how, ...) {
    va_list more;
    va_start(more, how);
    const int mode = how & O_CREAT ? va_arg(more, int) : 0;
    va_end(more);
    if (!begins(name, MEMORY))
        return open(name, how, mode);
    struct thing *file = find(name, how & O_CREAT);
    int number = 0;
    while (opened[number].file)
        if (++number == sizeof opened / sizeof *opened)
            fail("Too many files are open: ", name);
    opened[number].file = file;
    opened[number].at = 0;
    return file ? FIRST + number : -1;
}

static ssize_t memory_read(int number, void *to, size_t size) {
    if (number < FIRST)
        return read(number, to, size);
    const struct thing *file = opened[number - FIRST].file;
    size_t *at = &opened[number - FIRST].at, left = *at < file->size ? file->size - *at : 0;
    size = size < left ? size : left;
    memcpy(to, file->data + *at, size);
    *at += size;
    return size;
}

static off_t memory_lseek(int number, off_t at, int from) {
    if (number < FIRST)
        return lseek(number, at, from);
    return opened[number - FIRST].at = at + (from == SEEK_END ? opened[number - FIRST].file->size
                                             : from == SEEK_CUR ? opened[number - FIRST].at : 0);
}

static int memory_close(int number) {
    if (number < FIRST)
        return close(number);
    opened[number - FIRST].file = NULL;
    return 0;
}

static FILE *memory_fdopen(int number, const char *how) {
    if (number < FIRST)
        return fdopen(number, how);
    struct thing *file = opened[number - FIRST].file;
    memory_close(number);
    return open_memstream(&file->data, &file->size);
}

#define open   memory_open
#define read   memory_read
#define lseek  memory_lseek
#define close  memory_close
#define fdopen memory_fdopen
#define main   compiler_main
#include "tcc.c"
#undef main
#undef malloc   // Tiny C has its own ones, and doesn't want anybody to take these by accident
#undef realloc
#undef free
#undef strdup

static const char *base, *code, *home, *to;  // base is the version that all of this comes from
static const char *parts;                    // the folder with the compiler's headers and libraries
static char **list;                          // the names of the files with our own code
static size_t listed;

static const char *join(const char *folder, const char *name) {
    char *path = malloc(strlen(folder) + strlen(name) + 2);
    sprintf(path, "%s/%s", folder, name);
    return path;
}

// Reads a whole file. Returns NULL if there is none.
static char *read_file(const char *name, size_t *size) {
    static const char no_memory[] = "There isn't enough memory for ";
    const int number = open(name, O_RDONLY);
    if (number < 0) {
        if (errno == ENOMEM)
            fail(no_memory, name);
        return NULL;
    }
    *size = lseek(number, 0, SEEK_END);
    char *data = malloc(*size + 1);
    lseek(number, 0, SEEK_SET);
    if (!data || full_read(number, data, *size) != (ssize_t)*size)
        fail(no_memory, name);
    close(number);
    data[*size] = 0;
    return data;
}

// Puts all files from a .tar file into the memory. There, each file has 512 bytes with its name and its size in front of it.
static void unpack(const char *name) {
    enum { BLOCK = 512, SIZE = 124, KIND = 156, FOLDER = 345 };
    char path[300];
    size_t left, size;
    char *at = read_file(name, &left);
    if (!at)
        fail("This file is missing: ", name);
    for (; left >= BLOCK && *at; at += size, left -= size) {
        size = strtoul(at + SIZE, NULL, 8);
        if (size > left - BLOCK)
            fail("This file is damaged: ", name);
        snprintf(path, sizeof path, MEMORY "%.155s%s%.100s", at + FOLDER, at[FOLDER] ? "/" : "", at);
        if (at[KIND] == '0') {
            struct thing *file = find(path, 1);
            file->data = at + BLOCK;
            file->size = size;
        }
        size = (BLOCK + size + BLOCK - 1) / BLOCK * BLOCK;
        size = size < left ? size : left;
    }
}

static int in_order(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// Reads the names of our own files, one in each line. They get sorted, so that the same code always gives the same RYGAN.
static void read_list(const char *name) {
    size_t size;
    char *names = read_file(name, &size);
    if (!names)
        fail("This file is missing: ", name);
    for (char *line = strtok(names, "\n"); line; line = strtok(NULL, "\n")) {
        list = realloc(list, (listed + 1) * sizeof *list);
        list[listed++] = line;
    }
    qsort(list, listed, sizeof *list, in_order);
}

// For our own code. Calling a function that doesn't exist is a mistake here. Otherwise it would be one at the end, when there
// are no lines.
#define OURS "-Werror=implicit-function-declaration "

// Gets the compiler ready to make an object file or a program.
static TCCState *start(const char *options, int kind) {
    TCCState *s = tcc_new();
    tcc_set_lib_path(s, parts);
    if (tcc_set_options(s, "-static") < 0 || tcc_set_options(s, options) < 0 || tcc_set_output_type(s, kind) < 0)
        exit(1);
    return s;
}

// The compiler says what's wrong if one of these doesn't work.
static void add(TCCState *s, const char *file) {
    if (tcc_add_file(s, file) < 0)
        exit(1);
}

static void finish(TCCState *s, const char *file) {
    if (tcc_output_file(s, file) < 0)
        exit(1);
    tcc_delete(s);
}

static void compile(const char *file, const char *options, const char *result) {
    TCCState *s = start(options, TCC_OUTPUT_OBJ);
    add(s, file);
    finish(s, result);
}

// Adds our own files that are in this folder and have names with this end.
static void add_ours(TCCState *s, const char *folder, const char *end) {
    const char *path = join(code, folder);
    for (size_t i = 0; i < listed; i++)
        if (begins(list[i], path) && ends(list[i], end)) {
            s->warn_none = ends(list[i], "/engine.c");  // that includes QuickJS, and the compiler misunderstands some of it
            add(s, list[i]);
        }
}

static void write_number(FILE *file, uint32_t number) {  // the format wants the big end first
    for (int shift = 24; shift >= 0; shift -= 8)
        fputc(number >> shift, file);
}

// Compiles everything in a folder in memory and makes a library of it, in the format of the command ar: first a list of what's
// in there and where, and then the object files.
static void library(const char *folder, const char *options, const char *result) {
    static const char part[] = MEMORY "part.o", head[] = "%-16.15s%-12d%-6d%-6d%-8o%-10zu`\n";
    char *names = NULL, *files = NULL;
    size_t names_size, files_size, *starts = NULL, found = 0;
    FILE *to_names = open_memstream(&names, &names_size), *to_files = open_memstream(&files, &files_size);
    for (int i = 1, last = count; i <= last; i++) {
        const char *name = things[i].name;
        if (!begins(name, folder) || !(ends(name, ".c") || ends(name, ".s") || ends(name, ".S"))
            || ends(name, "/quickjs.c"))  // browser/engine.c includes that one
            continue;
        compile(name, options, part);
        struct thing *object = find(part, 0);
        const Elf64_Ehdr *top = (const Elf64_Ehdr *)object->data;
        const Elf64_Shdr *sections = (const Elf64_Shdr *)(object->data + top->e_shoff), *symbols = sections;
        while (symbols->sh_type != SHT_SYMTAB)
            symbols++;
        const Elf64_Sym *symbol = (const Elf64_Sym *)(object->data + symbols->sh_offset);
        const char *texts = object->data + sections[symbols->sh_link].sh_offset;
        for (size_t n = symbols->sh_size / sizeof *symbol; n--; symbol++)
            if (symbol->st_shndx != SHN_UNDEF && ELF64_ST_BIND(symbol->st_info) != STB_LOCAL) {
                fwrite(texts + symbol->st_name, 1, strlen(texts + symbol->st_name) + 1, to_names);
                starts = realloc(starts, (found + 1) * sizeof *starts);
                starts[found++] = ftell(to_files);
            }
        fprintf(to_files, head, strrchr(name, '/') + 1, 0, 0, 0, 0644, object->size);
        fwrite(object->data, 1, object->size, to_files);
        if (object->size % 2)
            fputc('\n', to_files);  // each file starts at an even place
        free(object->data);
    }
    if (ftell(to_names) % 2)
        fputc(0, to_names);
    fclose(to_names);
    fclose(to_files);

    struct thing *library = find(result, 1);
    FILE *all = open_memstream(&library->data, &library->size);
    const size_t list_size = 4 + 4 * found + names_size;
    fputs("!<arch>\n", all);
    fprintf(all, head, "/", 0, 0, 0, 0, list_size);
    write_number(all, found);
    for (size_t i = 0; i < found; i++)
        write_number(all, 8 + 60 + list_size + starts[i]);
    fwrite(names, 1, names_size, all);
    fwrite(files, 1, files_size, all);
    fclose(all);
    free(names);
    free(files);
    free(starts);
}

// The bootloader puts the kernel where it belongs, so it's an ordinary program that starts in the top 2 GB.
static void build_kernel(const char *result) {
    TCCState *s = start(OURS "-nostdlib -mno-sse -fno-asynchronous-unwind-tables -Wl,-Ttext=0xffffffff80000000 -Wl,-e,start "
                        "-Wl,-z,noexecstack", TCC_OUTPUT_EXE);
    char text[40];
    snprintf(text, sizeof text, "\"%s\"", base);
    tcc_define_symbol(s, "BASE", text);
    add_ours(s, "kernel/", ".c");
    add(s, join(parts, "lib/bearssl.a"));
    add(s, join(parts, "lib/libtcc1.a"));
    finish(s, result);
}

// These options make a file that is just what goes into the memory, and nothing else.
#define FLAT OURS "-nostdlib -fno-asynchronous-unwind-tables -Wl,-oformat=binary -Wl,-section-alignment=10 -Wl,-z,noexecstack "

static void check_size(const struct thing *start) {
    if (start->size > 0x90000 - 0x7c00)  // see boot.ld
        fail("This RYGAN is too big for the bootloader.", "");
}

// Makes the file that starts RYGAN: the bootloader, the programs that are always there, and the kernel.
static void build_start(void) {
    const char *folder = join(code, "programs/");
    char *programs = NULL;
    size_t size;
    FILE *all = open_memstream(&programs, &size);
    for (size_t i = 0; i < listed; i++)
        if (begins(list[i], folder) && ends(list[i], ".c")) {
            char *name = strdup(list[i] + strlen(folder));
            name[strlen(name) - 2] = 0;
            TCCState *s = start(FLAT "-Wl,-Ttext=410000", TCC_OUTPUT_EXE);
            add(s, list[i]);
            add(s, join(parts, "lib/libtcc1.a"));
            finish(s, join(MEMORY "start", name));
            fprintf(all, "X(%s) ", name);
        }
    fclose(all);
    build_kernel(MEMORY "start/rygan");
    TCCState *s = start(FLAT "-Wl,-Ttext=7c00 -I" MEMORY "start", TCC_OUTPUT_EXE);
    tcc_define_symbol(s, "PROGRAMS(X)", programs);
    add(s, join(code, "bootloader/disk.S"));
    add(s, join(code, "bootloader/boot.S"));
    add(s, join(code, "bootloader/main.c"));
    finish(s, NEW "start");
    check_size(find(NEW "start", 0));
}

// Puts a new kernel behind the bootloader that's there already. That's your own one if you have built it before.
static void replace_kernel(void) {
    enum { KERNEL_AT = 520 };  // these bytes say where the kernel starts in that file, see boot.S
    struct thing *kernel = find(MEMORY "start/rygan", 1), *result = find(NEW "start", 1);
    char *old = read_file(join(to, "start"), &result->size);
    uint32_t at;
    if (!old)
        old = read_file(join(home, "start"), &result->size);
    if (!old || result->size < KERNEL_AT + sizeof at)
        fail("This file is missing or damaged: ", join(home, "start"));
    memcpy(&at, old + KERNEL_AT, sizeof at);
    if (at > result->size)
        fail("This file is damaged: ", join(home, "start"));
    size_t unused;
    parts = join(read_file(join(to, "compiler/lib/bearssl.a"), &unused) ? to : home, "compiler");
    build_kernel(kernel->name);
    result->data = realloc(old, at + kernel->size);
    memcpy(result->data + at, kernel->data, kernel->size);
    result->size = at + kernel->size;
    check_size(result);
}

static void say(const char *what) {
    static int number;
    printf("%d of 6: %s\n", ++number, what);
    fflush(stdout);
}

static void build_all(void) {
    unpack(join(home, "libraries.tar"));
    parts = NEW "compiler";
    for (size_t i = 0; i < listed; i++)
        if (begins(list[i], join(code, "programs/")) && ends(list[i], ".h")) {  // what programs can ask RYGAN for
            struct thing *header = find(join(NEW "compiler/include", strrchr(list[i], '/') + 1), 1);
            header->data = read_file(list[i], &header->size);
        }

    say("the C library, which most programs use");
#define MUSL MEMORY "musl/"
#define FOR_MUSL "-w -nostdinc -D_XOPEN_SOURCE=700 -I" MUSL "arch/x86_64 -I" MUSL "arch/generic -I" MUSL "obj/src/internal -I" \
    MUSL "src/include -I" MUSL "src/internal -I" MUSL "obj/include -I" MUSL "include"
    library(MUSL "src/", FOR_MUSL, NEW "compiler/lib/libc.a");
    library(MEMORY "nothing/", "", NEW "compiler/lib/libm.a");  // what others have in here is in libc.a, too
    compile(MUSL "crt/crt1.c", FOR_MUSL " -DCRT", NEW "compiler/lib/crt1.o");
    compile(MUSL "crt/x86_64/crti.s", "", NEW "compiler/lib/crti.o");
    compile(MUSL "crt/x86_64/crtn.s", "", NEW "compiler/lib/crtn.o");

    say("the compiler");
    library(MEMORY "tcc/lib/", "-I" MEMORY "tcc", NEW "compiler/lib/libtcc1.a");
    compile(join(code, "compiler/start.c"), "", NEW "compiler/lib/start.o");
    TCCState *s = start("-I" MEMORY "tcc", TCC_OUTPUT_EXE);
    tcc_add_include_path(s, join(code, "compiler"));  // for config.h
    add(s, join(code, "compiler/build.c"));
    finish(s, NEW "compiler/tcc");

    say("the encryption");
    library(MEMORY "bearssl/src/", "-I" MEMORY "bearssl/src -I" MEMORY "bearssl/inc -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_RDRAND=0 "
        "-DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_INT128=0 -DBR_UMUL128=0", NEW "compiler/lib/bearssl.a");

    say("the kernel and the bootloader");
    build_start();

    say("what the browser needs for scripts, pictures and fonts");
    // shortcut: Tiny C has no numbers with 128 bits. Only Temporal needs them, the newest way for scripts to calculate with
    // dates, so this browser doesn't offer that (browser/script.c). Teach Tiny C such numbers when websites can't do without
#define FOR_SCRIPTS "-DCONFIG_VERSION=\\\"\\\" \"-D_BitInt(bits)=long long\" -I" MEMORY "quickjs "
    library(MEMORY "quickjs/", FOR_SCRIPTS "-w -D_GNU_SOURCE -DCONFIG_TEMPORAL_INTL", MEMORY "quickjs.a");
    library(MEMORY "webp/", "-I" MEMORY "webp", MEMORY "webp.a");
    library(MEMORY "brotli/", "-I" MEMORY "brotli/c/include", MEMORY "brotli.a");

    say("the browser");
    s = start(OURS FOR_SCRIPTS "-DSTBI_NO_SIMD -I" MEMORY "stb -I" MEMORY "webp/src -I" MEMORY "brotli/c/include -I" MEMORY
              "bearssl/inc -I" MEMORY "fonts", TCC_OUTPUT_EXE);
    tcc_add_include_path(s, join(code, "browser"));  // for what files.S puts into it
    add_ours(s, "browser/", ".c");
    add_ours(s, "browser/", ".S");
    add(s, MEMORY "quickjs.a");
    add(s, MEMORY "webp.a");
    add(s, MEMORY "brotli.a");
    add(s, NEW "compiler/lib/bearssl.a");
    finish(s, NEW "browser");
}

// Writes what's new to the disk. The file that starts RYGAN comes last, so that everything else is there when it's done.
static int save(void) {
    int changed = 0, same = 0;
    for (int round = 0; round < 2; round++)
        for (int i = 1; i <= count; i++) {
            const struct thing *file = &things[i];
            if (!begins(file->name, NEW) || round != !strcmp(file->name, NEW "start"))
                continue;
            const char *name = join(to, file->name + sizeof NEW - 1);
            size_t size;
            char *old = read_file(name, &size);
            const int is_same = old && size == file->size && !memcmp(old, file->data, size);
            free(old);
            same += is_same;
            changed += !is_same;
            if (is_same)
                continue;
            const int number = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0755);
            if (number < 0 || write(number, file->data, file->size) != (ssize_t)file->size || close(number))
                fail("This file can't be written, the disk may be full: ", name);
        }
    if (same && changed + same > 1)
        printf("%d files are new or different, and %d are the same as before.\n", changed, same);
    return changed;
}

int main(int argc, char **argv) {
    if (argc != 8 || strcmp(argv[1], "-build"))
        return compiler_main(argc, argv);
    base = argv[3];
    code = argv[4];
    home = argv[5];
    read_list(argv[6]);
    to = argv[7];
    if (!strcmp(argv[2], "all"))
        build_all();
    else
        replace_kernel();
    return save() ? 0 : 2;  // 2 means that there's nothing new
}
