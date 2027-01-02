// The last part of the bootloader for a BIOS, in 64-bit mode: tells RYGAN what boot.S has found out, and starts it.
#include "load.h"
#include "low.h"

#define PLACE MB  // RYGAN goes here. What comes before is ours

FILE(rygan, "rygan")  // the last one, because the ones that RYGAN builds are bigger

// Where disk.S has the entry of this version in its list, or 0 if RYGAN comes from the CD. The name is at its byte 8.
extern uint16_t chosen;
extern uint32_t sectors;  // behind the first 512 bytes

// What boot.S got from the BIOS: the pieces of memory that are free to use, and the screen.
extern struct __attribute__((packed)) piece {
    uint64_t start, size;
    uint32_t type;  // 0 after the last one
} pieces[];
extern struct __attribute__((packed)) {
    uint8_t before[16];
    uint16_t pitch, width, height;  // the pitch is how many bytes a row of dots takes
    uint8_t between[18];
    uint32_t picture;               // where the picture is in memory
} mode;

static struct limine_memmap_entry room[51] = { 0 };  // boot.S keeps up to 50 pieces of memory, and we split one
static struct limine_memmap_entry *room_for_list[51] = { 0 };

_Noreturn void main64(void) {
    const char *rygan = FIND(file_rygan);
    if (sectors > LOW) {  // its end is up there, so the start has to go there, too
        for (const char *at = rygan; at < (const char *)LOW_END; at++)
            ((char *)at)[HIGH] = *at;
        rygan += HIGH;
    }
    place = PLACE;
    regions = room;
    region_list = room_for_list;
    load(rygan);

    // The window has the screen in it, too. That's somewhere in the first 4 GB.
    uint64_t window_size = 4096 * MB;
    for (struct piece *piece = pieces; piece->type; piece++)
        if (piece->start + piece->size > window_size)
            window_size = piece->start + piece->size;
    show_window(0, window_size, 0);

    // RYGAN only wants to hear about whole pages.
    // shortcut: trusts the BIOS to list the memory in order, sort it here if RYGAN ever meets a PC that doesn't
    for (struct piece *piece = pieces; piece->type; piece++) {
        uint64_t start = (piece->start + PAGE - 1) & -PAGE, end = (piece->start + piece->size) & -PAGE;
        if (start == PLACE) {
            add_region(start, next, LIMINE_MEMMAP_EXECUTABLE_AND_MODULES);
            start = next;
        }
        add_region(start, end, start < PLACE ? LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE : LIMINE_MEMMAP_USABLE);
    }

    if (chosen)
        this_file.path = (char *)(WINDOW + chosen + 8);
    screen.address = (void *)(WINDOW + mode.picture);
    screen.width = mode.width;
    screen.height = mode.height;
    screen.pitch = mode.pitch;
    answer_all(rygan);
    jump(rygan);
}
