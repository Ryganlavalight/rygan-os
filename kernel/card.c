// The network card. It's an Intel E1000, one of the kinds that Proxmox can give a VM.
// shortcut: looks for new packets 100 times a second instead of using an interrupt, change that when 5 MB/s is too slow
#include "kernel.h"

#define INTEL_E1000   0x100e8086  // how the card introduces itself on the PCI bus
#define PCI_COMMAND   4
#define PCI_MEMORY    2           // it may answer at its place in memory,
#define PCI_MASTER    4           // and use the VM's memory by itself
#define PCI_PLACE     16

// The card's registers, counted in bytes from its place in memory.
#define CONTROL       0x0000
#define LINK_UP       0x40
#define RESET         0x4000000
#define INTERRUPTS    0x00d8      // writing here turns them off
#define RECEIVE       0x0100
#define RECEIVE_ON    0x4008002   // also takes packets for everyone, and leaves out the checksum at their end
#define SEND          0x0400
#define SEND_ON       0x4010a     // the numbers in here and in the next one come from Intel's manual
#define SEND_GAPS     0x0410
#define RECEIVE_RING  0x2800
#define SEND_RING     0x3800
#define RING_HIGH     0x04        // these are counted from the start of a ring's registers
#define RING_BYTES    0x08
#define RING_HEAD     0x10
#define RING_TAIL     0x18
#define FILTER        0x5200      // 128 registers
#define ADDRESS       0x5400

#define COUNT         128         // how many packets fit in a ring
#define ROOM          2048        // for each packet
#define DONE          1           // the card has filled or sent it
#define WHOLE_PACKET  0x0b        // it doesn't go on in the next place, and the card has to say when it's sent

struct place {
    uint64_t packet;
    uint16_t length;
    uint8_t unused, command, status, errors;
    uint16_t unused_too;
};

static volatile uint8_t *card;
static volatile struct place *receiving, *sending;
static uint8_t *received, *sent;  // the packets themselves

static uint32_t pci(uint32_t device, uint32_t what) {
    outl(0xcf8, 0x80000000 | device << 11 | what);
    return inl(0xcfc);
}

static volatile uint32_t *reg(uint32_t which) {
    return (volatile uint32_t *)(card + which);
}

static volatile struct place *ring_start(uint32_t which, uint8_t *packets) {
    volatile struct place *ring = memory_take(COUNT * sizeof *ring);
    if (!ring)
        return NULL;
    for (int i = 0; i < COUNT; i++)
        ring[i].packet = packets + i * ROOM - memory_window;
    uint64_t address = (uint8_t *)ring - memory_window;
    *reg(which) = address;
    *reg(which + RING_HIGH) = address >> 32;
    *reg(which + RING_BYTES) = COUNT * sizeof *ring;
    *reg(which + RING_HEAD) = *reg(which + RING_TAIL) = 0;
    return ring;
}

int card_start(uint8_t mac[6]) {
    uint32_t device = 0;
    while (device < 1 << 13 && pci(device, 0) != INTEL_E1000)
        device++;
    if (device == 1 << 13)
        return 0;
    uint32_t command = pci(device, PCI_COMMAND);
    outl(0xcfc, (command & 0xffff) | PCI_MEMORY | PCI_MASTER);
    card = memory_device(pci(device, PCI_PLACE) & ~15u, 128 << 10);
    received = memory_take(COUNT * ROOM);
    sent = memory_take(COUNT * ROOM);
    if (!card || !received || !sent)
        return 0;

    *reg(CONTROL) |= RESET;
    job_sleep(2);
    *reg(INTERRUPTS) = -1;
    *reg(CONTROL) |= LINK_UP;
    for (int i = 0; i < 128; i++)
        reg(FILTER)[i] = 0;
    uint32_t low = *reg(ADDRESS), high = *reg(ADDRESS + 4);
    for (int i = 0; i < 6; i++)
        mac[i] = i < 4 ? low >> 8 * i : high >> 8 * (i - 4);

    receiving = ring_start(RECEIVE_RING, received);
    sending = ring_start(SEND_RING, sent);
    if (!receiving || !sending)
        return 0;
    for (int i = 0; i < COUNT; i++)
        sending[i].status = DONE;
    *reg(RECEIVE_RING + RING_TAIL) = COUNT - 1;
    *reg(SEND_GAPS) = 0x60200a;
    *reg(SEND) = SEND_ON;
    *reg(RECEIVE) = RECEIVE_ON;
    return 1;
}

int card_send(const uint8_t *packet, size_t length) {
    static int next;
    if (!(sending[next].status & DONE))
        return 0;
    size_t whole = length < 60 ? 60 : length;  // shorter ones aren't allowed
    memset(sent + next * ROOM, 0, whole);
    memcpy(sent + next * ROOM, packet, length);
    sending[next].length = whole;
    sending[next].status = 0;
    sending[next].command = WHOLE_PACKET;
    next = (next + 1) % COUNT;
    *reg(SEND_RING + RING_TAIL) = next;
    return 1;
}

size_t card_receive(uint8_t packet[PACKET]) {
    static int next;
    if (!(receiving[next].status & DONE))
        return 0;
    size_t length = receiving[next].length;
    if (length > PACKET || receiving[next].errors)
        length = 1;  // still something, but nothing that anyone can use
    memcpy(packet, received + next * ROOM, length);
    receiving[next].status = 0;
    *reg(RECEIVE_RING + RING_TAIL) = next;
    next = (next + 1) % COUNT;
    return length;
}
