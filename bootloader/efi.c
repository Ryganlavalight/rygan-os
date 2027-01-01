// The bootloader for PCs with UEFI. It's a program for UEFI, which finds it on RYGAN's CD or USB stick and has functions for
// everything: disks, the screen, the keyboard and the memory. If the PC has a disk with RYGAN on it, this shows the same menu as
// disk.S. Otherwise, or if the CD is a new one, it loads all of the CD into the memory. UEFI can read whatever we came from, and
// RYGAN may not have a driver for that.
#include <stddef.h>
#include "load.h"

#define CD_SECTOR  2048
#define SECTOR     512
#define KERNEL_AT  520              // these bytes of the file `start` say where RYGAN is in there, see boot.S
#define TICK       10000            // microseconds
#define SPEED_TEST 50000            // so long do we count how fast the processor counts
#define MOST_ROOM  (1024 * MB)      // for files, if they have to stay in the memory
#define GATHER     8                // in a page table: the processor may gather what goes to this page, which is a lot quicker

// The places of some functions in UEFI's table of them.
enum { NO_INTERRUPTS = 3, INTERRUPTS, TAKE_PAGES, MEMORY_MAP = 7, PART = 19, EXIT = 27, LEAVE = 29, WAIT = 31, WATCHDOG,
       FIND_ALL = 39 };
static void **boot = 0;
static struct uefi {
    uint64_t header[3], maker, revision;
    void *keyboard_handle, **keyboard, *screen_handle, **screen, *errors[2], *always, **boot;
} *uefi = 0;
enum { READ_KEY = 1, WRITE_TEXT = 1, CLEAR = 6 };
static void *image = 0;             // what UEFI calls us

// UEFI's functions get up to 5 things, and return 0 if everything is fine.
extern uint64_t call_efi(void *function, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e);
#define FIVE(function, a, b, c, d, e, ...) \
    call_efi(function, (uint64_t)(a), (uint64_t)(b), (uint64_t)(c), (uint64_t)(d), (uint64_t)(e))
#define ASK(function, ...) FIVE(function, __VA_ARGS__, 0, 0, 0, 0, 0)

// What a thing can do has a number, and UEFI finds the things that have it.
static const uint64_t is_program[] = { 0x11d295625b1b31a1, 0x3b7269c9a0003f8e };
static const uint64_t has_path[] = { 0x11d26d3f09576e91, 0x3b7269c9a000398e };
static const uint64_t is_disk[] = { 0x11d26459964e5b21, 0x3b7269c9a000398e };
static const uint64_t is_screen[] = { 0x4a3823dc9042a9de, 0x6a5180d0de7afb96 };
static const uint64_t has_data[] = { 0x44ec9f36bd8c1056, 0x8679817f33a6a892 };

struct disk {
    uint64_t revision;
    struct {
        uint32_t number;
        uint8_t can_change, is_there, is_part, more[5];
        uint32_t block;             // how big one is
    } *facts;
    void *reset, *read;
};
static struct disk *disk = 0, *cd = 0;  // the disk with RYGAN on it, and what we came from

struct mode {
    uint32_t version, width, height, format, masks[4], row;
};
struct screen {
    void *ask, *set, *draw;
    struct {
        uint32_t count, number;
        struct mode *facts;
        uint64_t facts_size, picture, picture_size;
    } *now;
};

// The first sector of RYGAN's disk, and its list of files, see kernel/files.c. The CD has a file that is such a disk.
#define FILES 4096
struct version {
    uint32_t start, sectors;
    char name[16];
};
struct first_sector {
    uint8_t code[336];
    struct version versions[2];
    char label[112];
    uint64_t list;
    uint32_t cd;
};
struct file {
    char name[104];
    uint64_t size, start, changed;
};
static struct first_sector on_disk = { 0 };
static struct version on_cd = { 0 };
static uint32_t cd_built = 0;
static uint64_t cd_size = 0;

static struct piece {
    uint32_t type;
    uint64_t start, seen, pages, rules;
} *map = 0;                         // UEFI's list of all the memory
static uint64_t map_room = 0, map_size = 0, map_key = 0, piece_size = 0;

static struct cd_response cd_answer = { 0 };
static struct limine_tsc_frequency_response speed_answer = { 0 };
static struct limine_efi_system_table_response uefi_answer = { 0 };

// The compilers also call these two on their own.
void *memset(void *to, int value, size_t count) {
    for (size_t i = 0; i < count; i++)
        ((volatile char *)to)[i] = value;
    return to;
}

void *memcpy(void *to, const void *from, size_t count) {
    for (size_t i = 0; i < count; i++)
        ((volatile char *)to)[i] = ((const char *)from)[i];
    return to;
}

static int begins(const char *text, const char *start) {
    while (*start)
        if (*text++ != *start++)
            return 0;
    return 1;
}

static void say(const char *text) {
    uint16_t letter[2];
    letter[1] = 0;
    for (; *text; text++) {
        letter[0] = *text;
        ASK(uefi->screen[WRITE_TEXT], uefi->screen, letter);
    }
}

// Returns the key that someone has pressed, 1 if it isn't a character, or 0 if there is none.
static int read_key(void) {
    uint16_t key[2];
    return ASK(uefi->keyboard[READ_KEY], uefi->keyboard, key) ? 0 : key[1] ? key[1] : 1;
}

_Noreturn static void give_up(const char *why) {
    say("\r\nRYGAN can't start: ");
    say(why);
    say("\r\nPress a key to go on without it.\r\n");
    while (!read_key())
        ASK(boot[WAIT], TICK);
    ASK(boot[EXIT], image);
    for (;;)
        ;
}

static void *take(uint64_t bytes) {
    uint64_t at;
    return ASK(boot[TAKE_PAGES], 0, 2, (bytes + PAGE - 1) / PAGE, &at) ? 0 : (void *)at;
}

static void *part(void *thing, const uint64_t *what) {  // the part of this thing that can do that, or NULL
    void *found;
    return ASK(boot[PART], thing, what, &found) ? 0 : found;
}

static int read(struct disk *from, uint64_t at, uint64_t size, void *to) {  // from any place where a block starts
    const uint32_t block = from->facts->block;
    for (uint64_t some; size; size -= some) {
        some = size < MB ? size : MB;
        if (ASK(from->read, from, from->facts->number, at / block, (some + block - 1) / block * block, to))
            return 0;
        at += some;
        to = (char *)to + some;
    }
    return 1;
}

// A path is a list of steps. The one to a part of a disk starts with all those to the disk itself.
static int leads_to(const uint8_t *path, const uint8_t *longer) {
    const uint8_t *end = path;
    while (end && *end != 0x7f)
        end += end[2] | end[3] << 8;
    for (; path && longer && path < end; path++, longer++)
        if (*path != *longer)
            return 0;
    return path && longer;
}

static uint32_t number(const uint8_t *at) {
    return at[0] | at[1] << 8 | at[2] << 16 | (uint32_t)at[3] << 24;
}

static int is_ours(const struct first_sector *first) {
    return begins(first->label, "This disk belongs to the operating system RYGAN and has files on it, version 2.\n");
}

// Looks for RYGAN's CD in there, in the usual format ISO 9660, and for the version that's on it. kernel/files.c does the same.
static int find_version(struct disk *from, uint8_t *page) {
    static struct file *list = 0;
    uint32_t at, left, files = 0;
    if (!list && !(list = take(FILES * sizeof *list)))
        return 0;
    if (!read(from, 16 * CD_SECTOR, CD_SECTOR, page) || !begins((char *)page, "\1CD001\1") || !begins((char *)page + 40, "RYGAN "))
        return 0;
    cd_size = (uint64_t)number(page + 80) * CD_SECTOR;
    at = number(page + 158);
    for (left = number(page + 166) / CD_SECTOR; left && read(from, (uint64_t)at * CD_SECTOR, CD_SECTOR, page); left--, at++)
        for (int i = 0; i < CD_SECTOR && page[i]; i += page[i])
            if (begins((char *)page + i + 33, "FILES.IMG"))
                files = number(page + i + 2);
    const struct first_sector *first = (const void *)page;
    if (!files || !read(from, (uint64_t)files * CD_SECTOR, CD_SECTOR, page) || !is_ours(first)
        || !read(from, (uint64_t)files * CD_SECTOR + first->list * SECTOR, FILES * sizeof *list, list))
        return 0;
    for (int i = 0; i < FILES; i++) {
        const char *name = list[i].name + 6;  // without "rygan/"
        int length = 0;
        while (length < 15 && name[length] && name[length] != '/')
            length++;
        if (!begins(list[i].name, "rygan/") || !begins(name + length, "/start") || name[length + 6])
            continue;
        memcpy(on_cd.name, name, length);
        on_cd.start = files * (CD_SECTOR / SECTOR) + list[i].start;
        on_cd.sectors = (list[i].size + SECTOR - 1) / SECTOR;
        cd_built = list[i].changed;
        return 1;
    }
    return 0;
}

static void look_at_disks(void) {
    uint64_t count;
    void **all, **program = part(image, is_program);
    uint8_t *page = take(PAGE);
    if (!page || ASK(boot[FIND_ALL], 2, is_disk, 0, &count, &all))
        give_up("UEFI doesn't say which disks this PC has.");
    for (int is_any = 0; is_any < 2; is_any++)  // if none of them seems to be the one that we came from, any CD of RYGAN's will do
        for (uint64_t i = 0; i < count && !cd; i++) {
            struct disk *this = part(all[i], is_disk);
            if (this && this->facts->is_there && !this->facts->is_part && this->facts->block <= CD_SECTOR
                && (is_any || leads_to(part(all[i], has_path), part(program[3], has_path))) && find_version(this, page))
                cd = this;
        }
    for (uint64_t i = 0; i < count && !disk; i++) {
        struct disk *this = part(all[i], is_disk);
        if (this && this->facts->is_there && !this->facts->is_part && this->facts->block == SECTOR && this != cd
            && read(this, 0, SECTOR, page) && is_ours((const void *)page)) {
            disk = this;
            memcpy(&on_disk, page, sizeof on_disk);
        }
    }
}

// Lets someone choose a version, if there are several. The first one starts if nobody does. That's the one from the CD if RYGAN's
// disk doesn't have it yet, because then somebody has just put in that CD.
static struct version *choose(void) {
    struct version *choices[3];
    int count = 0;
    const int is_new = cd && cd_built != on_disk.cd;
    if (is_new)
        choices[count++] = &on_cd;
    for (int i = 0; i < 2; i++)
        if (on_disk.versions[i].start)
            choices[count++] = &on_disk.versions[i];
    if (cd && !is_new)
        choices[count++] = &on_cd;
    if (!count)
        give_up("it isn't on this CD or USB stick.");
    for (int i = 0; count > 1 && i < count; i++) {
        char start[4];
        start[0] = '1' + i;
        start[1] = start[2] = ' ';
        start[3] = 0;
        say("\r\n");
        say(start);
        say("RYGAN ");
        say(choices[i]->name);
        if (choices[i] == &on_cd)
            say(" from the CD or USB stick");
    }
    if (count > 1)
        say("\r\nPress a number, or wait 3 seconds for the first one.\r\n");
    for (int i = 0; count > 1 && i < 3000000 / TICK; i++) {
        const int key = read_key();
        if (key)
            return choices[key > '0' && key <= '0' + count ? key - '1' : 0];
        ASK(boot[WAIT], TICK);
    }
    return choices[0];
}

static void read_map(void) {
    uint32_t version;
    map_size = map_room;
    while (ASK(boot[MEMORY_MAP], &map_size, map, &map_key, &piece_size, &version)) {
        map_room = map_size + 64 * piece_size;  // taking the memory for the list makes the list longer
        map_size = map_room;
        map = take(map_room);
        if (!map)
            give_up("there isn't enough memory.");
    }
}

static struct piece *next_piece(struct piece *piece) {
    return (struct piece *)((char *)piece + piece_size);
}

static int is_free(const struct piece *piece) {  // 3 and 4 are in use by UEFI, but only until we leave it
    return piece->type == 3 || piece->type == 4 || piece->type == 7;
}

// Loads all of the CD. If there is no disk with RYGAN, there's also some room behind it, for RYGAN to keep files in.
static const char *load_cd(void) {
    uint64_t room = 0;
    read_map();
    for (struct piece *piece = map; (char *)piece < (char *)map + map_size; piece = next_piece(piece))
        if (!disk && piece->type == 7)
            room += piece->pages * PAGE / 4;
    room = room < MOST_ROOM ? room & -CD_SECTOR : MOST_ROOM;
    while (!(cd_answer.start = take(cd_size + room)))
        if (!(room = room / 2 & -CD_SECTOR))
            give_up("there isn't enough memory.");
    cd_answer.size = cd_size;
    cd_answer.room = cd_size + room;
    say("Loading");
    for (uint64_t at = 0; at < cd_size; at += 4 * MB) {
        say(".");
        if (!read(cd, at, cd_size - at < 4 * MB ? cd_size - at : 4 * MB, cd_answer.start + at))
            give_up("the CD or USB stick can't be read.");
    }
    say("\r\n");
    return (char *)cd_answer.start + (uint64_t)on_cd.start * SECTOR;
}

static const char *load_version(const struct version *version) {
    say("\r\nRYGAN ");
    say(version->name);
    say("\r\n");
    if (version == &on_cd)
        return load_cd();
    char *start = take((uint64_t)version->sectors * SECTOR);
    if (!start || !read(disk, (uint64_t)version->start * SECTOR, (uint64_t)version->sectors * SECTOR, start))
        give_up("its disk can't be read.");
    return start;
}

static int is_vm(void) {
    uint32_t a = 1, c = 0;
    asm volatile("cpuid" : "+a"(a), "+c"(c) : : "rbx", "rdx");
    return c >> 31;
}

// The size that the dots of a screen have, or 0. It's in the data that screens send to the PC, and the first thing in there. A VM's
// screen can have any size, so that one gets the size that it also has with a BIOS.
#define SIZE(width, height) ((uint64_t)(width) << 32 | (height))
static uint64_t real_size(void *thing) {
    const struct { uint32_t size; const uint8_t *data; } *own = part(thing, has_data);
    const uint8_t *at = own && own->size >= 128 ? own->data + 54 : 0;
    if (is_vm())
        return SIZE(1280, 800);
    return at ? SIZE(at[2] | (at[4] & 0xf0) << 4, at[5] | (at[7] & 0xf0) << 4) : 0;
}

// Picks the picture with the screen's real size, or else the biggest one.
static void start_screen(void) {
    uint64_t count;
    void **all;
    if (ASK(boot[FIND_ALL], 2, is_screen, 0, &count, &all))
        count = 0;
    for (uint64_t i = 0; i < count; i++) {
        struct screen *this = part(all[i], is_screen);
        uint64_t best = 0, size;
        uint32_t wanted = 0;
        struct mode *mode;
        for (uint32_t n = 0; this && n < this->now->count; n++) {
            if (ASK(this->ask, this, n, &size, &mode) || mode->format > 1)  // 0 and 1 have 32 bits for each dot
                continue;
            uint64_t dots = (uint64_t)mode->width * mode->height;
            if (SIZE(mode->width, mode->height) == real_size(all[i]))
                dots = -1;
            if (dots > best) {
                best = dots;
                wanted = n;
            }
        }
        if (best && wanted != this->now->number)
            ASK(this->set, this, wanted);
        if (!best || this->now->facts->format > 1 || !this->now->picture)
            continue;
        screen.address = (void *)this->now->picture;
        screen.width = this->now->facts->width;
        screen.height = this->now->facts->height;
        screen.pitch = this->now->facts->row * 4;
        screen.red_mask_shift = this->now->facts->format ? 16 : 0;  // some have red and blue the other way round
        return;
    }
    give_up("the screen can't show pictures with 32 bits for each dot.");
}

static uint64_t cycles(void) {
    uint32_t low, high;
    asm volatile("rdtsc" : "=a"(low), "=d"(high));
    return (uint64_t)high << 32 | low;
}

static void measure_speed(void) {
    const uint64_t before = ASK(boot[NO_INTERRUPTS], 31), start = cycles();
    ASK(boot[WAIT], SPEED_TEST);
    speed_answer.frequency = (cycles() - start) * (1000000 / SPEED_TEST);
    ASK(boot[INTERRUPTS], before);
}

// Adds what UEFI lists to RYGAN's list, which has to be in order. What comes before 1 MB may still be in use by something old.
static void fill_regions(void) {
    for (struct piece *piece = map; (char *)piece < (char *)map + map_size; piece = next_piece(piece)) {
        const uint64_t start = piece->start < MB ? MB : piece->start, end = piece->start + piece->pages * PAGE;
        if (start >= end || !(is_free(piece) || piece->type == 1 || piece->type == 2))  // the last two are ours
            continue;
        add_region(start, end, is_free(piece) ? LIMINE_MEMMAP_USABLE : LIMINE_MEMMAP_EXECUTABLE_AND_MODULES);
        for (uint64_t i = memory_answer.entry_count - 1; i; i--) {
            struct limine_memmap_entry *after = region_list[i], *before = region_list[i - 1];
            if (((struct limine_memmap_entry *)((uint64_t)before - WINDOW))->base <= start)
                break;
            region_list[i - 1] = after;
            region_list[i] = before;
        }
    }
}

// UEFI may have switched on things that RYGAN doesn't know. This leaves only those that boot.S switches on, too. The last line
// gives GATHER its meaning. And disks may send interrupts again, because RYGAN waits for them.
static void clean_up(void) {
    asm volatile("outb %0, %1" : : "a"((uint8_t)0), "d"((uint16_t)0x3f6));
    asm volatile("outb %0, %1" : : "a"((uint8_t)0), "d"((uint16_t)0x376));
    asm volatile("cli\n"
                 "mov $0x80010031, %%eax\n mov %%rax, %%cr0\n"
                 "mov %%cr4, %%rax\n and $0x40, %%eax\n or $0x20, %%eax\n mov %%rax, %%cr4\n"
                 "mov $0xc0000080, %%ecx\n rdmsr\n or $0x900, %%eax\n wrmsr\n"
                 "mov $0x277, %%ecx\n mov $0x00070106, %%eax\n mov %%eax, %%edx\n wrmsr"
                 : : : "rax", "rcx", "rdx", "memory");
}

void efi_start(void *this, struct uefi *table) {
    image = this;
    uefi = table;
    boot = table->boot;
    ASK(boot[WATCHDOG], 0);  // otherwise UEFI restarts the PC after 5 minutes
    ASK(uefi->screen[CLEAR], uefi->screen);
    uint64_t switches;
    asm volatile("mov %%cr4, %0" : "=r"(switches));
    if (switches & 1 << 12)
        give_up("this PC has page tables with 5 levels, and RYGAN only knows those with 4.");

    look_at_disks();
    const struct version *version = choose();
    const char *rygan = load_version(version);
    rygan += *(const uint32_t *)(rygan + KERNEL_AT);
    if (!begins(rygan, "\177ELF"))
        give_up("this version is damaged.");
    measure_speed();
    start_screen();

    read_map();
    uint64_t window_size = 4096 * MB;
    for (struct piece *piece = map; (char *)piece < (char *)map + map_size; piece = next_piece(piece))
        if (piece->type && piece->type < 11 && piece->start + piece->pages * PAGE > window_size)  // the others aren't memory
            window_size = piece->start + piece->pages * PAGE;
    regions = take(map_room / piece_size * sizeof *regions);
    region_list = take(map_room / piece_size * sizeof *region_list);
    place = (uint64_t)take(size_in_memory(rygan) + (window_size / (1024 * MB) + 32) * PAGE);  // with the page tables
    if (!regions || !region_list || !place)
        give_up("there isn't enough memory.");
    load(rygan);
    show_window(0, window_size, 0);
    show_window((uint64_t)screen.address, (uint64_t)screen.address + screen.pitch * screen.height, GATHER);

    screen.address = SEEN(*(char *)screen.address);
    uefi_answer.address = uefi;
    answer_all(rygan);
    ANSWER(rygan, LIMINE_TSC_FREQUENCY_REQUEST_ID, speed_answer);
    ANSWER(rygan, LIMINE_EFI_SYSTEM_TABLE_REQUEST_ID, uefi_answer);
    if (version == &on_cd) {
        cd_answer.start = SEEN(*cd_answer.start);
        ANSWER(rygan, CD_REQUEST_ID, cd_answer);
    } else {
        this_file.path = SEEN(*version->name);
    }

    for (int tries = 0; tries < 10; tries++) {  // it only works if nothing in the map has changed since we've read it
        read_map();
        if (ASK(boot[LEAVE], image, map_key))
            continue;
        clean_up();
        fill_regions();
        jump(rygan);
    }
    give_up("UEFI doesn't let go of this PC.");
}
