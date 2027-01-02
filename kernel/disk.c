// The disk and the CD. Both are IDE drives, the simplest kind that Proxmox can give a VM. But either of them can also be in the
// memory, if RYGAN comes from something that it has no driver for.
#include "cd.h"
#include "kernel.h"

// A drive's registers, counted from its first port.
#define FEATURES 1
#define COUNT    2     // how many sectors to read or write
#define NUMBER   3     // which sector. The next two registers have the rest of its number
#define DRIVE    6     // two drives can share a cable, and this picks one of them
#define COMMAND  7     // reading it gives the status instead

#define READ     0xc8
#define WRITE    0xca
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
static uint8_t *in_memory;  // what takes the place of the disk, or NULL

// The controller that the drives are on moves whole blocks between a disk and the memory by itself. For a VM, that's a lot
// quicker than one word after the other. These are its registers for one of the cables, counted from the first port.
#define MOVE     0     // starts it
#define START    1
#define FROM_DISK 8    // into the memory. Without this, it's the other way round
#define STATE    2     // writing DONE and WRONG here sets them back
#define WRONG    2
#define DONE     4
#define PLACE    4     // where the list of pieces is

#define IDE      0x0101  // how the controller introduces itself on the PCI bus
#define PCI_MOVES 32   // the register with the first port for all this
#define MOST     128   // sectors at a time
static struct {
    uint32_t place;
    uint16_t size, last;  // 0x8000 for the last piece
} *pieces;                // of `block`. A piece can't go across a border of 64 KB in the memory, so each one is just a page
static uint8_t *block;
static uint16_t moves;    // the first port

// Waits until the drive is ready. Returns 1 if it then expects what we do: to pass on DATA, or nothing more.
static int ready(struct drive d, uint8_t expected) {
    uint64_t end = ticks + 30 * TICKS_PER_SECOND;
    uint8_t status;
    while ((status = inb(d.port + COMMAND)) & BUSY)
        if (ticks > end)
            return 0;
    return (status & (FAILED | DATA)) == expected;
}

static void ask(struct drive d, uint8_t what, uint32_t sector, uint8_t count) {
    outb(d.port + DRIVE, d.number | sector >> 24);
    outb(d.port + COUNT, count);
    outb(d.port + NUMBER, sector);
    outb(d.port + NUMBER + 1, sector >> 8);
    outb(d.port + NUMBER + 2, sector >> 16);
    outb(d.port + COMMAND, what);
}

static int command(struct drive d, uint8_t what, uint32_t sector, uint8_t expected) {
    ask(d, what, sector, 1);
    return ready(d, expected);
}

static void take_in(struct drive d, void *to, size_t bytes) {
    size_t words = bytes / 2;
    asm volatile("rep insw" : "+D"(to), "+c"(words) : "d"(d.port) : "memory");
}

// Finds the first drive that answers this question. Hard disks and CD drives have different ones.
static struct drive find(uint8_t question, uint16_t facts[SECTOR / 2]) {
    for (int place = 0; place < 4; place++) {  // two cables with two drives each
        struct drive d = { place < 2 ? 0x1f0 : 0x170, 0xe0 | place % 2 << 4 };
        outb(d.port + DRIVE, d.number);
        if (inb(d.port + COMMAND) != 0xff && command(d, question, 0, DATA)) {  // 0xff means that nothing is there
            take_in(d, facts, SECTOR);
            return d;
        }
    }
    return (struct drive){ 0 };
}

// shortcut: IDE only and 128 GB at most, switch to virtio when that's too small
int disk_start(void) {
    uint16_t facts[SECTOR / 2];
    const int found = pci_find(PCI_KIND, 0xffff0000, (uint32_t)IDE << 16, 0);
    disk = find(IDENTIFY, facts);
    block = memory_take(MOST * SECTOR);
    pieces = memory_take(PAGE);
    if (!disk.port || found < 0 || !block || !pieces)
        return 0;
    disk_sectors = facts[60] | (uint32_t)facts[61] << 16;
    moves = pci_place(pci_list[found], PCI_MOVES) + (disk.port == 0x1f0 ? 0 : 8);
    pci_allow(pci_list[found], PCI_PORTS | PCI_MASTER);
    for (int i = 0; i < MOST * SECTOR / PAGE; i++) {
        pieces[i].place = block - memory_window + i * PAGE;
        pieces[i].size = PAGE;
        pieces[i].last = i == MOST * SECTOR / PAGE - 1 ? 0x8000 : 0;
    }
    return 1;
}

// From now on, the disk is what starts with this sector of the CD in the memory, and it ends with the free memory after that.
void disk_in_memory(uint32_t sector) {
    in_memory = memory_cd->start + (size_t)sector * CD_SECTOR;
    disk_sectors = (memory_cd->room - (size_t)sector * CD_SECTOR) / SECTOR;
}

// Moves so many sectors between the disk and `block`.
static int move(uint8_t what, uint32_t sector, uint32_t count) {
    const uint8_t way = what == READ ? FROM_DISK : 0;
    const uint64_t end = ticks + 30 * TICKS_PER_SECOND;
    outl(moves + PLACE, (uint8_t *)pieces - memory_window);
    outb(moves + MOVE, way);
    outb(moves + STATE, DONE | WRONG);
    ask(disk, what, sector, count);
    outb(moves + MOVE, way | START);
    while (!(inb(moves + STATE) & DONE))
        if (ticks > end)
            return 0;
    outb(moves + MOVE, way);
    return ready(disk, 0) && !(inb(moves + STATE) & WRONG);
}

int disk_read_plain(uint32_t sector, void *to, uint32_t count) {
    if (in_memory) {
        memcpy(to, in_memory + (size_t)sector * SECTOR, (size_t)count * SECTOR);
        return 1;
    }
    for (uint32_t some; count; count -= some) {
        some = count < MOST ? count : MOST;
        if (!move(READ, sector, some))
            return 0;
        memcpy(to, block, some * SECTOR);
        sector += some;
        to = (uint8_t *)to + some * SECTOR;
    }
    return 1;
}

int disk_write_plain(uint32_t sector, const void *from, uint32_t count) {
    if (in_memory) {
        memcpy(in_memory + (size_t)sector * SECTOR, from, (size_t)count * SECTOR);
        return 1;
    }
    for (uint32_t some; count; count -= some) {
        some = count < MOST ? count : MOST;
        memcpy(block, from, some * SECTOR);
        if (!move(WRITE, sector, some))
            return 0;
        sector += some;
        from = (const uint8_t *)from + some * SECTOR;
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
    if (memory_cd) {
        if (((uint64_t)sector + count) * CD_SECTOR > memory_cd->size)
            return 0;
        memcpy(to, memory_cd->start + (size_t)sector * CD_SECTOR, (size_t)count * CD_SECTOR);
        return 1;
    }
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
