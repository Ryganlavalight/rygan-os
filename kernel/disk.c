// The disk and the CD. Both are IDE drives, the simplest kind that Proxmox can give a VM.
#include "kernel.h"

// A drive's registers, counted from its first port.
#define FEATURES 1
#define COUNT    2     // how many sectors to read or write
#define NUMBER   3     // which sector. The next two registers have the rest of its number
#define DRIVE    6     // two drives can share a cable, and this picks one of them
#define COMMAND  7     // reading it gives the status instead

#define READ     0x20
#define WRITE    0x30
#define FLUSH    0xe7
#define IDENTIFY 0xec
#define IDENTIFY_CD 0xa1
#define PACKET_COMMAND 0xa0  // the real command for a CD drive comes after this one, in a packet

#define FAILED   0x21  // the status bits for two kinds of errors
#define DATA     0x08  // the drive has data for us, or wants some
#define BUSY     0x80

struct drive {
    uint16_t port;     // 0 if it hasn't been found
    uint8_t number;
};
static struct drive disk, cd;
uint32_t disk_sectors;

// Waits until the drive is ready. Returns 1 if it then expects what we do: to pass on DATA, or nothing more.
static int ready(struct drive d, uint8_t expected) {
    uint64_t end = ticks + 30 * TICKS_PER_SECOND;
    uint8_t status;
    while ((status = inb(d.port + COMMAND)) & BUSY)
        if (ticks > end)
            return 0;
    return (status & (FAILED | DATA)) == expected;
}

static int command(struct drive d, uint8_t what, uint32_t sector, uint8_t expected) {
    outb(d.port + DRIVE, d.number | sector >> 24);
    outb(d.port + COUNT, 1);
    outb(d.port + NUMBER, sector);
    outb(d.port + NUMBER + 1, sector >> 8);
    outb(d.port + NUMBER + 2, sector >> 16);
    outb(d.port + COMMAND, what);
    return ready(d, expected);
}

static void take_in(struct drive d, void *to, size_t bytes) {
    size_t words = bytes / 2;
    asm volatile("rep insw" : "+D"(to), "+c"(words) : "d"(d.port) : "memory");
}

static int read(struct drive d, uint8_t what, uint32_t sector, void *to) {
    if (!command(d, what, sector, DATA))
        return 0;
    take_in(d, to, SECTOR);
    return 1;
}

// Finds the first drive that answers this question. Hard disks and CD drives have different ones.
static struct drive find(uint8_t question, uint16_t facts[SECTOR / 2]) {
    for (int place = 0; place < 4; place++) {  // two cables with two drives each
        struct drive d = { place < 2 ? 0x1f0 : 0x170, 0xe0 | place % 2 << 4 };
        outb(d.port + DRIVE, d.number);
        if (inb(d.port + COMMAND) != 0xff && read(d, question, 0, facts))  // 0xff means that nothing is there
            return d;
    }
    return (struct drive){ 0 };
}

// shortcut: IDE only, one sector at a time and 128 GB at most, switch to virtio when that's too slow or too small
int disk_start(void) {
    uint16_t facts[SECTOR / 2];
    disk = find(IDENTIFY, facts);
    if (disk.port)
        disk_sectors = facts[60] | (uint32_t)facts[61] << 16;
    return disk.port != 0;
}

int disk_read(uint32_t sector, void *to, uint32_t count) {
    for (uint32_t i = 0; i < count; i++)
        if (!read(disk, READ, sector + i, (uint8_t *)to + i * SECTOR))
            return 0;
    return 1;
}

int disk_write(uint32_t sector, const void *from, uint32_t count) {
    for (; count; count--) {
        size_t words = SECTOR / 2;
        if (!command(disk, WRITE, sector++, DATA))
            return 0;
        asm volatile("rep outsw" : "+S"(from), "+c"(words) : "d"(disk.port) : "memory");  // also moves `from` forward
        if (!ready(disk, 0))
            return 0;
    }
    return command(disk, FLUSH, 0, 0);  // the disk may have kept some of it in its own memory until now
}

// Sends the CD drive a command and takes in the answer. Returns 1 if that has as many bytes as it should.
static int ask_cd(const uint8_t packet[12], void *to, size_t size) {
    size_t words = 6, had = 0;
    outb(cd.port + FEATURES, 0);
    if (!command(cd, PACKET_COMMAND, CD_SECTOR << 8, DATA))  // here, that isn't a sector, but how much it may send at once
        return 0;
    asm volatile("rep outsw" : "+S"(packet), "+c"(words) : "d"(cd.port) : "memory");
    while (ready(cd, DATA)) {
        size_t piece = inb(cd.port + NUMBER + 1) | inb(cd.port + NUMBER + 2) << 8;
        if (!piece || piece > size - had)
            return 0;
        take_in(cd, (uint8_t *)to + had, piece);
        had += piece;
    }
    return had == size;
}

int cd_read(uint32_t sector, void *to, uint32_t count) {
    uint16_t facts[SECTOR / 2];
    uint8_t reason[18];
    if (!cd.port)
        cd = find(IDENTIFY_CD, facts);
    if (!cd.port)
        return 0;
    for (int tries = 0; count; tries++) {
        if (ask_cd((uint8_t[12]){ 0x28, 0, sector >> 24, sector >> 16, sector >> 8, sector, 0, 0, 1 }, to, CD_SECTOR)) {
            sector++;
            count--;
            to = (uint8_t *)to + CD_SECTOR;
            tries = 0;
        } else if (tries == 4) {
            return 0;
        } else {  // after someone changed the CD, the drive only goes on when it was asked why it failed
            ask_cd((uint8_t[12]){ 3, 0, 0, 0, sizeof reason }, reason, sizeof reason);
        }
    }
    return 1;
}
