// Files, kept on the disk in RYGAN's own format. The first sector says that the disk is RYGAN's. Then comes the list of
// files, and after that the files themselves, each in one piece.
// Folders are a part of the names, like web/index.html. A name that ends with a / is an empty folder, or one that was.
// shortcut: a name has 47 characters with all its folders, make the list bigger when that's too short
#include "kernel.h"

struct file {
    char name[NAME_ROOM];  // empty if this place in the list is free
    uint64_t size;   // in bytes
    uint64_t start;  // its first sector
};
#define PER_SECTOR   (SECTOR / sizeof(struct file))
#define FIRST_SECTOR (1 + FILES / PER_SECTOR)  // the first one after the list

static const char label[SECTOR] = "This disk belongs to the operating system RYGAN and has files on it, version 1.\n";

static struct file *files;  // a copy of the list, or NULL if there is no disk to use
static char lock;           // whoever works with the files has it
volatile uint64_t file_changes;
static const char *why_not = "RYGAN has no disk to keep files on.\n";
static const char full[] = "The list of files is full. Delete one first.\n";
static const char there_already[] = "There already is a file or a folder with that name.\n";
static const char too_long[] = "That name is too long.\n";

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

// Finds a place on the disk where no file is, or returns 0 if there is none.
static uint64_t find_gap(uint64_t count) {
    uint64_t start = FIRST_SECTOR;
    for (int i = 0; i < FILES; i++) {
        uint64_t end = files[i].start + sectors(files[i].size);
        if (*files[i].name && files[i].start < start + count && start < end) {
            start = end;  // this file is in the way, so try the place after it and look at all the files again
            i = -1;
        }
    }
    return start + count <= disk_sectors ? start : 0;
}

// Changes one place in the list. The disk writes a sector either whole or not at all, so the list is never half changed.
static const char *change(struct file *file, struct file to) {
    *file = to;
    file_changes++;
    size_t sector = (file - files) / PER_SECTOR;
    return disk_write(1 + sector, files + sector * PER_SECTOR, 1) ? NULL : failed();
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

static int is_new;  // 1 if the disk was empty when RYGAN started

// Reads the list of files. Returns what's wrong with the disk, or NULL.
static const char *open(void) {
    char start[SECTOR];
    if (!disk_read(0, start, 1))
        return "but it can't be read";
    int is_ours = 1;
    for (int i = 0; i < SECTOR; i++)
        is_ours &= start[i] == label[i];
    if (!is_ours && !is_empty())
        return "but something else is on it, so RYGAN leaves it alone";
    is_new = !is_ours;
    if (is_new && !disk_write(0, label, 1))  // the disk is new, so the list after the label is empty already
        return "but it can't be written to";

    struct file *list = memory_take(FILES * sizeof *list);
    if (!list || !disk_read(1, list, FILES / PER_SECTOR))
        return "but its list of files can't be read";
    for (struct file *file = list; file < list + FILES; file++)
        if (*file->name && (file->name[sizeof file->name - 1] || file->start < FIRST_SECTOR || file->start > disk_sectors
            || file->size > (disk_sectors - file->start) * SECTOR))
            return "but its list of files is damaged, so RYGAN leaves it alone";
    files = list;
    return NULL;
}

void files_start(void) {
    print("Disk: ");
    if (!disk_start()) {
        print("none, so RYGAN can't keep files. It needs an IDE disk.\n");
        return;
    }
    print_number(disk_sectors / ((1 << 20) / SECTOR));
    print(" MB, ");
    const char *problem = open();
    if (!problem && is_new)
        programs_start();
    if (!problem && !files)
        problem = "but it failed";
    int count = 0;
    for (int i = 0; !problem && i < FILES; i++)
        count += *files[i].name && !is_folder(files[i].name);
    if (!problem)
        print_number(count);
    print(problem ? problem : count == 1 ? " file" : " files");
    print(".\n");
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
    HOLD(lock);
    return files && *name && !is_folder(name) && find(name);
}

const char *files_problem(void) {
    return files ? NULL : why_not;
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
static const char *put(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new) {
    HOLD(lock);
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
    new.start = find_gap(sectors(new.size));
    if (!new.start)
        return "The disk is full. Delete a file first.\n";
    char *data = memory_take(new.size + SECTOR);  // with room to fill up the last sector
    if (!data)
        return "There isn't enough memory for such a big file.\n";
    int works = disk_read(old.start, data, sectors(kept));
    memcpy(data + kept, text, length);
    works = works && disk_write(new.start, data, sectors(new.size));
    memory_give_back(data);
    return works ? change(file, new) : failed();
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

const char *file_print(const char *name) {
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
    HOLD(lock);
    char clean[NAME_ROOM];
    if (!files)
        return why_not;
    if (!copy_name(clean, name))
        clean[0] = 0;
    int found = 0, inside = 0;
    for (struct file *file = files; *clean && file < files + FILES; file++)
        if (belongs(file, clean)) {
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
    HOLD(lock);
    struct file new = { .start = FIRST_SECTOR };
    if (!files)
        return why_not;
    if (!copy_name(new.name, name))
        return *name ? too_long : "A folder needs a name, like: folder pictures\n";
    const char *problem = check_new(new.name);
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
        return "The disk is full. Delete a file first.\n";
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

const char *file_move(const char *from, const char *to, int keep) {
    HOLD(lock);
    char old[NAME_ROOM], new[NAME_ROOM];
    if (!files)
        return why_not;
    if (!copy_name(old, from) || !copy_name(new, to))
        return *from && *to ? too_long : "That takes two names: the old one and the new one.\n";
    size_t old_length = strlen(old), new_length = strlen(new), found = 0, free = 0;
    if (begins(new, old) && new[old_length] == '/')
        return "A folder can't go into itself.\n";
    const char *problem = check_new(new);
    if (problem)
        return problem;
    for (struct file *file = files; file < files + FILES; file++) {
        free += !*file->name;
        if (belongs(file, old)) {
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
            struct file moved = { .size = file->size, .start = file->start };
            memcpy(moved.name, new, new_length);
            memcpy(moved.name + new_length, file->name + old_length, strlen(file->name) - old_length);
            problem = keep ? copy(file, moved) : change(file, moved);
        }
    return problem;
}
