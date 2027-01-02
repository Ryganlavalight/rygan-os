// Files, kept on the disk in RYGAN's own format. The first sector says that the disk is RYGAN's, and where the list of files
// is. The files themselves can be anywhere, each in one piece.
// Folders are a part of the names, like web/index.html. A name that ends with a / is an empty folder, or one that was.
#include "cd.h"
#include "kernel.h"
#include "limine.h"

struct file {
    char name[NAME_ROOM];  // empty if this place in the list is free
    uint64_t size;         // in bytes
    uint64_t start;        // its first sector
    uint64_t changed;      // when, in seconds since 1970. 0 if RYGAN didn't keep that yet
};
#define PER_SECTOR   (SECTOR / sizeof(struct file))
#define LIST_SECTORS (FILES / PER_SECTOR)

// RYGAN itself is on the disk, too. The first sector has code that shows these two versions of it and loads the one that you
// pick (bootloader/disk.S).
#define START "/start"     // this file in the folder of a version is what the first sector loads
struct version {
    uint32_t start, sectors;  // where that file is, and its size
    char name[16];         // empty if there is no such version
};
struct first_sector {
    uint8_t code[336];
    struct version versions[2];  // the newest one, and the one before
    char label[112];
    uint64_t list;         // the first sector of the list
    uint32_t cd;           // when the version from the last CD was built, or 0
    uint8_t free[2];
    uint16_t starts;       // the BIOS wants 0xaa55 here
};
static const char label[112] = "This disk belongs to the operating system RYGAN and has files on it, version 2.\n";

// Before RYGAN 2.2, the first sector had nothing but a label, and the list with room for these came right after it.
struct old_file {
    char name[48];
    uint64_t size, start;
};
#define OLD_FILES 256
static const char old_label[SECTOR] = "This disk belongs to the operating system RYGAN and has files on it, version 1.\n";

static struct first_sector first;  // what's in there now
static struct file *files;  // a copy of the list, or NULL if there is no disk to use
static uint64_t list_at;    // the first sector of the list on the disk
static char lock;           // whoever works with the files has it
volatile uint64_t file_changes;
static const char *why_not = "RYGAN has no disk to keep files on.\n";
static const char full[] = "The list of files is full. Delete one first.\n";
static const char there_already[] = "There already is a file or a folder with that name.\n";
static const char too_long[] = "That name is too long.\n";
static const char disk_full[] = "The disk is full. Delete a file first.\n";
static const char cd_failed[] = "RYGAN's CD isn't in the drive, or it can't be read.\n";
static const char no_memory[] = "There isn't enough memory for that.\n";
#define ONLY_IN_MEMORY ".\nYour files are only in the memory, so they're gone when you turn this PC off.\n"

// From now on RYGAN leaves the disk alone. It could still answer late, and that answer mustn't pass for the next one.
static const char *failed(void) {
    files = NULL;
    return why_not = "The disk failed. Restart RYGAN before you try again.\n";
}

static uint64_t sectors(uint64_t bytes) {
    return (bytes + SECTOR - 1) / SECTOR;
}

char small(char c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

int begins(const char *text, const char *start) {
    for (; *start; text++, start++)
        if (small(*text) != small(*start))
            return 0;
    return 1;
}

int ends_with(const char *text, const char *end) {
    size_t length = strlen(text), size = strlen(end);
    return length >= size && !memcmp(text + length - size, end, size + 1);
}

int same(const char *a, const char *b) {
    return strlen(a) == strlen(b) && ends_with(a, b);
}

void shorten(char *name) {
    for (char *at = name, *start = name; *at;)
        if (begins(at, "/../")) {
            memmove(start, at + 4, strlen(at + 4) + 1);
            at = start = name;
        } else if (*at++ == '/') {
            start = at;
        }
}

static int is_folder(const char *name) {
    return *name && name[strlen(name) - 1] == '/';
}

// Copies a name without the / that may be at its end. Returns 0 if it's too long or empty.
static int copy_name(char to[NAME_ROOM], const char *name) {
    size_t length = strlen(name);
    length -= length && name[length - 1] == '/';
    if (length >= NAME_ROOM - 1)  // a folder needs room for its /
        return 0;
    memcpy(to, name, length);
    to[length] = 0;
    return length != 0;
}

// Whether this is the file or the folder with this name, or something in that folder.
static int belongs(const struct file *file, const char *name) {
    char end = begins(file->name, name) ? file->name[strlen(name)] : 'x';
    return *file->name && (!end || end == '/');
}

// Returns why nothing new can have this name, or NULL.
static const char *check_new(const char *name) {
    if (*name == '/')
        return "Names can't start with a /.\n";
    for (size_t i = 0; name[i]; i++)
        if (name[i] == '/' && (name[i + 1] == '/' || !name[i + 1]))
            return "That's the name of a folder.\n";
    for (struct file *file = files; file < files + FILES; file++) {
        if (belongs(file, name))
            return there_already;
        if (*file->name && !is_folder(file->name) && begins(name, file->name) && name[strlen(file->name)] == '/')
            return "One of these folders is a file.\n";
    }
    return NULL;
}

// Finds the file with this name, or a free place in the list if the name is empty. Capitals don't matter.
static struct file *find(const char *name) {
    for (struct file *file = files; file < files + FILES; file++)
        for (int i = 0; small(file->name[i]) == small(name[i]); i++)
            if (!name[i])
                return file;
    return NULL;
}

// Finds a place on the disk where nothing is, or returns 0 if there is none.
static uint64_t find_gap(uint64_t count) {
    uint64_t start = 1;
    for (int i = 0, clear = 0; clear <= FILES; i = (i + 1) % (FILES + 1)) {  // until nothing was in the way for a whole round
        uint64_t from = list_at, end = list_at + LIST_SECTORS;  // FILES stands for the list itself
        if (i < FILES) {
            from = files[i].start;
            end = *files[i].name ? from + sectors(files[i].size) : 0;
        }
        clear++;
        if (from < start + count && start < end) {
            start = end;  // try the place after it
            clear = 0;
        }
    }
    return start + count <= disk_sectors ? start : 0;
}

// Changes one place in the list. The disk writes a sector either whole or not at all, so the list is never half changed.
static const char *change(struct file *file, struct file to) {
    *file = to;
    file_changes++;
    size_t sector = (file - files) / PER_SECTOR;
    return disk_write(list_at + sector, files + sector * PER_SECTOR, 1) ? NULL : failed();
}

// Whether there is nothing in the first MB of the disk. Other systems leave their marks there.
static int is_empty(void) {
    uint64_t data[SECTOR / 8];
    for (uint32_t sector = 0; sector < disk_sectors && sector < 2048; sector++) {
        if (!disk_read(sector, data, 1))
            return 0;
        for (size_t i = 0; i < SECTOR / 8; i++)
            if (data[i])
                return 0;
    }
    return 1;
}

// Whether each file in the list is somewhere on a disk with this many sectors.
static int makes_sense(const struct file *list, uint64_t disk_end) {
    for (const struct file *file = list; file < list + FILES; file++)
        if (*file->name && (file->name[NAME_ROOM - 1] || !file->start || file->start > disk_end
            || file->size > (disk_end - file->start) * SECTOR))
            return 0;
    return 1;
}

// Reads the list as it was before RYGAN 2.2.
static int read_old_list(struct file *list) {
    struct old_file old[SECTOR / sizeof(struct old_file)];
    const size_t count = sizeof old / sizeof *old;
    for (size_t i = 0; i < OLD_FILES; i++) {
        if (i % count == 0 && !disk_read(1 + i / count, old, 1))
            return 0;
        list[i].size = old[i % count].size;
        list[i].start = old[i % count].start;
        memcpy(list[i].name, old[i % count].name, sizeof old->name);
    }
    return 1;
}

// Writes the first sector, unless it's right already. It gets the versions that these two files start, or NULL.
static int write_first_sector(uint64_t list, const struct file *newest, const struct file *before, uint32_t cd) {
    const struct file *both[] = { newest, before };
    struct first_sector new = { 0 };
    if (newest && !disk_read(newest->start, &new, 1))  // the first sector of that file has the code
        return 0;
    for (int i = 0; i < 2 && both[i]; i++) {
        new.versions[i].start = both[i]->start;
        new.versions[i].sectors = sectors(both[i]->size);
        memcpy(new.versions[i].name, both[i]->name + sizeof OWN - 1, strlen(both[i]->name) - sizeof OWN START + 1);
    }
    memcpy(new.label, label, sizeof label);
    new.list = list;
    new.cd = newest ? cd : 0;
    if (!memcmp(&new, &first, sizeof new))
        return 1;
    first = new;
    return disk_write(0, &new, 1);
}

// Gives an old disk the new list, which has room for more files and longer names. The old one stays as it is until the first
// sector says where the new one is, and that sector changes as a whole. So nothing gets lost if the power goes off meanwhile.
static const char *convert(void) {
    uint64_t place = find_gap(LIST_SECTORS);
    if (!place)
        return "but it's too full for the list that RYGAN needs now, so RYGAN leaves it alone";
    if (!disk_write(place, files, LIST_SECTORS) || !write_first_sector(place, NULL, NULL, 0))
        return "but it can't be written to";
    list_at = place;
    return NULL;
}

static int is_new;  // 1 if the disk was empty when RYGAN started
static int is_in_memory;  // 1 if RYGAN has no disk, and keeps the files in the memory instead

static int is_vm(void) {
    uint32_t a = 1, c = 0;
    asm volatile("cpuid" : "+a"(a), "+c"(c) : : "rbx", "rdx");
    return c >> 31;
}

// Reads the list of files. Returns what's wrong with the disk, or NULL.
static const char *open(void) {
    if (disk_sectors <= LIST_SECTORS)
        return "which is too small";
    if (!disk_read(0, &first, 1))
        return "but it can't be read";
    const int is_ours = !memcmp(first.label, label, sizeof label), is_old = !memcmp(&first, old_label, sizeof first);
    is_new = !is_ours && !is_old;
    if (is_new && !is_empty())
        return "but something else is on it, so RYGAN leaves it alone";
    if (is_new && !is_vm())  // on a real PC, this could be a mistake that nobody can take back
        return "but it's empty, and RYGAN only takes empty disks of VMs";
    if (is_new && !write_first_sector(1, NULL, NULL, 0))  // the disk is new, so the list after this sector is empty already
        return "but it can't be written to";

    list_at = is_ours ? first.list : 1;
    struct file *list = memory_take(FILES * sizeof *list);
    if (!list || !(is_old ? read_old_list(list) : disk_read(list_at, list, LIST_SECTORS)))
        return "but its list of files can't be read";
    if (!makes_sense(list, disk_sectors))
        return "but its list of files is damaged, so RYGAN leaves it alone";
    files = list;
    const char *problem = is_old ? convert() : NULL;
    if (problem)
        files = NULL;
    return problem;
}

static uint32_t find_on_cd(uint8_t *sector);

// The bootloader has loaded RYGAN's CD if RYGAN's disk isn't there. The CD has a whole disk in it, and there's free memory behind
// that. So this can take the place of a real one until someone turns the PC off.
static int use_memory(void) {
    uint8_t *sector = memory_cd ? memory_take(CD_SECTOR) : NULL;
    const uint32_t start = sector ? find_on_cd(sector) : 0;
    if (sector)
        memory_give_back(sector);
    if (!start)
        return 0;
    disk_in_memory(start);
    is_in_memory = !open();
    if (is_in_memory)
        programs_start(NULL);
    return is_in_memory;
}

static void start(void) {
    print("Disk: ");
    if (!disk_start()) {
        print(use_memory() ? "none" : "none, so RYGAN can't keep files. It needs an IDE disk.\n");
        if (is_in_memory)
            print(ONLY_IN_MEMORY);
        return;
    }
    print_number(disk_sectors / ((1 << 20) / SECTOR));
    print(" MB, ");
    const char *problem = open();
    if (!problem && is_new)
        programs_start(NULL);
    if (!problem && !files)
        problem = "but it failed";
    int count = 0;
    for (int i = 0; !problem && i < FILES; i++)
        count += *files[i].name && !is_folder(files[i].name);
    if (!problem)
        print_number(count);
    print(problem ? problem : count == 1 ? " file" : " files");
    print(problem && use_memory() ? ONLY_IN_MEMORY : ".\n");
}

void files_start(void) {
    start();
    file_changes++;  // the desktop is there already, and may have looked for files when there weren't any yet
}

// Whether the first item comes before the other one in a list: folders first, and otherwise by the alphabet.
static int comes_before(const struct item *a, const struct item *b) {
    if (is_folder(a->name) != is_folder(b->name))
        return is_folder(a->name);
    size_t i = 0;
    while (a->name[i] && small(a->name[i]) == small(b->name[i]))
        i++;
    return small(a->name[i]) < small(b->name[i]);
}

size_t folder_list(const char *folder, struct item items[FILES]) {
    if (tree_has(folder)) {
        const size_t all = tree_list(folder, items);
        for (size_t i = 1; i < all; i++) {
            const struct item new = items[i];
            size_t place = i;
            for (; place && comes_before(&new, &items[place - 1]); place--)
                items[place] = items[place - 1];
            items[place] = new;
        }
        return all;
    }
    HOLD(lock);
    size_t count = 0, start = strlen(folder);
    for (struct file *file = files; files && file < files + FILES; file++) {
        if (!*file->name || !begins(file->name, folder) || !file->name[start])
            continue;
        struct item new = { .size = file->size };
        size_t length = 0;  // of the name in this folder, up to the first /
        while (file->name[start + length] && (!length || new.name[length - 1] != '/')) {
            new.name[length] = file->name[start + length];
            length++;
        }
        size_t place = 0;
        while (place < count && comes_before(&items[place], &new))
            place++;
        if (is_folder(new.name) && place < count && !comes_before(&new, &items[place]))
            continue;  // it's in the list already, because of something else in it
        for (size_t i = count++; i > place; i--)
            items[i] = items[i - 1];
        items[place] = new;
    }
    return count;
}

int file_exists(const char *name) {
    if (tree_has(name))
        return tree_file_exists(name);
    HOLD(lock);
    return files && *name && !is_folder(name) && find(name);
}

int files_are_busy(void) {
    return lock;
}

const char *files_problem(void) {
    return files ? NULL : why_not;
}

int files_stay(void) {
    return files && !is_in_memory;
}

void files_print(const char *name) {
    static struct item items[FILES];
    char folder[NAME_ROOM] = "";
    if (copy_name(folder, name))
        folder[strlen(folder)] = '/';
    size_t count = folder_list(folder, items);
    for (size_t i = 0; i < count; i++) {
        char size[] = "            ";
        digits(size + sizeof size - 1, items[i].size, 10);
        print(is_folder(items[i].name) ? "            folder" : size);
        print(is_folder(items[i].name) ? "  " : " bytes  ");
        print(items[i].name);
        print("\n");
    }
    if (!count)
        print(!files ? why_not : *name ? "There is nothing in that folder.\n"
            : "There are no files yet. To start one, type something like: write shopping milk\n");
}

int files_next(size_t *place, char name[NAME_ROOM]) {
    HOLD(lock);
    while (files && *place < FILES) {
        const struct file *file = &files[(*place)++];
        if (!*file->name || is_folder(file->name))
            continue;
        memcpy(name, file->name, NAME_ROOM);
        return 1;
    }
    return 0;
}

uint64_t files_size(uint64_t *count) {
    struct file *list = files;  // another job may find out that the disk failed
    uint64_t size = *count = 0;
    for (int i = 0; list && i < FILES; i++)
        if (*list[i].name && !is_folder(list[i].name)) {
            size += list[i].size;
            ++*count;
        }
    return size;
}

// Writes a file that starts with the first `kept` bytes of the old one, if there is one. All of it goes to a new place on
// the disk before the list changes. So if RYGAN stops halfway, the old one is still there.
static const char *put_anywhere(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new) {
    if (!files)
        return why_not;
    if (!*name || is_folder(name))
        return "That isn't the name of a file.\n";
    struct file *file = find(name), old = { 0 }, new = { 0 };
    if (file && must_be_new)
        return there_already;
    if (file) {
        old = new = *file;
    } else {
        const char *problem = check_new(name);
        if (problem)
            return problem;
        file = find("");
        if (!file)
            return full;
        if (!copy_name(new.name, name))
            return too_long;
    }
    kept = kept < old.size ? kept : old.size;
    new.size = kept + length;
    new.changed = clock_now();
    new.start = find_gap(sectors(new.size));
    if (!new.start)
        return disk_full;
    char *data = memory_take(new.size + SECTOR);  // with room to fill up the last sector
    if (!data)
        return "There isn't enough memory for such a big file.\n";
    int works = disk_read(old.start, data, sectors(kept));
    memcpy(data + kept, text, length);
    works = works && disk_write(new.start, data, sectors(new.size));
    memory_give_back(data);
    return works ? change(file, new) : failed();
}

static const char *put(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new) {
    if (tree_has(name))
        return tree_put(name, kept, text, length, must_be_new);
    HOLD(lock);
    return begins(name, OWN) ? NOT_YOURS : put_anywhere(name, kept, text, length, must_be_new);
}

const char *file_add(const char *name, const char *text, size_t length) {
    return put(name, -1, text, length, 0);
}

const char *file_save(const char *name, const char *text, size_t length) {
    return put(name, 0, text, length, 0);
}

const char *file_new(const char *name) {
    return put(name, 0, "", 0, 1);
}

// Looks a file up. Returns what's wrong, or NULL.
static const char *look_up(const char *name, struct file **file) {
    *file = files ? find(name) : NULL;
    if (*file && *name)
        return NULL;
    return files ? "There is no file with that name. Type files to see them all.\n" : why_not;
}

// The same for the Linux folder. Printing takes a 0 after the text.
static const char *print_from_tree(const char *name) {
    size_t size;
    const char *problem = tree_load(name, NULL, -1, &size);
    if (!problem && !tree_file_exists(name))
        problem = "There is no file with that name in the folder linux.\n";
    char *text = problem ? NULL : memory_take(size + SECTOR + 1);
    if (!problem)
        problem = text ? tree_load(name, text, size + SECTOR, &size) : no_memory;
    if (!problem)
        print(text);
    if (text)
        memory_give_back(text);
    return problem;
}

const char *file_print(const char *name) {
    if (tree_has(name))
        return print_from_tree(name);
    HOLD(lock);
    struct file *file;
    const char *problem = look_up(name, &file);
    for (uint64_t at = 0; !problem && at < file->size; at += SECTOR) {
        char text[SECTOR + 1];
        if (!disk_read(file->start + at / SECTOR, text, 1))
            return failed();
        text[file->size - at < SECTOR ? file->size - at : SECTOR] = 0;
        print(text);
    }
    return problem;
}

// Reads a whole file, up to the end of its last sector. That was filled up with zeros when it was written.
const char *file_load(const char *name, void *to, size_t room, size_t *size) {
    if (tree_has(name))
        return tree_load(name, to, room, size);
    HOLD(lock);
    struct file *file = files ? find(name) : NULL;
    *size = file ? file->size : 0;
    if (!files)
        return why_not;
    if (sectors(*size) * SECTOR > room)
        return "That file is too big.\n";
    return !file || disk_read(file->start, to, sectors(*size)) ? NULL : failed();
}

const char *file_delete(const char *name, int with_contents) {
    char clean[NAME_ROOM];
    if (!same(name, LINUX) && tree_has(name))
        return tree_delete(name, with_contents);
    if (with_contents && begins(name, "linux") && strlen(name) <= sizeof LINUX - 1) {
        const char *problem = tree_forget();
        if (problem)
            return problem;
    }
    HOLD(lock);
    if (!files)
        return why_not;
    if (!copy_name(clean, name))
        clean[0] = 0;
    int found = 0, inside = 0;
    for (struct file *file = files; *clean && file < files + FILES; file++)
        if (belongs(file, clean)) {
            if (begins(file->name, OWN))
                return NOT_YOURS;
            found++;
            inside += file->name[strlen(clean)] && file->name[strlen(clean) + 1];
        }
    if (!found)
        return "There is no file with that name. Type files to see them all.\n";
    if (inside && !with_contents)
        return "That folder isn't empty. Delete what's in it first, or use the Files app.\n";
    const char *problem = NULL;
    for (struct file *file = files; !problem && file < files + FILES; file++)
        if (belongs(file, clean))
            problem = change(file, (struct file){ 0 });
    return problem;
}

const char *folder_add(const char *name) {
    if (tree_has(name))
        return tree_folder(name);
    HOLD(lock);
    struct file new = { .start = 1, .changed = clock_now() };
    if (!files)
        return why_not;
    if (!copy_name(new.name, name))
        return *name ? too_long : "A folder needs a name, like: folder pictures\n";
    const char *problem = begins(new.name, OWN) ? NOT_YOURS : check_new(new.name);
    struct file *place = find("");
    if (problem || !place)
        return problem ? problem : full;
    new.name[strlen(new.name)] = '/';
    return change(place, new);
}

// Copies what's in a file to another place on the disk.
static const char *copy(const struct file *from, struct file to) {
    const uint64_t most = 128;  // sectors at a time
    uint64_t count = sectors(from->size);
    to.start = find_gap(count);
    if (!to.start)
        return disk_full;
    char *data = memory_take(most * SECTOR);
    if (!data)
        return "There isn't enough memory to copy that.\n";
    int works = 1;
    for (uint64_t at = 0, some; works && at < count; at += some) {
        some = count - at < most ? count - at : most;
        works = disk_read(from->start + at, data, some) && disk_write(to.start + at, data, some);
    }
    memory_give_back(data);
    return works ? change(find(""), to) : failed();
}

// The same if at least one of the names is in the Linux folder.
// shortcut: whole folders can't go in or out, or be copied in there. Do that file by file when someone needs it
static const char *move_in_tree(const char *from, const char *to, int keep) {
    size_t size;
    if (!keep && tree_has(from) && tree_has(to))
        return tree_rename(from, to);
    if (!file_exists(from))
        return "Only files can go into the folder linux or out of it, and not whole folders.\n";
    if (file_exists(to))
        return there_already;
    const char *problem = file_load(from, NULL, 0, &size);
    char *data = size ? memory_take(size + SECTOR) : NULL;
    if (size && !data)
        return no_memory;
    problem = size ? file_load(from, data, size + SECTOR, &size) : NULL;
    if (!problem)
        problem = file_save(to, size ? data : "", size);
    if (data)
        memory_give_back(data);
    return problem || keep ? problem : file_delete(from, 0);
}

const char *file_move(const char *from, const char *to, int keep) {
    if (tree_has(from) || tree_has(to))
        return move_in_tree(from, to, keep);
    if (!keep && (same(from, "linux") || same(from, LINUX)))
        return "The folder linux has to keep its name.\n";
    HOLD(lock);
    char old[NAME_ROOM], new[NAME_ROOM];
    if (!files)
        return why_not;
    if (!copy_name(old, from) || !copy_name(new, to))
        return *from && *to ? too_long : "That takes two names: the old one and the new one.\n";
    size_t old_length = strlen(old), new_length = strlen(new), found = 0, free = 0;
    if (begins(new, old) && new[old_length] == '/')
        return "A folder can't go into itself.\n";
    const int is_same = !keep && old_length == new_length && begins(new, old);  // only its capitals change
    const char *problem = begins(new, OWN) ? NOT_YOURS : is_same ? NULL : check_new(new);
    if (problem)
        return problem;
    for (struct file *file = files; file < files + FILES; file++) {
        free += !*file->name;
        if (belongs(file, old)) {
            if (begins(file->name, OWN) && !keep)
                return NOT_YOURS;
            found++;
            if (strlen(file->name) - old_length + new_length >= NAME_ROOM)
                return too_long;
        }
    }
    if (!found)
        return "There is no file with that name. Type files to see them all.\n";
    if (keep && free < found)
        return full;
    for (struct file *file = files; !problem && file < files + FILES; file++)
        if (belongs(file, old)) {
            struct file moved = { .size = file->size, .start = file->start, .changed = file->changed };
            memcpy(moved.name, new, new_length);
            memcpy(moved.name + new_length, file->name + old_length, strlen(file->name) - old_length);
            problem = keep ? copy(file, moved) : change(file, moved);
        }
    return problem;
}

const char *file_room(const char *name, uint64_t size) {
    HOLD(lock);
    struct file new = { .size = size, .changed = clock_now() };
    if (!files)
        return why_not;
    struct file *place = find("");
    const char *problem = check_new(name);
    if (problem || !place)
        return problem ? problem : full;
    new.start = find_gap(sectors(size));
    if (!new.start || !copy_name(new.name, name))
        return disk_full;
    return change(place, new);
}

int file_piece(const char *name, uint64_t at, void *data, size_t size, int writes) {
    HOLD(lock);
    const struct file *file = files ? find(name) : NULL;
    if (!file || at > file->size || size > file->size - at)
        return 0;
    const uint64_t start = file->start + at / SECTOR;
    if (writes ? disk_write(start, data, size / SECTOR) : disk_read(start, data, size / SECTOR))
        return 1;
    failed();
    return 0;
}

uint64_t files_left(void) {
    HOLD(lock);
    uint64_t used = LIST_SECTORS + 1;
    for (const struct file *file = files; files && file < files + FILES; file++)
        used += *file->name ? sectors(file->size) : 0;
    return used < disk_sectors ? (disk_sectors - used) * SECTOR : 0;
}

// RYGAN's CD has a file that is a whole disk in RYGAN's own format. files.py makes it, and there, everything starts with a
// sector of the CD. Returns the first sector of that file, or 0 if it isn't there.
static uint32_t find_on_cd(uint8_t *sector) {
    enum { DESCRIPTION = 16, FOLDER = 156, PLACE = 2, SIZE = 10, NAME_SIZE = 32, NAME = 33 };  // the usual format, ISO 9660
    static const char name[] = "FILES.IMG";
    const size_t length = sizeof name - 1;
    uint32_t at, left;
    if (!cd_read(DESCRIPTION, sector, 1))
        return 0;
    memcpy(&at, sector + FOLDER + PLACE, sizeof at);
    memcpy(&left, sector + FOLDER + SIZE, sizeof left);
    for (; left; left -= left < CD_SECTOR ? left : CD_SECTOR) {
        if (!cd_read(at++, sector, 1))
            return 0;
        for (size_t i = 0; i < CD_SECTOR && sector[i]; i += sector[i])  // each entry starts with its own size
            if (sector[i + NAME_SIZE] >= length && !memcmp(sector + i + NAME, name, length)) {
                memcpy(&at, sector + i + PLACE, sizeof at);
                return at;
            }
    }
    return 0;
}

// Writes the whole list, for when a lot of it has changed. If the power goes off meanwhile, each file is either as it was
// before or as it is now.
static const char *write_list(void) {
    file_changes++;
    return disk_write(list_at, files, LIST_SECTORS) ? NULL : failed();
}

// Copies a folder from a disk that's on the CD, from this sector on, to our own disk. `theirs` is that disk's list of files.
static const char *copy_folder(const char *folder, struct file *theirs, uint32_t cd_start, uint8_t *data, size_t room) {
    const uint32_t per_cd_sector = CD_SECTOR / SECTOR;
    uint64_t start = -1, end = 0;
    size_t missing = 0, other = 0, free = 0;
    for (struct file *file = theirs; file < theirs + FILES; file++) {
        if (!begins(file->name, folder)) {
            *file->name = 0;  // this one can stay where it is
            continue;
        }
        const struct file *ours = find(file->name);
        const char *problem = ours ? NULL : check_new(file->name);
        if (problem)
            return problem;
        missing += !ours;
        other += ours && ours->changed != file->changed;
        start = file->start < start ? file->start : start;
        end = file->start + sectors(file->size) > end ? file->start + sectors(file->size) : end;
    }
    if (!missing && !other)
        return end ? NULL : "This CD doesn't have that folder.\n";
    for (struct file *file = files; file < files + FILES; file++)
        free += !*file->name;
    const uint64_t to = find_gap(end - start);
    if (free < missing || !to)
        return free < missing ? full : disk_full;

    print("Copying the folder ");
    print(folder);
    print(" to the disk.\n");
    for (uint64_t at = start, some; at < end; at += some) {  // all of these files are next to each other
        some = end - at < room / SECTOR ? end - at : room / SECTOR;
        if (!cd_read(cd_start + at / per_cd_sector, data, (some + per_cd_sector - 1) / per_cd_sector))
            return cd_failed;
        if (!disk_write(to + at - start, data, some))
            return failed();
    }
    for (struct file *file = theirs; file < theirs + FILES; file++)
        if (*file->name) {
            struct file *place = find(file->name);
            place = place ? place : find("");
            *place = *file;
            place->start += to - start;
        }
    return write_list();
}

// Reads the list of files on that disk. Returns the sector of the CD where the disk starts, or 0 if that didn't work.
static uint32_t read_list(uint8_t sector[CD_SECTOR], struct file *theirs) {
    const uint32_t start = find_on_cd(sector), per_cd_sector = CD_SECTOR / SECTOR;
    const struct first_sector *top = (const struct first_sector *)sector;
    return start && cd_read(start, sector, 1) && !memcmp(top->label, label, sizeof label)
        && cd_read(start + top->list / per_cd_sector, theirs, LIST_SECTORS / per_cd_sector) && makes_sense(theirs, (uint32_t)-1)
        ? start : 0;
}

__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_file_request start_request = {
    .id = LIMINE_EXECUTABLE_FILE_REQUEST_ID,
};

// The name of the version that has started from the disk, or NULL if RYGAN comes from a CD.
static const char *running(void) {
    const struct limine_executable_file_response *answer = start_request.response;
    return answer ? answer->executable_file->path : NULL;
}

// Finds the file that starts this version, or returns NULL if the disk doesn't have it.
static struct file *starter(const char *version) {
    char name[NAME_ROOM] = OWN;
    memcpy(name + strlen(name), version, strlen(version));
    memcpy(name + strlen(name), START, sizeof START);
    return find(name);
}

// Whether this file of RYGAN's belongs to a version that can start. One that you have built also needs the one that it's made
// from, because that has its browser and its compiler.
static int is_needed(const char *name) {
    const char *folder = name + sizeof OWN - 1;
    for (int i = 0; i < 2; i++) {
        const char *version = first.versions[i].name;
        size_t length = 0;
        while (version[length] && version[length] == folder[length])
            length++;
        if (length && folder[length] == '/' && (!version[length] || same(version + length, YOURS)))
            return 1;
    }
    return 0;
}

// Deletes the versions that can't start any more. If this folder has just come from a CD, it takes the place of an older one:
// before RYGAN 2.9, all versions shared the folder compiler/. Your own files in there stay.
static const char *clean_up(const char *new) {
    const size_t length = strlen(new);
    int found_some = 0;
    for (struct file *file = files; file < files + FILES; file++) {
        struct file *extra = begins(file->name, OWN) && !is_needed(file->name) ? file
            : length && begins(file->name, new) && begins(file->name + length, "compiler/") ? find(file->name + length) : NULL;
        if (extra) {
            *extra->name = 0;
            found_some = 1;
        }
    }
    return found_some ? write_list() : NULL;
}

const char *file_build(const char *name, const char *data, size_t size) {
    _Static_assert(sizeof BASE YOURS <= sizeof first.versions->name, "The name of this version is too long");
    HOLD(lock);
    if (!begins(name, YOUR_HOME))
        return NOT_YOURS;
    const char *problem = put_anywhere(name, 0, data, size, 0);
    if (problem)
        clean_up("");  // without the rest, the first parts of a RYGAN would only take up room
    if (problem || !ends_with(name, YOURS START))
        return problem;
    struct file *from_cd = starter(first.versions[ends_with(first.versions[0].name, YOURS)].name);
    return write_first_sector(list_at, find(name), from_cd, first.cd) ? clean_up("") : failed();
}

const char *file_unbuild(void) {
    HOLD(lock);
    struct file *left[2];
    if (!files)
        return why_not;
    if (!starter(BASE YOURS))
        return "You haven't built a RYGAN from this version, so there's nothing to undo.\n";
    for (int i = 0; i < 2; i++)
        left[i] = starter(same(first.versions[i].name, BASE YOURS) ? BASE : first.versions[i].name);
    if (!left[0])
        return "The RYGAN from the CD isn't on the disk, so yours has to stay.\n";
    return write_first_sector(list_at, left[0], left[1] != left[0] ? left[1] : NULL, first.cd) ? clean_up("") : failed();
}

// If there's another CD than the last time, this copies its version of RYGAN to the disk and makes it the one that starts. The
// version before that stays, and an older one goes. Each step leaves a disk that still starts, in case the power goes off.
// A CD that came over the internet doesn't count as the last one, or the version from the drive would come back next time.
// shortcut: for a moment there are three versions, 40 MB each. Delete the oldest one first if disks ever get too small for that
static const char *move_in(int is_download, uint8_t *data, size_t room) {
    struct file *theirs = (struct file *)(data + room), *found = NULL;
    struct file *newest = starter(first.versions[0].name), *before = starter(first.versions[1].name);
    if (!newest) {
        newest = before;
        before = NULL;
    }
    if (!write_first_sector(list_at, newest, before, first.cd))  // it's only wrong if the power went off before this, last time
        return failed();

    const uint32_t cd_start = read_list(data, theirs);
    for (struct file *file = theirs; cd_start && file < theirs + FILES; file++)
        if (begins(file->name, OWN) && ends_with(file->name, START)
            && strlen(file->name) < sizeof OWN START - 1 + sizeof first.versions->name)
            found = file;
    if (!found || (!is_download && first.cd == (uint32_t)found->changed))
        return is_download ? "That isn't a CD of RYGAN.\n" : NULL;
    char folder[NAME_ROOM] = "";
    memcpy(folder, found->name, strlen(found->name) - sizeof START + 2);  // with the / at its end
    const char *problem = copy_folder(folder, theirs, cd_start, data, room);
    if (problem)
        return problem;

    struct file *const new = find(found->name), *const mine = running() ? starter(running()) : NULL;
    struct file *const kept = mine && mine != new ? mine : newest != new ? newest : before;
    return write_first_sector(list_at, new, kept, is_download ? first.cd : found->changed) ? clean_up(folder) : failed();
}

// Takes the CD that's in the drive, or this one.
static const char *update(struct cd_response *download) {
    const size_t room = 64 * CD_SECTOR;
    uint8_t *data = memory_take(room + LIST_SECTORS * SECTOR);
    if (!data)
        return no_memory;
    HOLD(lock);
    struct cd_response *const before = memory_cd;
    memory_cd = download ? download : before;
    const char *problem = move_in(download != NULL, data, room);
    memory_cd = before;
    memory_give_back(data);
    return problem;
}

const char *file_update(uint8_t *cd, size_t size) {
    struct cd_response download = { .start = cd, .size = size };
    const char *problem = files ? update(&download) : why_not;
    if (problem)
        return problem;
    print("RYGAN ");
    print(first.versions[0].name);
    print(" is on the disk now. To start it, type: reboot\n");
    if (!running() && !uefi_is_here())
        print("If RYGAN " VERSION " starts again after that, take its CD out of the drive.\n");
    return NULL;
}

void files_update(void) {
    const struct first_sector before = first;
    if (!files_stay())
        return;
    const char *problem = update(NULL);
    if (problem) {
        print("The RYGAN that's on the CD can't move to the disk. ");
        print(problem);
        return;
    }
    if (memory_cd) {  // all of it is on the disk now
        memory_give_back(memory_cd->start);
        memory_cd = NULL;
    }
    if (memcmp(&first, &before, sizeof first)) {
        desktop_terminal();
        print(running() ? "RYGAN restarts now, to start the new version.\n" : uefi_is_here() ? "RYGAN " VERSION " is on the disk now.\n"
            : "RYGAN " VERSION " is on the disk now, so it also starts without its CD.\n");
        if (running()) {
            job_sleep(3 * TICKS_PER_SECOND);  // so you can read it
            reboot();
        }
    }
}

// Gets a folder from RYGAN's CD, unless the disk has exactly the same one. What's in there has to fit this RYGAN, so even
// something newer on the disk makes way.
const char *folder_from_cd(const char *folder) {
    HOLD(lock);
    if (!files)
        return why_not;
    const size_t room = 64 * CD_SECTOR;
    uint8_t *data = memory_take(room + LIST_SECTORS * SECTOR);
    if (!data)
        return no_memory;
    struct file *theirs = (struct file *)(data + room);
    const uint32_t start = read_list(data, theirs);
    const char *problem = start ? copy_folder(folder, theirs, start, data, room) : cd_failed;
    memory_give_back(data);
    return problem;
}

const char *file_of_rygan(const char *name, uint8_t **to, size_t *size) {
    HOLD(lock);
    const struct file *ours = files ? find(name) : NULL;
    if (ours) {
        *size = ours->size;
        *to = memory_take(sectors(*size) * SECTOR);
        if (!*to || disk_read(ours->start, *to, sectors(*size)))
            return *to ? NULL : no_memory;
        memory_give_back(*to);
        return failed();
    }
    uint8_t *data = memory_take(CD_SECTOR + LIST_SECTORS * SECTOR);
    if (!data)
        return no_memory;
    struct file *theirs = (struct file *)(data + CD_SECTOR);
    const uint32_t start = read_list(data, theirs);
    const char *problem = cd_failed;
    for (const struct file *file = theirs; start && file < theirs + FILES; file++)
        if (same(file->name, name)) {
            const size_t count = (file->size + CD_SECTOR - 1) / CD_SECTOR;
            *size = file->size;
            *to = memory_take(count * CD_SECTOR);
            problem = !*to ? no_memory : cd_read(start + file->start / (CD_SECTOR / SECTOR), *to, count) ? NULL : cd_failed;
            if (*to && problem)
                memory_give_back(*to);
            break;
        }
    memory_give_back(data);
    return problem;
}
