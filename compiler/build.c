// Builds RYGAN from its code, on RYGAN itself or on Linux. This is one program together with the compiler, Fabrice Bellard's
// Tiny C, because it compiles almost 2,000 files, and starting a program for each of them would take much longer. All of that
// happens in memory. Only what's done goes to the disk, and only if it's different from what's there already.
//
// It also turns programs in RYGAN's own language, Ry, into C code (ry.c) before Tiny C gets them.
//
// tcc -build all VERSION CODE HOME LIST TO      builds everything
// tcc -build kernel VERSION CODE HOME LIST TO   builds only the kernel. The rest stays as it is
// tcc -build cd VERSION CODE HOME LIST TO       builds everything, and TO is the file for a CD with all of it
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
#include <time.h>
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

static const char *base, *code, *home, *to;  // base is the version that all of this comes from, or NULL if it's for a CD
static const char *parts;                    // the folder with the compiler's headers and libraries
static char **list;                          // the names of the files with our own code
static size_t listed;
static char *libraries;                      // what's in libraries.tar
static size_t libraries_size;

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

// Puts all files from libraries.tar into the memory. There, each file has 512 bytes with its name and its size in front of it.
static void unpack(void) {
    enum { BLOCK = 512, SIZE = 124, KIND = 156, FOLDER = 345 };
    const char *name = join(home, "libraries.tar");
    char path[300], *at = libraries = read_file(name, &libraries_size);
    if (!at)
        fail("This file is missing: ", name);
    for (size_t left = libraries_size, size; left >= BLOCK && *at; at += size, left -= size) {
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
    if (base) {
        char text[40];
        snprintf(text, sizeof text, "\"%s\"", base);
        tcc_define_symbol(s, "BASE", text);
    }
    add_ours(s, "kernel/", ".c");
    add(s, join(parts, "lib/bearssl.a"));
    add(s, join(parts, "lib/libtcc1.a"));
    finish(s, result);
}

// These options make a file that is just what goes into the memory, and nothing else.
#define FLAT OURS "-nostdlib -fno-asynchronous-unwind-tables -Wl,-oformat=binary -Wl,-section-alignment=10 -Wl,-z,noexecstack "

static void check_size(const struct thing *start) {
    if (start->size > 1440 << 10)  // see boot.ld
        fail("This RYGAN is too big for the bootloader.", "");
}

static char *programs;  // the names of those that are always there, for the bootloader

// Makes the file that starts RYGAN: the bootloader, the programs and the kernel. A CD has other first 512 bytes than a disk.
static void link_start(const char *first, const char *result) {
    TCCState *s = start(FLAT "-Wl,-Ttext=7c00 -I" MEMORY "start", TCC_OUTPUT_EXE);
    tcc_define_symbol(s, "PROGRAMS(X)", programs);
    add(s, join(code, first));
    add(s, join(code, "bootloader/boot.S"));
    add(s, join(code, "bootloader/main.c"));
    finish(s, result);
    check_size(find(result, 0));
}

static void build_start(void) {
    const char *folder = join(code, "programs/");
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
    link_start("bootloader/disk.S", NEW "start");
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
    printf("%d of %d: %s\n", ++number, base ? 7 : 8, what);
    fflush(stdout);
}

static void build_all(void) {
    unpack();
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
    add(s, join(code, "compiler/ry.c"));
    finish(s, NEW "compiler/tcc");

    say("the encryption");
    library(MEMORY "bearssl/src/", "-I" MEMORY "bearssl/src -I" MEMORY "bearssl/inc -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_RDRAND=0 "
        "-DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_INT128=0 -DBR_UMUL128=0", NEW "compiler/lib/bearssl.a");

    say("the kernel and the bootloader");
    build_start();

    say("the player for songs");
    s = start(OURS "-I" MEMORY "songs", TCC_OUTPUT_EXE);
    add_ours(s, "player/", ".c");
    finish(s, NEW "player");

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
        printf("New or different files: %d of %d\n", changed, changed + same);
    return changed;
}

// The CD. Two old rules say what has to be on one: ISO 9660 says how to find a file, and El Torito where the BIOS finds a
// bootloader. Ours has two files. One starts RYGAN, and the BIOS thinks that it's a floppy disk. The other one is a whole disk
// in RYGAN's own format (kernel/files.c), with the folder that RYGAN copies to its own disk. Between them is another floppy disk,
// for PCs with UEFI. If all of this goes to a USB stick, the first 512 bytes say where that one is.
#define BLOCK 2048  // a CD works in these. Every file starts with a new one

static struct {
    char name[104];
    uint64_t size, start, changed;
} entries[4096];                      // the list of files on that disk
static const char *contents[4096];
static uint32_t entry_count, blocks;  // how many blocks the disk has

static void put(const char *folder, const char *name, const char *data, size_t size) {
    const char *path = join(folder, name);
    if (strlen(path) >= sizeof entries->name || entry_count == sizeof entries / sizeof *entries)
        fail("This file has no room in the list on the CD: ", path);
    strcpy(entries[entry_count].name, path);
    entries[entry_count].size = size;
    entries[entry_count].start = blocks * (BLOCK / 512);
    entries[entry_count].changed = time(NULL);
    contents[entry_count++] = data;
    blocks += (size + BLOCK - 1) / BLOCK;
}

// Writes this with zeros behind it, up to a whole block or whatever else its size has to be.
static void write_whole(FILE *file, const void *data, size_t size, size_t whole) {
    fwrite(data, 1, size, file);
    for (; size % whole; size++)
        fputc(0, file);
}

static void both(uint8_t *at, uint32_t number, int size) {  // a CD has its numbers twice, also with the big end first
    for (int i = 0; i < size; i++)
        at[i] = at[2 * size - 1 - i] = number >> 8 * i;
}

// Adds a file or a folder to the list of the CD.
static uint8_t *cd_entry(uint8_t *at, const char *name, int length, uint32_t block, uint32_t size, int is_folder) {
    at[0] = (33 + length + 1) / 2 * 2;
    both(at + 2, block, 4);
    both(at + 10, size, 4);
    at[25] = is_folder ? 2 : 0;
    both(at + 28, 1, 2);
    at[32] = length;
    memcpy(at + 33, name, length);
    return at + *at;
}

// Finds the version in the code. It's also the name of the folder, so the kernel in there has to agree.
static const char *read_version(void) {
    static const char define[] = "#define VERSION \"";
    const char *name = join(code, "kernel/kernel.h");
    const struct thing *kernel = find(MEMORY "start/rygan", 0);
    size_t size;
    for (char *at = read_file(name, &size);;) {
        at = at ? strstr(at, define) : NULL;
        if (!at)
            fail("The version has to be in this file, like this: #define VERSION \"3.0\": ", name);
        const char *version = at += sizeof define - 1;
        at += strcspn(at, "\"");
        if (*at)
            *at++ = 0;
        const char *path = join(join("rygan", version), "start");
        if (memmem(kernel->data, kernel->size, path, strlen(path) + 1))
            return version;
    }
}

static void link_flat(const char *options, const char *one, const char *two, const char *result) {
    TCCState *s = start(options, TCC_OUTPUT_EXE);
    tcc_define_symbol(s, "PROGRAMS(X)", programs);
    add(s, join(code, one));
    if (two)
        add(s, join(code, two));
    finish(s, result);
}

static void build_cd(void) {
    enum { VOLUME = 16, STARTS, END, PATHS, BIG_PATHS, FOLDER, CATALOG, FILES };  // what's in the first blocks
    enum { FLOPPY = 1440 << 10, EFI = FILES + FLOPPY / BLOCK, DISK = EFI + FLOPPY / BLOCK, LIST = 1 + sizeof entries / BLOCK };
    static const char label[112] =
        "This disk belongs to the operating system RYGAN and has files on it, version 2.\n";
    static uint8_t top[FILES][BLOCK], disk[BLOCK];
    say("the CD");
    link_start("bootloader/cd.S", MEMORY "cd");
    link_flat(FLAT "-Wl,-Ttext=0 -I" MEMORY "start", "bootloader/efi.S", "bootloader/efi.c", MEMORY "start/boot.efi");
    link_flat(FLAT "-Wl,-Ttext=0 -I" MEMORY "start", "bootloader/fat.S", NULL, MEMORY "efi");
    link_flat(FLAT "-Wl,-Ttext=7c00", "bootloader/stick.S", NULL, MEMORY "stick");

    const char *folder = join("rygan", read_version());
    blocks = LIST;
    for (int i = 1; i <= count; i++)
        if (begins(things[i].name, NEW))
            put(folder, things[i].name + sizeof NEW - 1, things[i].data, things[i].size);
    for (size_t i = 0; i < listed; i++) {
        size_t size;
        const char *text = read_file(list[i], &size);
        if (!text)
            fail("This file can't be read: ", list[i]);
        put(join(folder, "code"), list[i] + strlen(code) + 1, text, size);
    }
    put(folder, "libraries.tar", libraries, libraries_size);
    size_t size;
    const char *system = read_file(join(home, "linux.tar"), &size);
    if (!system)
        fail("This file is missing: ", join(home, "linux.tar"));
    put(folder, "linux.tar", system, size);
    memcpy(disk + 384, label, sizeof label);
    disk[496] = BLOCK / 512;  // where the list is

    uint8_t *volume = top[VOLUME], *paths = top[PATHS], *big_paths = top[BIG_PATHS], *catalog = top[CATALOG];
    memset(volume, ' ', 813);
    memcpy(volume, "\1CD001\1", 8);
    memcpy(volume + 40, "RYGAN", 5);
    memset(volume + 72, 0, 190 - 72);
    both(volume + 80, DISK + blocks, 4);
    both(volume + 120, 1, 2);
    both(volume + 124, 1, 2);
    both(volume + 128, BLOCK, 2);
    both(volume + 132, 10, 4);  // the size of the list of folders. It only has the main one
    volume[140] = PATHS;
    volume[151] = BIG_PATHS;
    cd_entry(volume + 156, "", 1, FOLDER, BLOCK, 1);
    for (int i = 813; i < 881; i++)
        volume[i] = (i - 813) % 17 < 16 ? '0' : 0;  // four dates that we leave open
    volume[881] = 1;
    memcpy(top[STARTS], "\0CD001\1EL TORITO SPECIFICATION", 30);
    top[STARTS][71] = CATALOG;
    memcpy(top[END], "\377CD001\1", 7);
    paths[0] = big_paths[0] = 1;
    paths[2] = big_paths[5] = FOLDER;
    paths[6] = big_paths[7] = 1;
    uint8_t *at = cd_entry(cd_entry(top[FOLDER], "", 1, FOLDER, BLOCK, 1), "\1", 1, FOLDER, BLOCK, 1);
    at = cd_entry(at, "FILES.IMG;1", 11, DISK, blocks * BLOCK, 0);
    cd_entry(at, "START.;1", 8, FILES, FLOPPY, 0);
    // The BIOS starts from this one, 0x88, as a floppy, 2. Before that is a sum that tells it that all of this is right.
    memcpy(catalog, (uint8_t[]){ [0] = 1, [28] = 0xaa, 0x55, 0x55, 0xaa, 0x88, 2, [38] = 1, [40] = FILES }, 41);
    // And UEFI, 0xef, takes this one. It has 2880 sectors of 512 bytes, in both lists. On a stick, a block is 4 of them.
    memcpy(catalog + 64, (uint8_t[]){ [0] = 0x91, 0xef, 1, [32] = 0x88, [38] = 2880 & 255, 2880 >> 8, EFI & 255, EFI >> 8 }, 42);
    memcpy(top, find(MEMORY "stick", 0)->data, 512);
    memcpy(top[0] + 446, (uint8_t[]){ 0, 0xfe, 0xff, 0xff, 0xef, 0xfe, 0xff, 0xff, EFI * 4 & 255, EFI * 4 >> 8, 0, 0,
                                      2880 & 255, 2880 >> 8, 0, 0 }, 16);

    FILE *cd = fopen(to, "wb");
    if (cd) {
        const struct thing *start = find(MEMORY "cd", 0);
        fwrite(top, 1, sizeof top, cd);
        write_whole(cd, start->data, start->size, FLOPPY);
        fwrite(find(MEMORY "efi", 0)->data, 1, FLOPPY, cd);
        fwrite(disk, 1, sizeof disk, cd);
        fwrite(entries, 1, sizeof entries, cd);
        for (uint32_t i = 0; i < entry_count; i++)
            write_whole(cd, contents[i], entries[i].size, BLOCK);
    }
    if (!cd || ferror(cd) || fclose(cd))
        fail("There isn't enough room for the CD, on the disk or in the memory: ", to);
}

// Programs in RYGAN's own language become C code in the memory first.
char *ry_translate(const char *name, const char *code, size_t *size);
static char *translate(const char *name) {
    size_t size;
    const char *text = read_file(name, &size);
    if (!text)
        fail("This file is missing: ", name);
    if (strlen(text) != size)
        fail(name, ":1: error: This isn't a text, so it can't be a program.");
    struct thing *file = find(MEMORY "ry.c", 1);
    file->data = ry_translate(name, text, &file->size);
    return file->name;
}

int main(int argc, char **argv) {
    if (argc != 8 || strcmp(argv[1], "-build")) {
        for (int i = 1; i < argc; i++)
            if (ends(argv[i], ".ry"))
                argv[i] = translate(argv[i]);
        return compiler_main(argc, argv);
    }
    const int is_cd = !strcmp(argv[2], "cd");
    base = is_cd ? NULL : argv[3];
    code = argv[4];
    home = argv[5];
    read_list(argv[6]);
    to = argv[7];
    if (is_cd || !strcmp(argv[2], "all"))
        build_all();
    else
        replace_kernel();
    if (is_cd) {
        build_cd();
        return 0;
    }
    return save() ? 0 : 2;  // 2 means that there's nothing new
}
