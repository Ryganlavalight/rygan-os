// Memory: knows which parts of the VM's memory are free, hands them out and takes them back.
#include "cd.h"
#include "kernel.h"
#include "limine.h"

// What each page is used for. A block that was handed out is TAKEN, TAKEN, and so on up to its LAST page.
// If a block is only one page, several can use it, and then it's LAST plus how many more there are.
enum { OFF_LIMITS, FREE, TAKEN, LAST };

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request map_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request window_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
};

__attribute__((used, section(".limine_requests")))
static volatile struct cd_request cd_request = {
    .id = CD_REQUEST_ID,
};

struct cd_response *memory_cd;
size_t memory_total, memory_left;
uint8_t *memory_window;
static uint8_t *pages;      // what each page in the window is used for
static size_t page_count;
static size_t first_free;   // no page before this one is free

// The compiler also calls these two on its own, to empty and copy large variables.
void *memset(void *to, int value, size_t count) {
    void *at = to;
    size_t words = count / 8, rest = count % 8;
    asm volatile("rep stosq" : "+D"(at), "+c"(words) : "a"((uint8_t)value * 0x0101010101010101) : "memory");
    asm volatile("rep stosb" : "+D"(at), "+c"(rest) : "a"(value) : "memory");
    return to;
}

void *memcpy(void *to, const void *from, size_t count) {
    void *at = to;
    size_t words = count / 8, rest = count % 8;  // pictures are big, and 8 bytes at a time is a lot faster
    asm volatile("rep movsq" : "+D"(at), "+S"(from), "+c"(words) : : "memory");
    asm volatile("rep movsb" : "+D"(at), "+S"(from), "+c"(rest) : : "memory");
    return to;
}

size_t strlen(const char *text) {
    size_t length = 0;
    while (text[length])
        length++;
    return length;
}

// These two are for BearSSL. memcpy() goes from the front to the back, so it's fine if `to` comes first.
void *memmove(void *to, const void *from, size_t count) {
    if ((uintptr_t)to - (uintptr_t)from >= count)
        return memcpy(to, from, count);
    for (size_t i = count; i--;)
        ((volatile uint8_t *)to)[i] = ((const uint8_t *)from)[i];
    return to;
}

int memcmp(const void *a, const void *b, size_t count) {
    const volatile uint8_t *x = a, *y = b;
    for (size_t i = 0; i < count; i++)
        if (x[i] != y[i])
            return x[i] - y[i];
    return 0;
}

// shortcut: the bootloader's own memory stays off limits, take it over when RYGAN sets up all of its page tables itself
int memory_start(void) {
    struct limine_memmap_response *map = map_request.response;
    if (!map || !window_request.response)
        return 0;
    memory_window = (uint8_t *)window_request.response->offset;

    struct limine_memmap_entry *largest = NULL;
    for (size_t i = 0; i < map->entry_count; i++) {
        struct limine_memmap_entry *region = map->entries[i];
        if (region->type == LIMINE_MEMMAP_USABLE && (!largest || region->length > largest->length))
            largest = region;
        // The other types belong to the firmware and the hardware.
        if (region->type == LIMINE_MEMMAP_USABLE || region->type == LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE
            || region->type == LIMINE_MEMMAP_EXECUTABLE_AND_MODULES) {
            memory_total += region->length;
            page_count = (region->base + region->length) / PAGE;  // the list is in order, so the last one decides
        }
    }

    // The list of pages needs memory too. It gets the start of the largest region.
    size_t size = page_count / PAGE * PAGE + PAGE;
    if (!largest || largest->length < size)
        return 0;
    pages = memory_window + largest->base;
    largest->base += size;
    largest->length -= size;
    memset(pages, OFF_LIMITS, size);

    for (size_t i = 0; i < map->entry_count; i++) {
        struct limine_memmap_entry *region = map->entries[i];
        if (region->type == LIMINE_MEMMAP_USABLE) {
            memset(pages + region->base / PAGE, FREE, region->length / PAGE);
            memory_left += region->length;
        }
    }

    memory_cd = cd_request.response;
    if (memory_cd) {  // from now on, that's a block like any other, so someone can give it back
        const size_t first = (memory_cd->start - memory_window) / PAGE, last = first + (memory_cd->room - 1) / PAGE;
        memset(pages + first, TAKEN, last - first);
        pages[last] = LAST;
    }
    return 1;
}

void *memory_take(size_t bytes) {
    size_t wanted = bytes / PAGE + (bytes % PAGE != 0), found = 0;
    void *block = NULL;
    uint64_t flags = interrupts_off();  // or two jobs could find the same free pages
    while (first_free < page_count && pages[first_free] != FREE)
        first_free++;
    for (size_t page = first_free; wanted && !block && page < page_count; page++) {
        found = pages[page] == FREE ? found + 1 : 0;
        if (found == wanted) {
            size_t first = page + 1 - wanted;
            memset(pages + first, TAKEN, wanted - 1);
            pages[page] = LAST;
            memory_left -= wanted * PAGE;
            block = memory_window + first * PAGE;
        }
    }
    interrupts_restore(flags);
    return block ? memset(block, 0, wanted * PAGE) : NULL;
}

void memory_give_back(void *block) {
    size_t offset = (uint8_t *)block - memory_window, page = offset / PAGE;
    uint64_t flags = interrupts_off();
    if (offset % PAGE || page >= page_count || pages[page] < TAKEN || (page && pages[page - 1] == TAKEN))
        asm volatile("ud2");  // nobody took this block, so the kernel has a bug: show the crash screen
    if (pages[page] > LAST) {  // someone else still uses it
        pages[page]--;
        interrupts_restore(flags);
        return;
    }
    if (page < first_free)
        first_free = page;
    int last;
    do {
        last = pages[page] == LAST;
        pages[page++] = FREE;
        memory_left += PAGE;
    } while (!last);
    interrupts_restore(flags);
}

int memory_share(void *page) {
    uint8_t *users = &pages[((uint8_t *)page - memory_window) / PAGE];
    uint64_t flags = interrupts_off();
    const int works = *users >= LAST && *users < 255;
    *users += works;
    interrupts_restore(flags);
    return works;
}

int memory_users(const void *page) {
    return pages[((const uint8_t *)page - memory_window) / PAGE] - LAST + 1;
}

// Small blocks share a page, if they have the same size. What's at its start says which one that is.
// shortcut: such a page never goes back, so after many small blocks, RYGAN keeps some memory for more of them
static const uint16_t sizes[] = { 32, 64, 128, 256, 512, 1008, 2032 };
static void *free_blocks[sizeof sizes / sizeof *sizes];  // each one starts with where the next one is
#define SMALL_START 32

void *memory_take_small(size_t bytes) {
    size_t kind = 0;
    while (kind < sizeof sizes / sizeof *sizes && sizes[kind] < bytes)
        kind++;
    if (kind == sizeof sizes / sizeof *sizes)
        return memory_take(bytes);
    uint64_t flags = interrupts_off();
    if (!free_blocks[kind]) {
        uint8_t *page = memory_take(PAGE);
        for (size_t at = SMALL_START; page && at + sizes[kind] <= PAGE; at += sizes[kind]) {
            *(void **)(page + at) = free_blocks[kind];
            free_blocks[kind] = page + at;
        }
        if (page)
            *(size_t *)page = kind;
    }
    void **block = free_blocks[kind];
    if (block)
        free_blocks[kind] = *block;
    interrupts_restore(flags);
    return block ? memset(block, 0, sizes[kind]) : NULL;
}

void memory_give_back_small(void *block) {
    if (!block)
        return;
    if ((uint64_t)block % PAGE == 0) {
        memory_give_back(block);
        return;
    }
    const size_t kind = *(size_t *)((uint64_t)block / PAGE * PAGE);
    uint64_t flags = interrupts_off();
    *(void **)block = free_blocks[kind];
    free_blocks[kind] = block;
    interrupts_restore(flags);
}

#define ADDRESS_BITS 0xffffffffff000  // the part of an entry in a page table that says where something is

void memory_hide(void *page) {
    uint64_t top, *entry = &top;
    asm volatile("mov %%cr3, %0" : "=r"(top));
    for (int shift = 39; shift >= 12; shift -= 9)
        entry = (uint64_t *)(memory_window + (*entry & ADDRESS_BITS)) + ((uint64_t)page >> shift & 511);
    *entry = 0;
    asm volatile("invlpg (%0)" : : "r"(page) : "memory");
}

// Makes a device's memory visible. The bootloader has shown us the first 4 GB and all of the VM's memory, and this adds the
// pages that are missing.
void *memory_device(uint64_t place, size_t bytes) {
    enum { PRESENT = 1, WRITE = 2, DIRECT = 0x18, LARGE = 0x80 };  // DIRECT means that nothing may be kept in the cache
    uint64_t top;
    asm volatile("mov %%cr3, %0" : "=r"(top));
    for (uint64_t at = place; at < place + bytes; at += PAGE) {
        uint64_t address = (uint64_t)memory_window + at, *entry = &top;
        for (int shift = 39; shift >= 12; shift -= 9) {
            uint64_t *table = (uint64_t *)(memory_window + (*entry & ADDRESS_BITS));
            entry = table + (address >> shift & 511);
            if (*entry & PRESENT && (*entry & LARGE || shift == 12))
                break;  // it's there already
            if (*entry & PRESENT)
                continue;
            if (shift == 12) {
                *entry = at | DIRECT | WRITE | PRESENT;
                break;
            }
            uint8_t *new = memory_take(PAGE);
            if (!new)
                return NULL;
            *entry = (new - memory_window) | WRITE | PRESENT;
        }
    }
    return memory_window + place;
}

// Takes all the memory there is, in blocks of 1 MB down to one page, and writes on every page which one it is.
// If each page still says so afterwards, no two blocks overlap and all of the memory works. On a big PC, 1 GB has to do.
int memory_test(void) {
    const size_t enough = 1 << 30;
    struct page {
        struct page *self, *previous;
        size_t count;
        uint8_t rest[PAGE - 24];
    } *block, *last = NULL;
    size_t before = memory_left;

    for (size_t count = 256; count; count /= 2)
        while (before - memory_left < enough && (block = memory_take(count * PAGE))) {
            for (size_t i = 0; i < count; i++)
                block[i].self = &block[i];
            block->previous = last;
            block->count = count;
            last = block;
        }
    int passed = !memory_left || before - memory_left >= enough;
    while (passed && (block = last)) {
        for (size_t i = 0; i < block->count; i++)
            passed &= block[i].self == &block[i];
        last = block->previous;
        memory_give_back(block);
    }
    return passed && memory_left == before;
}

void memory_print(void) {
    print("Memory: ");
    print_number(memory_total >> 20);
    print(" MB, ");
    print_number(memory_left >> 20);
    print(" MB free.");
}
