// The store: programs that you install, update and remove by name. It's a website with the programs and a list of them.
// `make store` writes that list. Each line has the program's SHA-256, its name and what it does. RYGAN's newest version is there,
// too, as a CD, and the file `rygan` has a line like that for it.
#include "kernel.h"

#define STORE        "https://raw.githubusercontent.com/Ryganlavalight/rygan-apps/main/"
#define ADDRESS_FILE "store-address"  // to use another store, put its address in this file
#define HASH         64               // characters

struct program {
    const char *hash, *what;
    char name[NAME_ROOM - sizeof PROGRAM_ENDING + 1];
};

enum { MISSING, OLD, NEWEST };

static char address[SECTOR + NAME_ROOM];
static size_t address_length;

// Everything comes from there, from now on.
static void set_address(const char *start) {
    for (address_length = 0; start[address_length] > ' '; address_length++)
        address[address_length] = start[address_length];
    if (address_length && address[address_length - 1] != '/')
        address[address_length++] = '/';
}

static const struct fetch *get(const char *name) {
    memcpy(address + address_length, name, strlen(name) + 1);
    return web_download(address);
}

static int is_hash(const char *text) {
    for (int i = 0; i < HASH; i++)
        if ((text[i] < '0' || text[i] > '9') && (text[i] < 'a' || text[i] > 'f'))
            return 0;
    return text[HASH] == ' ';
}

// Reads the next line that makes sense, and moves on to the one after it. Returns 0 if there is none.
static int next_program(const char **list, struct program *program) {
    while (**list) {
        const char *line = *list, *name = line + HASH + 1;
        while (**list && *(*list)++ != '\n')
            ;
        if (!is_hash(line))
            continue;
        size_t length = 0;
        while ((name[length] >= 'a' && name[length] <= 'z') || (name[length] >= '0' && name[length] <= '9')
            || name[length] == '-')
            length++;
        if (!length || length >= sizeof program->name || name[length] != ' ')
            continue;
        *program = (struct program){ .hash = line, .what = name + length + 1 };
        memcpy(program->name, name, length);
        return 1;
    }
    return 0;
}

static void file_of(char file[NAME_ROOM], const char *name) {
    memcpy(file, name, strlen(name));
    memcpy(file + strlen(name), PROGRAM_ENDING, sizeof PROGRAM_ENDING);
}

static int is_right(const struct program *program, const void *data, size_t size) {
    char hash[HASH];
    secure_hash(data, size, hash);
    return !memcmp(hash, program->hash, HASH);
}

// Tells whether the program is on the disk. Someone may have installed another one with the same name, which counts as old.
static int state_of(const struct program *program) {
    char file[NAME_ROOM];
    size_t size;
    file_of(file, program->name);
    file_load(file, NULL, 0, &size);
    if (!size)
        return MISSING;
    const size_t room = (size + SECTOR - 1) / SECTOR * SECTOR;
    void *data = memory_take(room);
    int state = data && !file_load(file, data, room, &size) && is_right(program, data, size) ? NEWEST : OLD;
    if (data)
        memory_give_back(data);
    return state;
}

// Gets the list. Returns 0 after it printed why that didn't work. Otherwise, *data has to be given back.
static int open(uint8_t **data, const char **list) {
    size_t size;
    memset(address, 0, sizeof address);
    const char *problem = file_load(ADDRESS_FILE, address, SECTOR, &size);
    if (problem) {
        print(problem);
        return 0;
    }
    set_address(size ? address : STORE);
    print("Asking the store. Esc stops it.\n");
    const struct fetch *f = get("list");
    if (!f)
        return 0;
    *data = f->data;
    *list = (const char *)f->data + f->body;
    return 1;
}

// Returns 0 after it printed why that didn't work.
static int install(const struct program *program) {
    char file[NAME_ROOM];
    const struct fetch *f = get(program->name);
    if (!f)
        return 0;
    file_of(file, program->name);
    const char *problem = !is_right(program, f->data + f->body, f->size - f->body)
        ? "This isn't the program from the list. If the store just got an update, try again in 5 minutes.\n"
        : program_save(file, (const char *)f->data + f->body, f->size - f->body);
    memory_give_back(f->data);
    if (problem)
        print(problem);
    return !problem;
}

void store_print(void) {
    uint8_t *data;
    const char *list;
    struct program program;
    if (!open(&data, &list))
        return;
    while (next_program(&list, &program)) {
        print(program.name);
        for (size_t i = strlen(program.name); i < 10; i++)
            print(" ");
        int state = state_of(&program);
        print(state == NEWEST ? "installed   " : state == OLD ? "update      " : "            ");
        print_line(program.what);
    }
    print("To get one, type install and its name.\n");
    memory_give_back(data);
}

void store_install(const char *name) {
    uint8_t *data;
    const char *list;
    struct program program;
    if (!open(&data, &list))
        return;
    int found = 0;
    while (!found && next_program(&list, &program))
        found = strlen(name) == strlen(program.name) && !memcmp(name, program.name, strlen(name));
    if (!found) {
        print("The store has no program with that name. Type store to see them all.\n");
    } else if (state_of(&program) == NEWEST || install(&program)) {
        print("Installed. To start it, type: run ");
        print(program.name);
        print("\n");
    }
    memory_give_back(data);
}

// Reads the next number of a version like 4.10, and the dot after it.
static unsigned read_number(const char **version) {
    unsigned number = 0;
    while (**version >= '0' && **version <= '9')
        number = number * 10 + *(*version)++ - '0';
    *version += **version == '.';
    return number;
}

static int is_newer(const char *version, const char *other) {
    for (int i = 0; i < 3; i++) {
        const unsigned number = read_number(&version), others = read_number(&other);
        if (number != others)
            return number > others;
    }
    return 0;
}

// RYGAN itself doesn't come from a store that someone uses instead of ours: programs can't do much, but another RYGAN can do
// everything. So that takes an address which someone has typed.
// shortcut: this gets all of the CD, get only what has changed once that takes too long
static void update_rygan(const char *from) {
    char file[40] = "rygan-";
    set_address(*from ? from : STORE);
    const struct fetch *f = get("rygan");
    if (!f)
        return;
    uint8_t *const data = f->data;
    const struct program rygan = { .hash = (const char *)data + f->body };
    const char *version = rygan.hash + HASH + 1, *what = version;
    if (is_hash(rygan.hash))
        while (*what > ' ')
            what++;
    const size_t length = what - version;
    if (!length || length > 15) {
        print("This store doesn't have a RYGAN.\n");
    } else if (!is_newer(version, VERSION)) {
        print("You have the newest RYGAN, " VERSION ".\n");
    } else {
        print("There's a new RYGAN, ");
        memcpy(file + strlen(file), version, length);
        print(file + sizeof "rygan-" - 1);
        print(":");
        print_line(what);
        memcpy(file + strlen(file), ".iso", sizeof ".iso");
        print(files_stay() ? "Downloading. Esc stops it.\n" : "RYGAN has no disk here, so there's no place for it.\n");
        f = files_stay() ? get(file) : NULL;
        if (f) {
            uint8_t *const cd = f->data + f->body;
            const char *problem = is_right(&rygan, cd, f->size - f->body) ? file_update(cd, f->size - f->body)
                : "Something in it has changed on the way, so RYGAN doesn't take it. Try again in 5 minutes.\n";
            memory_give_back(f->data);
            print(problem ? problem : "");
        }
    }
    memory_give_back(data);
}

// Returns 0 if the store doesn't answer, after it printed why.
static int update_programs(void) {
    uint8_t *data;
    const char *list;
    struct program program;
    int works = 1, updates = 0;
    if (!open(&data, &list))
        return 0;
    while (works && next_program(&list, &program)) {
        if (state_of(&program) != OLD)
            continue;
        works = install(&program);
        updates++;
        if (works) {
            print("Updated ");
            print(program.name);
            print(".\n");
        }
    }
    if (!updates)
        print("You have the newest programs.\n");
    memory_give_back(data);
    return 1;
}

void store_update(const char *from) {
    const char *problem = files_problem();
    if (problem)
        print(problem);
    else if (*from || update_programs())
        update_rygan(from);
}

void store_remove(const char *name) {
    char file[NAME_ROOM];
    const char *problem = "There is no program with that name. Type files to see them all.\n";
    if (*name && strlen(name) + sizeof PROGRAM_ENDING <= sizeof file) {
        file_of(file, name);
        if (!file_delete(file, 0))
            problem = NULL;
    }
    print(problem ? problem : "Removed.\n");
}
