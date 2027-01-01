// The PCI bus, which connects the processor with nearly everything else in a PC. This makes a list of what's there.
// shortcut: only finds what's connected to the first bus, or to something on it. Ask the ACPI tables for the other ones when RYGAN
// runs on a PC for servers that has several
#include "kernel.h"

#define SEVERAL 0x800000  // this bit of register 12 says that a chip is several devices
#define BRIDGE  0x0604    // leads to another bus,
#define LEADS   0x18      // and the second byte here is the number of that one

uint32_t pci_list[PCI_MOST];
int pci_count;

// Asking for a register and reading it are two steps, and no other job may ask for another one in between.
static uint32_t use(uint32_t device, uint32_t what, int writes, uint32_t value) {
    const uint64_t flags = interrupts_off();
    outl(0xcf8, 0x80000000 | device << 8 | what);
    if (writes)
        outl(0xcfc, value);
    else
        value = inl(0xcfc);
    interrupts_restore(flags);
    return value;
}

uint32_t pci(uint32_t device, uint32_t what) {
    return use(device, what, 0, 0);
}

void pci_set(uint32_t device, uint32_t what, uint32_t value) {
    use(device, what, 1, value);
}

void pci_allow(uint32_t device, uint32_t what) {
    pci_set(device, PCI_COMMAND, (pci(device, PCI_COMMAND) & 0xffff) | what);
}

uint64_t pci_place(uint32_t device, uint32_t what) {
    const uint32_t low = pci(device, what);
    return (low & 7) == 4 ? (uint64_t)pci(device, what + 4) << 32 | (low & ~15u) : low & (low & 1 ? ~3u : ~15u);
}

static void look_at_bus(uint32_t bus) {
    for (uint32_t device = bus << 8; device < (bus + 1) << 8 && pci_count < PCI_MOST; device++) {
        const int is_there = (pci(device, 0) & 0xffff) != 0xffff;
        if (is_there)
            pci_list[pci_count++] = device;
        const uint32_t behind = is_there && pci(device, PCI_KIND) >> 16 == BRIDGE ? pci(device, LEADS) >> 8 & 0xff : 0;
        if (behind > bus) {
            pci_allow(device, PCI_MASTER);  // or nothing behind it could use the memory
            look_at_bus(behind);
        }
        if (device % 8 == 0 && !(is_there && pci(device, 12) & SEVERAL))
            device += 7;
    }
}

void pci_start(void) {
    look_at_bus(0);
}

void print_numbers(uint16_t maker, uint16_t product) {
    char text[] = "0000:0000  ";
    for (int i = 3; i >= 0; i--, maker /= 16, product /= 16) {
        text[i] = "0123456789abcdef"[maker % 16];
        text[i + 5] = "0123456789abcdef"[product % 16];
    }
    print(text);
}

void pci_print(void) {
    static const struct {
        uint16_t kind;
        const char *name;
    } kinds[] = {
        { 0x0100, "disks (SCSI)" }, { 0x0101, "disks (IDE)" }, { 0x0104, "disks (RAID)" }, { 0x0106, "disks (SATA)" },
        { 0x0108, "disk (NVMe)" }, { 0x0200, "network (cable)" }, { 0x0280, "network (Wi-Fi)" }, { 0x0300, "graphics" },
        { 0x0302, "graphics" }, { 0x0380, "graphics" }, { 0x0401, "sound" }, { 0x0403, "sound" }, { 0x0805, "memory cards" },
        { 0x0c03, "USB" },
    };
    for (int i = 0; i < pci_count; i++) {
        const uint32_t numbers = pci(pci_list[i], 0), kind = pci(pci_list[i], PCI_KIND);
        size_t found = 0;
        while (found < sizeof kinds / sizeof *kinds && kinds[found].kind != kind >> 16)
            found++;
        if (kind >> 24 == BRIDGE >> 8)
            continue;
        print_numbers(numbers, numbers >> 16);
        print(found < sizeof kinds / sizeof *kinds ? kinds[found].name : "something else, kind ");
        if (found == sizeof kinds / sizeof *kinds)
            print_hex(kind >> 16);
        else if (kinds[found].kind == 0x0c03)
            print((kind >> 8 & 0xff) < 0x20 ? " 1" : (kind >> 8 & 0xff) == 0x20 ? " 2" : " 3");
        print("\n");
    }
}

int pci_find(uint32_t what, uint32_t mask, uint32_t value, int from) {
    while (from < pci_count && (pci(pci_list[from], what) & mask) != value)
        from++;
    return from < pci_count ? from : -1;
}
