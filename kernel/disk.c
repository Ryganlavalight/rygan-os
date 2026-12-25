// The disk. It's an IDE hard disk, the simplest kind that Proxmox can give a VM.
#include "kernel.h"

// The disk's registers, counted from its first port.
#define COUNT    2     // how many sectors to read or write
#define NUMBER   3     // which sector. The next two registers have the rest of its number
#define DRIVE    6     // two drives can share a cable, and this picks one of them
#define COMMAND  7     // reading it gives the status instead

#define READ     0x20
#define WRITE    0x30
#define FLUSH    0xe7
#define IDENTIFY 0xec

#define FAILED   0x21  // the status bits for two kinds of errors
#define DATA     0x08  // the disk has data for us, or wants some
#define BUSY     0x80

uint32_t disk_sectors;
static uint16_t port;
static uint8_t drive;

// Waits until the disk is ready. Returns 1 if it then expects what we do: to pass on DATA, or nothing more.
static int ready(uint8_t expected) {
    uint64_t end = ticks + 30 * TICKS_PER_SECOND;
    uint8_t status;
    while ((status = inb(port + COMMAND)) & BUSY)
        if (ticks > end)
            return 0;
    return (status & (FAILED | DATA)) == expected;
}

static int command(uint8_t what, uint32_t sector, uint8_t expected) {
    outb(port + DRIVE, drive | sector >> 24);
    outb(port + COUNT, 1);
    outb(port + NUMBER, sector);
    outb(port + NUMBER + 1, sector >> 8);
    outb(port + NUMBER + 2, sector >> 16);
    outb(port + COMMAND, what);
    return ready(expected);
}

static int read(uint8_t what, uint32_t sector, void *to) {
    size_t words = SECTOR / 2;
    if (!command(what, sector, DATA))
        return 0;
    asm volatile("rep insw" : "+D"(to), "+c"(words) : "d"(port) : "memory");
    return 1;
}

// shortcut: IDE only, one sector at a time and 128 GB at most, switch to virtio when that's too slow or too small
int disk_start(void) {
    for (int place = 0; place < 4; place++) {  // two cables with two drives each
        port = place < 2 ? 0x1f0 : 0x170;
        drive = 0xe0 | place % 2 << 4;
        outb(port + DRIVE, drive);
        uint8_t status = inb(port + COMMAND);
        uint16_t facts[SECTOR / 2];
        if (status == 0 || status == 0xff || !read(IDENTIFY, 0, facts))  // nothing is there, or it's a CD drive
            continue;
        disk_sectors = facts[60] | (uint32_t)facts[61] << 16;
        return 1;
    }
    return 0;
}

int disk_read(uint32_t sector, void *to, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (!read(READ, sector + i, (uint8_t *)to + i * SECTOR))
            return 0;
    return 1;
}

int disk_write(uint32_t sector, const void *from, uint32_t count) {
    for (; count; count--) {
        size_t words = SECTOR / 2;
        if (!command(WRITE, sector++, DATA))
            return 0;
        asm volatile("rep outsw" : "+S"(from), "+c"(words) : "d"(port) : "memory");  // also moves `from` forward
        if (!ready(0))
            return 0;
    }
    return command(FLUSH, 0, 0);  // the disk may have kept some of it in its own memory until now
}
