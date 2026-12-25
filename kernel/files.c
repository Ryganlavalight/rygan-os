// Files, kept on the disk in RYGAN's own format. The first sector says that the disk is RYGAN's. Then comes the list of
// files, and after that the files themselves, each in one piece.
#include "kernel.h"

#define FILES 256  // the most there can be

struct file {
    char name[48];   // empty if this place in the list is free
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

// From now on RYGAN leaves the disk alone. It could still answer late, and that answer mustn't pass for the next one.
static const char *failed(void) {
    files = NULL;
    return why_not = "The disk failed. Restart RYGAN before you try again.\n";
}

static uint64_t sectors(uint64_t bytes) {
    return (bytes + SECTOR - 1) / SECTOR;
}

static char small(char c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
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
    if (!is_ours && !disk_write(0, label, 1))  // the disk is new, so the list after the label is empty already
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
    if (!problem)
        programs_start();
    if (!problem && !files)
        problem = "but it failed";
    int count = 0;
    for (int i = 0; !problem && i < FILES; i++)
        count += *files[i].name != 0;
    if (!problem)
        print_number(count);
    print(problem ? problem : count == 1 ? " file" : " files");
    print(".\n");
}

void files_print(void) {
    HOLD(lock);
    int count = 0;
    for (struct file *file = files; files && file < files + FILES; file++)
        if (*file->name) {
            char size[] = "            ";
            digits(size + sizeof size - 1, file->size, 10);
            print(size);
            print(" bytes  ");
            print(file->name);
            print("\n");
            count++;
        }
    if (!count)
        print(files ? "There are no files yet. To start one, type something like: write shopping milk\n" : why_not);
}

uint64_t files_size(uint64_t *count) {
    struct file *list = files;  // another job may find out that the disk failed
    uint64_t size = *count = 0;
    for (int i = 0; list && i < FILES; i++)
        if (*list[i].name) {
            size += list[i].size;
            ++*count;
        }
    return size;
}

// Writes a file that starts with the first `kept` bytes of the old one, if there is one. All of it goes to a new place on
// the disk before the list changes. So if RYGAN stops halfway, the old one is still there.
static const char *put(const char *name, uint64_t kept, const char *text, size_t length) {
    HOLD(lock);
    if (!files)
        return why_not;
    struct file *file = find(name), old = { 0 }, new = { 0 };
    if (file) {
        old = new = *file;
    } else {
        file = find("");
        if (!file)
            return "The list of files is full. Delete one first.\n";
        for (size_t i = 0; name[i]; i++) {
            if (i == sizeof new.name - 1)
                return "That name is too long.\n";
            new.name[i] = name[i];
        }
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
    return put(name, -1, text, length);
}

const char *file_save(const char *name, const char *text, size_t length) {
    return put(name, 0, text, length);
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

const char *file_delete(const char *name) {
    HOLD(lock);
    struct file *file;
    const char *problem = look_up(name, &file);
    return problem ? problem : change(file, (struct file){ 0 });
}
