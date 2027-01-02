// Tries what happens to the files if the power goes off, at every single sector that RYGAN writes. Run test-safe.sh.
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LOCK_SECTORS 66  // so that there are more places to cut the power, and not one piece after which all is done
#define TRIES 3
#include "kernel/lock.c"
#undef KEPT
#include "kernel/files.c"

// The disk. The power goes off right before one of its sectors gets written.
static uint8_t *disk, *at_start;
uint32_t disk_sectors;
static uint32_t until_cut;        // how many more sectors get written until then
static jmp_buf power_off;
static uint64_t now = 1798761600;  // January 1, 2027

int disk_start(void) { return 1; }
void disk_in_memory(uint32_t sector) { (void)sector; }
int disk_read_plain(uint32_t sector, void *to, uint32_t count) {
    if ((uint64_t)sector + count > disk_sectors)
        return 0;
    memcpy(to, disk + (size_t)sector * SECTOR, (size_t)count * SECTOR);
    return 1;
}
static struct was { uint32_t sector; uint8_t data[SECTOR]; } *undo;  // what was there before, so that copying a big disk isn't needed
static size_t undos, undo_room;
static void take_back(void) {
    while (undos--)
        memcpy(disk + (size_t)undo[undos].sector * SECTOR, undo[undos].data, SECTOR);
    undos = 0;
}
int disk_write_plain(uint32_t sector, const void *from, uint32_t count) {
    if ((uint64_t)sector + count > disk_sectors)
        return 0;
    for (; count--; sector++, from = (const uint8_t *)from + SECTOR) {
        if (!until_cut--)
            longjmp(power_off, 1);
        if (undos == undo_room)
            undo = realloc(undo, (undo_room += 4096) * sizeof *undo);
        undo[undos].sector = sector;
        memcpy(undo[undos++].data, disk + (size_t)sector * SECTOR, SECTOR);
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
void programs_start(const char *only) { (void)only; }
void desktop_terminal(void) { }
void reboot(void) { }
int uefi_is_here(void) { return 0; }
int tree_has(const char *name) { (void)name; return 0; }  // nothing here is in the Linux folder, so nobody asks the rest of these
int tree_file_exists(const char *name) { (void)name; abort(); }
size_t tree_list(const char *folder, struct item items[FILES]) { (void)folder, (void)items; abort(); }
const char *tree_load(const char *name, void *to, size_t room, size_t *size) { (void)name, (void)to, (void)room, (void)size; abort(); }
const char *tree_put(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new) {
    (void)name, (void)kept, (void)text, (void)length, (void)must_be_new;
    abort();
}
const char *tree_delete(const char *name, int with_contents) { (void)name, (void)with_contents; abort(); }
const char *tree_folder(const char *name) { (void)name; abort(); }
const char *tree_rename(const char *from, const char *to) { (void)from, (void)to; abort(); }
const char *tree_rest(void) { abort(); }
const char *tree_forget(void) { abort(); }
struct text *terminal;
void text_move(struct text *text, int distance) { (void)text, (void)distance; }
void secure_fill(void *to, size_t size) { for (uint8_t *at = to; size--; at++) *at = rand(); }
static const char *typed = "";    // what someone types when RYGAN asks for a password
char keyboard_read(int whose) { (void)whose; return *typed ? *typed++ : 0; }
int job_start(void (*work)(void), struct program *program) { (void)work, (void)program; return 1; }  // the tests do that themselves
void job_end(void) { exit(1); }

#define CHECK(what) do { if (!(what)) { printf("Line %d: this isn't right: %s\n", __LINE__, #what); exit(1); } } while (0)
#define WORKS(call) do { const char *why = call; if (why) { printf("Line %d: %s: %s", __LINE__, #call, why); exit(1); } } while (0)

static void start(void) {
    free(files);
    files = NULL;
    goes_on = 0;
    lock_forget();
    typed = "wrong one\nmy password\n";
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
    save("site/pictures/cat", "meow meow meow\n");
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
    CHECK(has("site/pictures/cat", "meow meow meow\n") || has_kept(TRASH, "site/pictures/cat", "meow meow meow\n"));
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

// Whether someone who looks at the disk from the outside finds this text.
static int is_readable(const char *text) {
    const uint8_t *at = disk, *const end = disk + (size_t)disk_sectors * SECTOR;
    for (; (at = memmem(at, end - at, text, strlen(text))); at++) {
        const uint64_t sector = (at - disk) / SECTOR;
        int in_rygan = 0;  // RYGAN itself stays readable, and it has some of these words in it
        for (struct file *file = files; file < files + FILES; file++)
            in_rygan |= is_plain(file->name) && file->start <= sector && sector < file->start + sectors(file->size);
        if (!in_rygan)
            return 1;
    }
    return 0;
}

// These 512 bytes are from the standard for XTS, IEEE 1619, vector 10.
static void check_cipher(void) {
    static const uint8_t key[64] = {
        0x27, 0x18, 0x28, 0x18, 0x28, 0x45, 0x90, 0x45, 0x23, 0x53, 0x60, 0x28, 0x74, 0x71, 0x35, 0x26, 0x62, 0x49, 0x77, 0x57, 0x24, 0x70, 0x93,
        0x69, 0x99, 0x59, 0x57, 0x49, 0x66, 0x96, 0x76, 0x27, 0x31, 0x41, 0x59, 0x26, 0x53, 0x58, 0x97, 0x93, 0x23, 0x84, 0x62, 0x64, 0x33, 0x83,
        0x27, 0x95, 0x02, 0x88, 0x41, 0x97, 0x16, 0x93, 0x99, 0x37, 0x51, 0x05, 0x82, 0x09, 0x74, 0x94, 0x45, 0x92,
    }, first_ones[16] = { 0x1c, 0x3b, 0x3a, 0x10, 0x2f, 0x77, 0x03, 0x86, 0xe4, 0x83, 0x6c, 0x99, 0xe3, 0x70, 0xcf, 0x9b },
       last_ones[16] = { 0xc4, 0xf3, 0x6f, 0xfd, 0xa9, 0xfc, 0xea, 0x70, 0xb9, 0xc6, 0xe6, 0x93, 0xe1, 0x48, 0xc1, 0x51 };
    static struct cipher with;
    uint8_t data[512];
    for (int i = 0; i < 512; i++)
        data[i] = i;
    set_key(&with, key);
    crypt(&with, 0xff, data, 512, 0);
    CHECK(!memcmp(data, first_ones, 16) && !memcmp(data + 496, last_ones, 16));
    crypt(&with, 0xff, data, 512, 1);
    for (int i = 0; i < 512; i++)
        CHECK(data[i] == (uint8_t)i);
}

// Locks the disk or takes the lock away, and cuts the power at every sector that gets written. On a big disk, that's only tried for
// every so many pieces. In between, files change, too.
static void convert_all(int opens, int every) {
    volatile uint32_t cuts = 0, steps = 0;
    undos = 0;
    for (volatile uint32_t cut = 0;; cut++, cuts++) {  // first, the start of it
        take_back();
        start();
        if (!opens)
            CHECK(lock_make("my password"));
        until_cut = cut;
        if (!setjmp(power_off)) {
            WORKS(opens ? files_unlock() : files_lock());
            break;
        }
        start();
        look();
    }
    until_cut = -1;
    for (volatile int more = 1; more; steps++) {
        for (volatile uint32_t cut = 0; steps % every == 0; cut++, cuts++) {
            undos = 0;
            until_cut = cut;
            if (!setjmp(power_off)) {
                more = go_on();
                break;
            }
            start();                              // it has to go on from there
            look();
            take_back();
            start();
        }
        until_cut = -1;
        if (steps % every)
            more = go_on();
        if (steps % (every * 7) == 0) {
            char text[30];
            snprintf(text, sizeof text, "changed in step %u\n", steps);
            save("during", text);
            now += APART;
            start();
            look();
            CHECK(has("during", text));
            WORKS(file_trash("during", 0));
            WORKS(put_anywhere("rygan/9/start", 0, text, strlen(text), 0, SOMETIMES));
            CHECK(!memcmp(disk + find("rygan/9/start")->start * SECTOR, text, strlen(text)));
        }
    }
    start();
    look();
    CHECK((first.lock == 0) == opens);
    printf("  %s: %u places where the power can go off\n", opens ? "Unlocking" : "Locking", cuts);
}

static void lock_it(int every) {
    static const char *const secrets[] = { "2 bottles", "meow meow meow", "pictures/cat", "downloads/", "a long name" };
    WORKS(put_anywhere("rygan/8/start", 0, "the bootloader", 14, 0, SOMETIMES));
    CHECK(is_readable(secrets[0]) && is_readable(secrets[1]) && is_readable(secrets[2]));
    convert_all(0, every);
    for (size_t i = 0; i < sizeof secrets / sizeof *secrets; i++)
        CHECK(!is_readable(secrets[i]));
    CHECK(has("rygan/8/start", "the bootloader"));
    save("bread", "3 loaves\n");
    CHECK(!is_readable("3 loaves") && has("bread", "3 loaves\n"));
    WORKS(file_delete("bread", 0));

    // A new password, and then a disk that got bigger.
    CHECK(lock_make("another one"));
    WORKS(files_lock());
    CHECK(!is_right("my password", &secret) && is_right("another one", &secret));
    CHECK(lock_make("my password"));
    WORKS(files_lock());
    const uint32_t old = disk_sectors;
    disk_sectors -= 100;                      // files.c only looks at the end when it starts
    progress.done = disk_sectors;
    CHECK(save_progress());
    memset(disk + (size_t)disk_sectors * SECTOR, 0, 100 * SECTOR);
    disk_sectors = old;
    start();
    while (go_on())
        ;
    CHECK(lock_place() == disk_sectors);
    look();
    convert_all(1, every);
    CHECK(is_readable("2 bottles") && is_readable("meow meow meow"));
    for (const char *at = (const char *)disk + 384 + strlen(label); at < (const char *)disk + 496; at++)
        CHECK(!*at);                          // older versions want to see this
    WORKS(trash_delete(0));
    WORKS(file_delete("rygan/8/start", 0) == NULL ? "RYGAN's own files can be deleted" : NULL);
}

int main(int count, char **words) {
    check_cipher();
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
        lock_it(disk_sectors / 1500);
        each_cut(change_it);
        each_cut(delete_it);
        each_cut(get_back);
        each_cut(rename_it);
        WORKS(file_trash("shop", 1));
        WORKS(change(find("rygan/8/start"), (struct file){ 0 }));
        WORKS(change(find("rygan/9/start"), (struct file){ 0 }));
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
