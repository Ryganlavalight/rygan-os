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
    char label[104];
    uint64_t lock;         // the first sector of what lock.c keeps there, or 0 if the disk isn't locked
    uint64_t list;         // the first sector of the list
    uint32_t cd;           // when the version from the last CD was built, or 0
    uint8_t free[2];
    uint16_t starts;       // the BIOS wants 0xaa55 here
};
static const char label[104] = "This disk belongs to the operating system RYGAN and has files on it, version 2.\n";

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
static const char no_disk[] = "RYGAN has no disk to keep files on.\n";
static const char *volatile why_not = no_disk;  // apps show it while lock.c waits for a password
static const char full[] = "The list of files is full. Delete one first.\n";
static const char there_already[] = "There already is a file or a folder with that name.\n";
static const char too_long[] = "That name is too long.\n";
static const char disk_full[] = "The disk is full. Delete a file first.\n";
static const char cd_failed[] = "RYGAN's CD isn't in the drive, or it can't be read.\n";
static const char no_memory[] = "There isn't enough memory for that.\n";
static const char not_there[] = "There is no file with that name. Type files to see them all.\n";

// What you delete goes here first, and so does what was in a file before it changed. Between one of these and the file's own name,
// there's the time when that happened, like settings/trash/6b2f4a10/web/index.html. Older versions of RYGAN only see more files.
#define TRASH    SETTINGS "trash/"
#define OLDER    SETTINGS "older/"
#define TIME     8               // so many digits: the seconds since 1970, and the letters of hexadecimal numbers are small
#define VERSIONS 10              // of each file, at most. The oldest one makes way for the next,
#define APART    600             // and there are at least this many seconds between what's in one and in the next
#define KEPT     "That's in the trash or an older version, so it stays as it is. Bring it back first.\n"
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

// The bootloader has to read these, so they're never encrypted.
static int is_plain(const char *name) {
    return begins(name, OWN) && ends_with(name, START);
}

static int read_from(const struct file *file, uint64_t at, void *to, uint64_t count) {
    return (is_plain(file->name) ? disk_read_plain : disk_read)(file->start + at, to, count);
}

static int write_to(const struct file *file, uint64_t at, const void *from, uint64_t count) {
    return (is_plain(file->name) ? disk_write_plain : disk_write)(file->start + at, from, count);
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

// The name that this file had before it went into the trash or became an older version. NULL if it isn't in that folder.
static const char *name_before(const char *name, const char *folder) {
    if (!begins(name, folder))
        return NULL;
    name += strlen(folder);
    for (int i = 0; i < TIME; i++, name++)
        if ((*name < '0' || *name > '9') && (*name < 'a' || *name > 'f'))
            return NULL;
    return name[0] == '/' && name[1] ? name + 1 : NULL;
}

static int is_kept(const char *name) {
    return name_before(name, TRASH) || name_before(name, OLDER);
}

static uint64_t time_of(const char *name, const char *folder) {
    uint64_t time = 0;
    for (const char *c = name + strlen(folder); *c != '/'; c++)
        time = time * 16 + *c - (*c > '9' ? 'a' - 10 : '0');
    return time;
}

// Writes the name for a file that goes into one of these folders. Returns 0 if that's too long.
static int name_kept(char to[NAME_ROOM], const char *folder, uint64_t time, const char *name) {
    const size_t start = strlen(folder), length = strlen(name);
    if (start + TIME + 1 + length >= NAME_ROOM)
        return 0;
    memcpy(to, folder, start);
    memset(to + start, '0', TIME);
    digits(to + start + TIME, (uint32_t)time, 16);
    to[start + TIME] = '/';
    memcpy(to + start + TIME + 1, name, length + 1);
    return 1;
}

// Whether this is the folder, which ends with a /, or something in it.
static int is_in(const char *name, const char *folder) {
    return begins(name, folder) || (begins(folder, name) && strlen(name) + 1 == strlen(folder));
}

// RYGAN's own files and its settings change all the time, and if you delete one of those, it should be gone. What's in the folder
// linux belongs to the programs there, and what's in output is what programs print while they work.
int file_is_yours(const char *name) {
    return !is_in(name, SETTINGS) && !is_in(name, OWN) && !is_in(name, "linux/") && !is_in(name, "output/") && !is_in(name, "saves/");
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

// Finds a place on the disk where nothing is, or returns 0 if there is none. If `all` is 0, what's in the trash and older versions
// don't count.
static uint64_t find_gap(uint64_t count, int all) {
    uint64_t start = 1;
    for (int i = 0, clear = 0; clear <= FILES + 1; i = (i + 1) % (FILES + 2)) {  // until nothing was in the way for a whole round
        uint64_t from = list_at, end = list_at + LIST_SECTORS;  // FILES stands for the list itself,
        if (i > FILES) {                                        // and the next one for the lock
            from = first.lock;
            end = from ? from + LOCK_SECTORS : 0;
        } else if (i < FILES) {
            from = files[i].start;
            end = *files[i].name && (all || !is_kept(files[i].name)) ? from + sectors(files[i].size) : 0;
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

// Finds the file that went into this folder first.
static struct file *oldest_in(const char *folder) {
    struct file *oldest = NULL;
    for (struct file *file = files; file < files + FILES; file++)
        if (name_before(file->name, folder) && (!oldest || time_of(file->name, folder) < time_of(oldest->name, folder)))
            oldest = file;
    return oldest;
}

// Finds a place on the disk, and makes sure that the list has room for so many new files. If there isn't enough, older versions make
// way, and then what's in the trash, the oldest first. Returns what went wrong, or NULL.
static const char *find_room(uint64_t count, size_t entries, int may_drop, uint64_t *place) {
    size_t free = 0, kept = 0;
    for (struct file *file = files; file < files + FILES; file++) {
        free += !*file->name;
        kept += is_kept(file->name);
    }
    if (free + (may_drop ? kept : 0) < entries)
        return full;
    if (!find_gap(count, !may_drop))  // then all of them would go for nothing
        return disk_full;
    for (;; free++) {
        *place = free < entries ? 0 : find_gap(count, 1);
        if (*place)
            return NULL;
        struct file *oldest = oldest_in(OLDER);
        oldest = oldest ? oldest : oldest_in(TRASH);
        const char *problem = oldest ? change(oldest, (struct file){ 0 }) : disk_full;
        if (problem)
            return problem;
    }
}

// Whether there is nothing in the first MB of the disk. Other systems leave their marks there.
static int is_empty(void) {
    uint64_t data[SECTOR / 8];
    for (uint32_t sector = 0; sector < disk_sectors && sector < 2048; sector++) {
        if (!disk_read_plain(sector, data, 1))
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
    if (newest && !read_from(newest, 0, &new, 1))  // the first sector of that file has the code
        return 0;
    for (int i = 0; i < 2 && both[i]; i++) {
        new.versions[i].start = both[i]->start;
        new.versions[i].sectors = sectors(both[i]->size);
        memcpy(new.versions[i].name, both[i]->name + sizeof OWN - 1, strlen(both[i]->name) - sizeof OWN START + 1);
    }
    memcpy(new.label, label, sizeof label);
    new.list = list;
    new.lock = first.lock;
    new.cd = newest ? cd : 0;
    if (!memcmp(&new, &first, sizeof new))
        return 1;
    first = new;
    return disk_write_plain(0, &new, 1);
}

// Gives an old disk the new list, which has room for more files and longer names. The old one stays as it is until the first
// sector says where the new one is, and that sector changes as a whole. So nothing gets lost if the power goes off meanwhile.
static const char *convert(void) {
    uint64_t place = find_gap(LIST_SECTORS, 1);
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
    if (!disk_read_plain(0, &first, 1))
        return "but it can't be read";
    const int is_ours = !memcmp(first.label, label, sizeof label), is_old = !memcmp(&first, old_label, sizeof first);
    is_new = !is_ours && !is_old;
    if (is_new && !is_empty())
        return "but something else is on it, so RYGAN leaves it alone";
    if (is_new && !is_vm())  // on a real PC, this could be a mistake that nobody can take back
        return "but it's empty, and RYGAN only takes empty disks of VMs";
    if (is_new && !write_first_sector(1, NULL, NULL, 0))  // the disk is new, so the list after this sector is empty already
        return "but it can't be written to";

    if (is_ours && first.lock) {
        print("locked.\n");
        why_not = "The disk is locked. Type your password in the terminal first.\n";
        file_changes++;  // so that the Files app shows that
        const char *problem = lock_open(first.lock);
        why_not = no_disk;
        file_changes++;
        print("Disk: ");
        if (problem)
            return problem;
    }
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

// The first sector changes as a whole, so the disk either has the lock afterwards or not.
static int set_lock(uint64_t place) {
    first.lock = place;
    return disk_write_plain(0, &first, 1);
}

// Encrypts or decrypts the next piece of the disk. What the bootloader reads stays as it is, and so does the lock itself.
// Returns 0 if there's nothing left to do.
static int go_on(void) {
    const uint64_t at = lock_place();
    uint64_t end = disk_sectors;
    if (!files || !first.lock)
        return 0;
    if (at == disk_sectors) {
        if (lock_opens()) {
            if (!set_lock(0))
                failed();
            lock_forget();
        }
        return 0;
    }
    for (int i = 0; i < FILES + 2; i++) {
        uint64_t from = 0, to = 1;
        if (i < FILES) {
            if (!is_plain(files[i].name))
                continue;
            from = files[i].start;
            to = from + sectors(files[i].size);
        } else if (i == FILES) {
            from = first.lock;
            to = from + LOCK_SECTORS;
        }
        if (at >= from && at < to) {
            if (!lock_skip(to))
                failed();
            return files != NULL;
        }
        end = from > at && from < end ? from : end;
    }
    if (!lock_go_on(end))
        failed();
    return files != NULL;
}

static volatile int goes_on;

static void work(void) {
    for (int more = 1; more; job_sleep(2)) {  // while it sleeps, others can have the files
        HOLD(lock);
        goes_on = more = go_on();
    }
    job_end();
}

static void start_work(void) {
    if (goes_on || !first.lock || (!lock_opens() && lock_place() == disk_sectors))
        return;
    goes_on = 1;
    if (!job_start(work, NULL))
        goes_on = 0;  // there isn't enough memory, so it goes on the next time
}

const char *files_lock(void) {
    HOLD(lock);
    uint64_t place = first.lock;
    if (!files)
        return why_not;
    const char *problem = place ? NULL : find_room(LOCK_SECTORS, 0, 1, &place);
    if (problem)
        return problem;
    if (!lock_put(place) || (!first.lock && !set_lock(place)))
        return failed();
    start_work();
    return NULL;
}

const char *files_unlock(void) {
    HOLD(lock);
    if (!files)
        return why_not;
    if (!lock_take_away())
        return failed();
    start_work();
    return NULL;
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
    lock_forget();
    disk_in_memory(start);
    is_in_memory = !open();
    if (is_in_memory)
        programs_start(NULL);
    return is_in_memory;
}

static void start_disk(void) {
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
        count += *files[i].name && !is_folder(files[i].name) && !is_kept(files[i].name);
    if (!problem)
        print_number(count);
    print(problem ? problem : count == 1 ? " file" : " files");
    if (!problem)
        start_work();
    print(problem && use_memory() ? ONLY_IN_MEMORY : ".\n");
}

void files_start(void) {
    start_disk();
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
        if (!*file->name || is_folder(file->name) || is_kept(file->name))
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
            *count += !is_kept(list[i].name);
        }
    return size;
}

uint64_t file_changed(const char *name) {
    HOLD(lock);
    const struct file *file = files ? find(name) : NULL;
    return file ? file->changed : 0;
}

// Keeps what's in a file, before something else takes its place. The new entry in the list leads to the same place on the disk until
// the other one changes. Usually, only one of many changes in a short time counts, and there are only so many versions.
enum { SOMETIMES, ALWAYS, ALWAYS_AND_ALL };
static const char *keep_version(const struct file *old, int when) {
    struct file new = *old, *newest = NULL, *oldest = NULL;
    size_t count = 0;
    uint64_t time = clock_now();
    if (!old->size || !file_is_yours(old->name) || ends_with(old->name, PROGRAM_ENDING))
        return NULL;
    for (struct file *file = files; file < files + FILES; file++) {
        const char *name = name_before(file->name, OLDER);
        if (!name || strlen(name) != strlen(old->name) || !begins(name, old->name))
            continue;
        count++;
        newest = !newest || time_of(file->name, OLDER) > time_of(newest->name, OLDER) ? file : newest;
        oldest = !oldest || time_of(file->name, OLDER) < time_of(oldest->name, OLDER) ? file : oldest;
    }
    if (when == SOMETIMES && newest && old->changed - newest->changed < APART)  // if someone has set the clock back, that's a huge number
        return NULL;
    do
        if (!name_kept(new.name, OLDER, time++, old->name))
            return NULL;
    while (find(new.name));
    struct file *place = count >= VERSIONS && when != ALWAYS_AND_ALL ? oldest : find("");
    return place ? change(place, new) : NULL;
}

// Writes a file that starts with the first `kept` bytes of the old one, if there is one. All of it goes to a new place on
// the disk before the list changes. So if RYGAN stops halfway, the old one is still there.
static const char *put_anywhere(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new,
                                int keeps) {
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
        if (!copy_name(new.name, name))
            return too_long;
    }
    kept = kept < old.size ? kept : old.size;
    new.size = kept + length;
    new.changed = clock_now();
    const char *problem = find_room(sectors(new.size), !file, 1, &new.start);
    if (problem)
        return problem;
    file = file ? file : find("");
    char *data = memory_take(new.size + SECTOR);  // with room to fill up the last sector
    if (!data)
        return "There isn't enough memory for such a big file.\n";
    int works = !kept || read_from(&old, 0, data, sectors(kept));
    memcpy(data + kept, text, length);
    if (works && keeps == ALWAYS && old.size == length) {  // maybe nothing changes, like in most files when a backup comes back
        char *before = memory_take(new.size + SECTOR);
        works = !before || read_from(&old, 0, before, sectors(length));
        const int is_same = before && works && !memcmp(before, text, length);
        if (before)
            memory_give_back(before);
        if (is_same) {
            memory_give_back(data);
            return NULL;
        }
    }
    works = works && write_to(&new, 0, data, sectors(new.size));
    memory_give_back(data);
    if (works && kept < old.size)  // otherwise, all of it is still there
        problem = keep_version(&old, keeps);
    return !works ? failed() : problem ? problem : change(file, new);
}

static const char *put(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new, int keeps) {
    if (tree_has(name))
        return tree_put(name, kept, text, length, must_be_new);
    if (begins(name, LINUX "part-")) {  // it comes back from a backup
        const char *problem = tree_rest();
        if (problem)
            return problem;
    }
    HOLD(lock);
    return begins(name, OWN) ? NOT_YOURS : is_kept(name) ? KEPT : put_anywhere(name, kept, text, length, must_be_new, keeps);
}

const char *file_add(const char *name, const char *text, size_t length) {
    return put(name, -1, text, length, 0, SOMETIMES);
}

const char *file_save(const char *name, const char *text, size_t length) {
    return put(name, 0, text, length, 0, SOMETIMES);
}

const char *file_replace(const char *name, const char *text, size_t length) {
    return put(name, 0, text, length, 0, ALWAYS);
}

const char *file_new(const char *name) {
    return put(name, 0, "", 0, 1, SOMETIMES);
}

// Looks a file up. Returns what's wrong, or NULL.
static const char *look_up(const char *name, struct file **file) {
    *file = files ? find(name) : NULL;
    if (*file && *name)
        return NULL;
    return files ? not_there : why_not;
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
        if (!read_from(file, at / SECTOR, text, 1))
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
    return !file || read_from(file, 0, to, sectors(*size)) ? NULL : failed();
}

// Puts a file or a folder into the trash. If its name is too long with the time in front, it loses the folders that it's in.
static const char *throw_away(struct file *file, uint64_t time) {
    const size_t most = NAME_ROOM - sizeof TRASH - TIME - 1;
    const char *name = file->name;
    struct file new = *file;
    while (strlen(name) > most) {
        const char *inner = name;
        while (*inner && *inner != '/')
            inner++;
        name = inner[0] && inner[1] ? inner + 1 : name + strlen(name) - most;
        while (((uint8_t)*name & 0xc0) == 0x80)  // not in the middle of a letter
            name++;
    }
    while (name_kept(new.name, TRASH, time, name) && find(new.name))
        time++;
    return change(file, new);
}

static const char *delete(const char *name, int with_contents, int for_good) {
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
        return not_there;
    if (inside && !with_contents)
        return "That folder isn't empty. Delete what's in it first, or use the Files app.\n";
    const char *problem = NULL;
    uint64_t time = clock_now();
    for (struct file *file = files; file < files + FILES; file++)  // nothing else in the trash has this time
        if (name_before(file->name, TRASH) && time_of(file->name, TRASH) == time) {
            time++;
            file = files - 1;
        }
    for (struct file *file = files; !problem && file < files + FILES; file++)
        if (belongs(file, clean))
            problem = for_good || !file_is_yours(clean) ? change(file, (struct file){ 0 }) : throw_away(file, time);
    return problem;
}

const char *file_delete(const char *name, int with_contents) {
    return delete(name, with_contents, 1);
}

const char *file_trash(const char *name, int with_contents) {
    return delete(name, with_contents, 0);
}

// Puts an item into a list with the newest first.
static void add_by_time(struct item *items, size_t count, struct item new) {
    for (; count && items[count - 1].when < new.when; count--)
        items[count] = items[count - 1];
    items[count] = new;
}

size_t trash_list(struct item items[FILES]) {
    HOLD(lock);
    size_t count = 0;
    for (struct file *file = files; files && file < files + FILES; file++) {
        const char *name = name_before(file->name, TRASH);
        if (!name)
            continue;
        struct item new = { .size = file->size, .when = time_of(file->name, TRASH) }, *item = items;
        while (item < items + count && item->when != new.when)
            item++;
        if (item == items + count) {
            memcpy(new.name, name, strlen(name) + 1);
            add_by_time(items, count++, new);
            continue;
        }
        size_t length = 0;  // these came from the same folder, and that's what the list shows
        for (size_t i = 0; name[i] && name[i] == item->name[i]; i++)
            length = name[i] == '/' ? i + 1 : length;
        item->name[length ? length : strlen(item->name)] = 0;
        item->size += file->size;
    }
    return count;
}

const char *trash_restore(uint64_t when) {
    HOLD(lock);
    const char *problem = files ? NULL : why_not;
    int found = 0;
    for (int moves = 0; moves < 2; moves++)  // first, it only looks whether all of them have room there
        for (struct file *file = files; !problem && file < files + FILES; file++) {
            const char *name = name_before(file->name, TRASH);
            struct file back = *file;
            if (!name || time_of(file->name, TRASH) != when)
                continue;
            found = 1;
            copy_name(back.name, name);
            problem = check_new(back.name);
            const int is_double = problem == there_already && is_folder(name) && !find(back.name);  // the folder is there again
            problem = is_double ? NULL : problem;
            memcpy(back.name, name, strlen(name) + 1);
            if (!problem && moves)
                problem = change(file, is_double ? (struct file){ 0 } : back);
        }
    return problem || found ? problem : "That isn't in the trash any more.\n";
}

const char *trash_delete(uint64_t when) {
    HOLD(lock);
    const char *problem = files ? NULL : why_not;
    for (struct file *file = files; !problem && file < files + FILES; file++)
        if (name_before(file->name, TRASH) && (!when || time_of(file->name, TRASH) == when))
            problem = change(file, (struct file){ 0 });
    for (struct file *file = files; !problem && file < files + FILES; file++) {  // if a file is gone for good, so are its versions
        const char *name = name_before(file->name, OLDER);
        int is_there = !name || find(name);
        for (struct file *other = files; !is_there && other < files + FILES; other++)
            is_there = name_before(other->name, TRASH) && same(name_before(other->name, TRASH), name);
        if (!is_there)
            problem = change(file, (struct file){ 0 });
    }
    return problem;
}

// Whether this is an older version of the file with this name.
static int is_version(const struct file *file, const char *name) {
    const char *before = name_before(file->name, OLDER);
    return before && strlen(before) == strlen(name) && begins(before, name);
}

size_t older_list(const char *name, struct item items[FILES]) {
    HOLD(lock);
    size_t count = 0;
    for (struct file *file = files; files && file < files + FILES; file++)
        if (is_version(file, name)) {
            struct item new = { .size = file->size, .when = time_of(file->name, OLDER) };
            memcpy(new.name, name, strlen(name) + 1);
            add_by_time(items, count++, new);
        }
    return count;
}

const char *older_restore(const char *name, uint64_t when) {
    HOLD(lock);
    struct file *version = files, *file = files ? find(name) : NULL;
    if (!files)
        return why_not;
    while (version < files + FILES && (!is_version(version, name) || time_of(version->name, OLDER) != when))
        version++;
    if (version == files + FILES)
        return "RYGAN doesn't have that version any more.\n";
    struct file new = { .size = version->size, .start = version->start, .changed = clock_now() };
    const char *problem = file ? keep_version(file, ALWAYS_AND_ALL) : check_new(name);  // so you can also change your mind
    file = file ? file : find("");
    if (problem || !file)
        return problem ? problem : full;
    memcpy(new.name, name, strlen(name) + 1);
    problem = change(file, new);
    return problem ? problem : change(version, (struct file){ 0 });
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
    const char *problem = begins(new.name, OWN) ? NOT_YOURS : is_kept(new.name) ? KEPT : check_new(new.name);
    uint64_t gap;
    problem = problem ? problem : find_room(0, 1, 1, &gap);
    if (problem)
        return problem;
    new.name[strlen(new.name)] = '/';
    return change(find(""), new);
}

// Copies what's in a file to another place on the disk.
static const char *copy(const struct file *from, struct file to, int may_drop) {
    const uint64_t most = 128;  // sectors at a time
    uint64_t count = sectors(from->size);
    const char *problem = find_room(count, 1, may_drop, &to.start);
    if (problem)
        return problem;
    char *data = memory_take(most * SECTOR);
    if (!data)
        return "There isn't enough memory to copy that.\n";
    int works = 1;
    for (uint64_t at = 0, some; works && at < count; at += some) {
        some = count - at < most ? count - at : most;
        works = read_from(from, at, data, some) && write_to(&to, at, data, some);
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
    size_t old_length = strlen(old), new_length = strlen(new), found = 0;
    if (begins(new, old) && new[old_length] == '/')
        return "A folder can't go into itself.\n";
    const int is_same = !keep && old_length == new_length && begins(new, old);  // only its capitals change
    const int is_source_kept = is_kept(old);  // then nothing in there makes way for the copy
    const char *problem = begins(new, OWN) ? NOT_YOURS : is_kept(new) ? KEPT : is_same ? NULL : check_new(new);
    if (problem)
        return problem;
    for (struct file *file = files; file < files + FILES; file++) {
        if (belongs(file, old) && (is_source_kept || !keep || !is_kept(file->name))) {
            if (begins(file->name, OWN) && !keep)
                return NOT_YOURS;
            found++;
            if (strlen(file->name) - old_length + new_length >= NAME_ROOM)
                return too_long;
        }
    }
    uint64_t gap;
    if (!found)
        return not_there;
    if (keep && (problem = find_room(0, found, !is_source_kept, &gap)))
        return problem;
    for (struct file *file = files; !problem && file < files + FILES; file++)
        if (belongs(file, old) && (is_source_kept || !keep || !is_kept(file->name))) {
            struct file moved = { .size = file->size, .start = file->start, .changed = file->changed };
            memcpy(moved.name, new, new_length);
            memcpy(moved.name + new_length, file->name + old_length, strlen(file->name) - old_length);
            problem = keep ? copy(file, moved, !is_source_kept) : change(file, moved);
        }
    for (struct file *file = files; !problem && !keep && file < files + FILES; file++) {  // older versions go by the new name, too
        const char *name = name_before(file->name, OLDER);
        struct file inner = { 0 }, moved = *file;
        memcpy(inner.name, name ? name : "", name ? strlen(name) : 0);
        if (!belongs(&inner, old) || strlen(name) - old_length + new_length >= NAME_ROOM)
            continue;
        memcpy(inner.name, new, new_length);
        memcpy(inner.name + new_length, name + old_length, strlen(name + old_length) + 1);
        if (name_kept(moved.name, OLDER, time_of(file->name, OLDER), inner.name) && !find(moved.name))
            problem = change(file, moved);
    }
    return problem;
}

const char *file_room(const char *name, uint64_t size) {
    HOLD(lock);
    struct file new = { .size = size, .changed = clock_now() };
    if (!files)
        return why_not;
    const char *problem = check_new(name);
    problem = problem ? problem : find_room(sectors(size), 1, 1, &new.start);
    if (problem)
        return problem;
    copy_name(new.name, name);
    return change(find(""), new);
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

// Writes some sectors to the disk. Those between the last two numbers are for the bootloader.
static int write_run(uint64_t place, const uint8_t *data, uint64_t count, uint64_t plain, uint64_t plain_end) {
    for (uint64_t some; count; count -= some, place += some, data += some * SECTOR) {
        const int is_plain = place >= plain && place < plain_end;
        const uint64_t end = is_plain ? plain_end : place < plain ? plain : place + count;
        some = end - place < count ? end - place : count;
        if (!(is_plain ? disk_write_plain : disk_write)(place, data, some))
            return 0;
    }
    return 1;
}

// Copies a folder from a disk that's on the CD, from this sector on, to our own disk. `theirs` is that disk's list of files.
static const char *copy_folder(const char *folder, struct file *theirs, uint32_t cd_start, uint8_t *data, size_t room) {
    const uint32_t per_cd_sector = CD_SECTOR / SECTOR;
    uint64_t start = -1, end = 0, plain = 0, plain_end = 0;
    size_t missing = 0, other = 0;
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
        if (is_plain(file->name)) {
            plain = file->start;
            plain_end = plain + sectors(file->size);
        }
        start = file->start < start ? file->start : start;
        end = file->start + sectors(file->size) > end ? file->start + sectors(file->size) : end;
    }
    if (!missing && !other)
        return end ? NULL : "This CD doesn't have that folder.\n";
    uint64_t to;
    const char *problem = find_room(end - start, missing, 1, &to);
    if (problem)
        return problem;

    print("Copying the folder ");
    print(folder);
    print(" to the disk.\n");
    for (uint64_t at = start, some; at < end; at += some) {  // all of these files are next to each other
        some = end - at < room / SECTOR ? end - at : room / SECTOR;
        if (!cd_read(cd_start + at / per_cd_sector, data, (some + per_cd_sector - 1) / per_cd_sector))
            return cd_failed;
        if (!write_run(to + at - start, data, some, to + plain - start, to + plain_end - start))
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
    const char *problem = put_anywhere(name, 0, data, size, 0, SOMETIMES);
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
    if (memcmp(first.versions, before.versions, sizeof first.versions)) {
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
        if (!*to || read_from(ours, 0, *to, sectors(*size)))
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
