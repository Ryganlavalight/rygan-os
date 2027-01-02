// Tries what happens to the files if the power goes off, at every single sector that RYGAN writes. Run test-safe.sh.
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/files.c"

// The disk. The power goes off right before one of its sectors gets written.
static uint8_t *disk, *at_start;
uint32_t disk_sectors;
static uint32_t until_cut;        // how many more sectors get written until then
static jmp_buf power_off;
static uint64_t now = 1798761600;  // January 1, 2027

int disk_start(void) { return 1; }
void disk_in_memory(uint32_t sector) { (void)sector; }
int disk_read(uint32_t sector, void *to, uint32_t count) {
    if ((uint64_t)sector + count > disk_sectors)
        return 0;
    memcpy(to, disk + (size_t)sector * SECTOR, (size_t)count * SECTOR);
    return 1;
}
int disk_write(uint32_t sector, const void *from, uint32_t count) {
    if ((uint64_t)sector + count > disk_sectors)
        return 0;
    for (; count--; sector++, from = (const uint8_t *)from + SECTOR) {
        if (!until_cut--)
            longjmp(power_off, 1);
        memcpy(disk + (size_t)sector * SECTOR, from, SECTOR);
    }
    return 1;
}
int cd_read(uint32_t sector, void *to, uint32_t count) { (void)sector, (void)to, (void)count; return 0; }

// The rest of RYGAN that files.c needs.
struct cd_response *memory_cd;
char *digits(char *end, uint64_t number, int base) {
    do
        *--end = "0123456789abcdef"[number % base];
    while (number /= base);
    return end;
}
char *job_hold(char *at) { *at = 1; return at; }
void job_let_go(char **at) { **at = 0; }
void job_sleep(uint64_t count) { (void)count; }
void *memory_take(size_t bytes) { return calloc(1, bytes + !bytes); }
void memory_give_back(void *block) { free(block); }
uint64_t clock_now(void) { return now; }
void print(const char *text) { (void)text; }
void print_number(uint64_t number) { (void)number; }
void programs_start(void) { }
void desktop_terminal(void) { }
void reboot(void) { }
int uefi_is_here(void) { return 0; }

#define CHECK(what) do { if (!(what)) { printf("Line %d: this isn't right: %s\n", __LINE__, #what); exit(1); } } while (0)
#define WORKS(call) do { const char *why = call; if (why) { printf("Line %d: %s: %s", __LINE__, #call, why); exit(1); } } while (0)

static void start(void) {
    free(files);
    files = NULL;
    memset(&first, 0, sizeof first);
    lock = 0;
    until_cut = -1;
    files_start();
    if (!files) {
        printf("The disk doesn't open any more: %s\n", why_not);
        exit(1);
    }
}

// Whether a file has this in it.
static int has(const char *name, const char *text) {
    static char data[1 << 20];
    size_t size;
    return file_exists(name) && !file_load(name, data, sizeof data, &size) && size == strlen(text) && !memcmp(data, text, size);
}

// Whether the files with this name in the trash or under the older versions have this in them.
static int has_kept(const char *folder, const char *name, const char *text) {
    for (struct file *file = files; file < files + FILES; file++)
        if (name_before(file->name, folder) && same(name_before(file->name, folder), name) && has(file->name, text))
            return 1;
    return 0;
}

static void save(const char *name, const char *text) { WORKS(file_save(name, text, strlen(text))); }

static char long_name[NAME_ROOM];

static void fill(void) {
    memset(long_name, 'n', NAME_ROOM - 2);
    memcpy(long_name, "downloads/", 10);
    save("milk", "2 bottles\n");
    save("site/index.html", "<h1>Me</h1>\n");
    save("site/pictures/cat", "meow\n");
    WORKS(folder_add("site/empty"));
    save(long_name, "a long name\n");
}

// What someone does, and what has to be true in the end. In between, everything has to be somewhere.
static void change_it(void) { now += 1000; save("milk", "3 bottles\n"); }
static void delete_it(void) { now += 1000; WORKS(file_trash("site", 1)); WORKS(file_trash(long_name, 0)); }
static void get_back(void) {
    static struct item items[FILES];
    now += 1000;
    CHECK(trash_list(items) == 2);
    CHECK(same(items[1].name, "site/"));
    WORKS(trash_restore(items[1].when));
    CHECK(older_list("milk", items) == 1);
    WORKS(older_restore("milk", items[0].when));
}
static void rename_it(void) { now += 1000; WORKS(file_move("milk", "shop/milk", 0)); }

static void look(void) {
    CHECK(has("milk", "2 bottles\n") || has("milk", "3 bottles\n") || has("shop/milk", "2 bottles\n"));
    CHECK(has("milk", "2 bottles\n") || has_kept(OLDER, "milk", "2 bottles\n") || has("shop/milk", "2 bottles\n"));
    CHECK(has("site/index.html", "<h1>Me</h1>\n") || has_kept(TRASH, "site/index.html", "<h1>Me</h1>\n"));
    CHECK(has("site/pictures/cat", "meow\n") || has_kept(TRASH, "site/pictures/cat", "meow\n"));
    CHECK(has(long_name, "a long name\n") || has_kept(TRASH, long_name + strlen(long_name) - (NAME_ROOM - sizeof TRASH - TIME - 1), "a long name\n"));
}

static void each_cut(void (*act)(void)) {
    const size_t size = (size_t)disk_sectors * SECTOR;
    uint8_t *const before = malloc(size);
    memcpy(before, disk, size);
    const uint64_t time = now;
    volatile uint32_t cut = 0;
    for (;; cut++) {
        memcpy(disk, before, size);
        now = time;
        start();
        until_cut = cut;
        if (!setjmp(power_off)) {
            act();
            break;
        }
        start();
        look();
    }
    start();
    look();
    free(before);
    printf("  %u places where the power can go off\n", cut);
}

// A small disk gets more and more, until older versions and the trash have to make way.
static void overflow(void) {
    static char big[600000];
    static struct item items[FILES];
    memset(big, 'x', sizeof big - 1);
    save("keep", "this one stays\n");
    save("gone", "deleted\n");
    WORKS(file_trash("gone", 0));
    for (int i = 0; i < 30; i++) {
        now += 1000;
        big[0] = 'a' + i % 26;
        save("big", big);
        CHECK(older_list("big", items) <= VERSIONS);
        CHECK(has("big", big) && has("keep", "this one stays\n"));
    }
    now += 1000;
    for (int i = 0; i < 30; i++) {  // the trash, too
        save("big", big);
        now++;
        WORKS(file_trash("big", 0));
    }
    CHECK(has("keep", "this one stays\n"));
    const size_t before = trash_list(items);
    char *huge = calloc(1, (size_t)disk_sectors * SECTOR);
    CHECK(file_save("huge", huge, (size_t)disk_sectors * SECTOR - SECTOR) == disk_full);  // that can't work, so nothing goes for it
    free(huge);
    CHECK(trash_list(items) == before && before > 1);
    WORKS(trash_delete(0));
    CHECK(!trash_list(items) && !older_list("big", items));
    for (size_t i = 0; i < FILES + 50; i++) {  // and if the list is full
        char name[20];
        snprintf(name, sizeof name, "n%zu", i);
        WORKS(file_new(name));
        now++;
        WORKS(file_trash(name, 0));
    }
    CHECK(has("keep", "this one stays\n"));
    WORKS(trash_delete(0));
}

static void small_things(void) {
    static struct item items[FILES];
    save("a", "1\n");
    now += APART;
    for (int i = 0; i < 100; i++, now++)
        save("a", i % 2 ? "2\n" : "3\n");  // typing, which the editor saves again and again
    CHECK(older_list("a", items) == 2);
    for (int i = 0; i < 20; i++) {
        now += APART;
        save("a", i % 2 ? "2\n" : "3\n");
    }
    CHECK(older_list("a", items) == VERSIONS);
    WORKS(older_restore("a", items[VERSIONS - 1].when));  // the oldest one is still there when it's wanted
    CHECK(older_list("a", items) == VERSIONS);
    WORKS(file_add("a", "4\n", 2));
    CHECK(older_list("a", items) == VERSIONS);            // all of the old one is still in the file
    for (int i = 0; i < 20; i++)
        WORKS(file_replace("a", i % 4 < 2 ? "5\n" : "6\n", 2));
    CHECK(older_list("a", items) == VERSIONS);
    save("c", "7\n");
    WORKS(file_replace("c", "7\n", 2));
    CHECK(!older_list("c", items));
    WORKS(file_replace("c", "8\n", 2));
    WORKS(file_replace("c", "9\n", 2));
    CHECK(older_list("c", items) == 2);
    save(SETTINGS "test", "x\n");
    now += APART;
    save(SETTINGS "test", "y\n");
    CHECK(!older_list(SETTINGS "test", items));
    WORKS(file_trash(SETTINGS "test", 0));
    CHECK(!trash_list(items));
    WORKS(file_move("a", "b", 0));
    CHECK(older_list("b", items) == VERSIONS && !older_list("a", items));
    WORKS(file_trash("b", 0));
    save("b", "new\n");
    CHECK(trash_list(items) == 1 && trash_restore(items[0].when) == there_already && trash_list(items) == 1);
    for (size_t place = 0; files_next(&place, items[0].name);)
        CHECK(!is_kept(items[0].name));
    save("trash", "a file with that name\n");
    WORKS(file_trash("trash", 0));
    CHECK(trash_list(items) == 2 && same(items[0].name, "trash"));
    WORKS(trash_delete(items[1].when));
    WORKS(file_delete("b", 0));
    WORKS(trash_delete(0));
    CHECK(!older_list("b", items));
}

int main(int count, char **words) {
    for (int i = 1; i < count; i++) {
        FILE *file = fopen(words[i], "rb");
        CHECK(file && !fseek(file, 0, SEEK_END));
        const size_t size = ftell(file);
        rewind(file);
        disk = calloc(1, size);
        at_start = malloc(size);
        CHECK(fread(disk, 1, size, file) == size);
        fclose(file);
        memcpy(at_start, disk, size);
        disk_sectors = size / SECTOR;
        printf("%s\n", words[i]);
        start();

        // What's on the disk already has to be the same at the end.
        struct file *const old = malloc(FILES * sizeof *old);
        memcpy(old, files, FILES * sizeof *old);
        fill();
        look();
        each_cut(change_it);
        each_cut(delete_it);
        each_cut(get_back);
        each_cut(rename_it);
        WORKS(file_trash("shop", 1));
        WORKS(trash_delete(0));
        small_things();
        overflow();
        start();
        int checked = 0;
        for (struct file *file = old; file < old + FILES; file++) {
            if (!*file->name)
                continue;
            const struct file *same_one = find(file->name);
            CHECK(same_one && same_one->size == file->size);
            CHECK(!memcmp(disk + same_one->start * SECTOR, at_start + file->start * SECTOR, is_folder(file->name) ? 0 : file->size));
            checked++;
        }
        printf("  all %d old files are the same\n", checked);
    }
    printf("RYGAN loses no file when the power goes off.\n");
}
