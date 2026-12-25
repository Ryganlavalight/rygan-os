// The system monitor: how much of the processor, the memory and the disk is in use.
#include "kernel.h"

static void show_number(struct text *page, uint64_t number) {
    char text[21] = { 0 };
    text_print(page, digits(text + 20, number, 10));
}

// Writes how much is used, as a bar of 20 blocks and as a number.
static void show_share(struct text *page, const char *name, uint64_t used, uint64_t all) {
    uint64_t percent = all ? (used * 100 + all / 2) / all : 0;
    text_print(page, name);
    for (uint64_t i = 0; i < 100; i += 5) {
        page->ink = i < percent ? GREEN : DARK;
        text_char(page, '\xfe');  // see font.h
    }
    page->ink = GREY;
    char number[] = "      %\n";
    digits(number + 6, percent, 10);
    text_print(page, number);
}

void monitor_show(struct text *page) {
    static uint64_t last, last_idle;
    uint64_t now = cycles(), idle = idle_cycles, files, size = files_size(&files);
    text_clear(page);
    show_share(page, "Processor  ", now - last - (idle - last_idle), now - last);
    show_share(page, "Memory     ", memory_total - memory_left, memory_total);
    show_share(page, "Disk       ", size, (uint64_t)disk_sectors * SECTOR);
    last = now;
    last_idle = idle;

    text_print(page, "\n");
    show_number(page, (memory_total - memory_left) >> 20);
    text_print(page, " of ");
    show_number(page, memory_total >> 20);
    text_print(page, " MB of memory in use\n");
    show_number(page, files);
    text_print(page, files == 1 ? " file with " : " files with ");
    show_number(page, (size + 1023) / 1024);
    text_print(page, " KB in total\n");
    char text[32];
    text_print(page, "Running for ");
    text_print(page, uptime(text));
}
