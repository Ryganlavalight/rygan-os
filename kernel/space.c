// The memory of programs. Each one sees only its own, as a list of areas. A page of an area only takes up real memory once the
// program uses it: the processor then stops and asks, and space_fault() gets the page ready. Until someone writes into it, a
// page can belong to several programs. So a program that starts another one doesn't have to copy anything.
#include "linux.h"

#define THERE         1              // the flags in the processor's tables
#define WRITABLE      2
#define FOR_PROGRAMS  7              // this is the two and that programs may use it
#define ADDRESS_BITS  0xffffffffff000
#define KEPT_FREE     (32 << 20)     // so many bytes stay free for RYGAN itself

static uint64_t kernel_tables;

static uint8_t *at_place(uint64_t entry) {
    return memory_window + (entry & ADDRESS_BITS);
}

void space_use(const struct space *space) {
    if (!kernel_tables)  // nobody has changed them yet
        asm volatile("mov %%cr3, %0" : "=r"(kernel_tables));
    asm volatile("mov %0, %%cr3" : : "r"(space ? space->tables : kernel_tables) : "memory");
}

static void forget(uint64_t address) {  // the processor remembers old entries otherwise
    asm volatile("invlpg (%0)" : : "r"(address) : "memory");
}

static void *take_page(struct space *space) {
    if (space->pages >= space->most || (memory_left < KEPT_FREE && !tree_make_room()))
        return NULL;
    void *page = memory_take(PAGE);
    space->pages += page != NULL;
    return page;
}

struct space *space_new(size_t most) {
    struct space *space = memory_take_small(sizeof *space);
    if (!space)
        return NULL;
    space->users = 1;
    space->most = most;
    uint64_t *tables = take_page(space);
    if (!tables) {
        memory_give_back_small(space);
        return NULL;
    }
    // The upper half of the first table is the kernel's own. It's off limits for programs, but interrupts need it.
    memcpy(tables + 256, memory_window + kernel_tables + PAGE / 2, PAGE / 2);
    space->tables = (uint8_t *)tables - memory_window;
    return space;
}

// The processor finds a page by way of four levels of tables. This finds its entry in the last one, or returns NULL.
static uint64_t *find_page(struct space *space, uint64_t address, int make_tables) {
    uint64_t *table = (uint64_t *)(memory_window + space->tables);
    for (int shift = 39;; shift -= 9) {
        uint64_t *entry = table + (address >> shift & 511);
        if (shift == 12)
            return entry;
        if (!*entry) {
            uint8_t *new = make_tables ? take_page(space) : NULL;
            if (!new)
                return NULL;
            if (*entry) {  // another thread was faster
                memory_give_back(new);
                space->pages--;
            } else {
                *entry = (new - memory_window) | FOR_PROGRAMS;
            }
        }
        table = (uint64_t *)at_place(*entry);
    }
}

// Gives back a table, and all that the lower half of the first one leads to. The upper half is the kernel's.
static void give_back(uint64_t entry, int level) {
    uint64_t *table = (uint64_t *)at_place(entry);
    for (int i = 0; level && i < (level == 4 ? 256 : 512); i++)
        if (table[i])
            give_back(table[i], level - 1);
    memory_give_back(table);
}

static struct area *find(struct space *space, uint64_t address) {
    struct area *area = space->last;
    if (!area || address < area->start || address >= area->end)
        for (area = space->areas; area && address >= area->end;)
            area = area->next;
    if (!area || address < area->start)
        return NULL;
    return space->last = area;
}

static struct area *copy_area(const struct area *from) {
    struct area *area = memory_take_small(sizeof *area);
    if (area) {
        *area = *from;
        if (area->node)
            area->node->users++;
    }
    return area;
}

static void drop_area(struct area *area) {
    node_drop(area->node);
    memory_give_back_small(area);
}

// Makes sure that no area goes across this address.
static int cut(struct space *space, uint64_t address) {
    struct area *area = find(space, address);
    if (!area || area->start == address)
        return 1;
    struct area *rest = copy_area(area);
    if (!rest)
        return 0;
    rest->start = address;
    rest->at += address - area->start;
    area->end = address;
    area->next = rest;
    return 1;
}

static void take_out_pages(struct space *space, const struct area *area, uint64_t start, uint64_t end) {
    for (uint64_t at = start; at < end; at += PAGE) {
        uint64_t *entry = find_page(space, at, 0);
        if (!entry) {  // there is no table for these 512 pages, so go on after them
            at = (at | (512 * PAGE - 1)) + 1 - PAGE;
            continue;
        }
        if (!*entry)
            continue;
        if (area->is_shared && area->node && *entry & WRITABLE)
            node_dirty(area->node, (area->at + at - area->start) / PAGE);
        memory_give_back(at_place(*entry));
        *entry = 0;
        space->pages--;
        forget(at);
    }
}

// Finds a place where nothing is, above all that has a fixed place.
static uint64_t find_gap(const struct space *space, uint64_t size) {
    uint64_t start = MAP_START;
    for (const struct area *area = space->areas; area; area = area->next)
        if (area->end > start) {
            if (area->start >= start + size + PAGE)  // a page stays free in between, so that a program that goes too far gets noticed
                break;
            start = area->end + PAGE;
        }
    return start + size <= PROGRAM_TOP ? start : 0;
}

static uint64_t whole(uint64_t size) {
    return (size + PAGE - 1) / PAGE * PAGE;
}

static int is_in_range(uint64_t address, uint64_t size) {
    return address >= PAGE && address <= PROGRAM_TOP && size <= PROGRAM_TOP - address;
}

int64_t space_map(struct space *space, uint64_t address, uint64_t size, int rights, int is_shared, struct node *node, uint64_t at) {
    size = whole(size);
    if (!size || size > PROGRAM_TOP || address % PAGE || at % PAGE)
        return EINVAL;
    if (!address)
        address = find_gap(space, size);
    uint64_t pages = size / PAGE;
    for (const struct area *a = space->areas; a; a = a->next)
        pages += a->rights && !a->node ? (a->end - a->start) / PAGE : 0;
    if (!is_in_range(address, size) || (rights && !node && pages > space->most))  // better now than when it uses all of that
        return ENOMEM;
    const int64_t problem = space_unmap(space, address, size);
    if (problem)
        return problem;
    struct area **place = &space->areas, *before = NULL;
    for (; *place && (*place)->start < address; place = &(*place)->next)
        before = *place;
    if (before && !node && !before->node && before->end == address && before->rights == rights && before->is_shared == is_shared) {
        before->end += size;  // that's common when a program asks for more memory
        return address;
    }
    struct area *area = memory_take_small(sizeof *area);
    if (!area)
        return ENOMEM;
    *area = (struct area){ *place, address, address + size, node, at, rights, is_shared };
    if (node)
        node->users++;
    *place = area;
    return address;
}

int64_t space_unmap(struct space *space, uint64_t address, uint64_t size) {
    size = whole(size);
    if (address % PAGE || !size || !is_in_range(address, size))
        return EINVAL;
    const uint64_t end = address + size;
    if (!cut(space, address) || !cut(space, end))
        return ENOMEM;
    space->last = NULL;
    for (struct area **place = &space->areas; *place && (*place)->start < end;) {
        struct area *area = *place;
        if (area->start < address) {
            place = &area->next;
            continue;
        }
        take_out_pages(space, area, area->start, area->end);
        *place = area->next;
        drop_area(area);
    }
    return 0;
}

int64_t space_protect(struct space *space, uint64_t address, uint64_t size, int rights) {
    size = whole(size);
    if (address % PAGE || !is_in_range(address, size))
        return EINVAL;
    const uint64_t end = address + size;
    if (!cut(space, address) || !cut(space, end))
        return ENOMEM;
    for (struct area *area = space->areas; area && area->start < end; area = area->next) {
        if (area->start < address)
            continue;
        const int loses = area->rights & ~rights;
        area->rights = rights;
        for (uint64_t at = area->start; loses && at < area->end; at += PAGE) {
            uint64_t *entry = find_page(space, at, 0);
            if (!entry) {
                at = (at | (512 * PAGE - 1)) + 1 - PAGE;
                continue;
            }
            if (area->is_shared && area->node && *entry & WRITABLE)
                node_dirty(area->node, (area->at + at - area->start) / PAGE);
            if (*entry)  // without any rights, it's only the kernel's, and a program that asks for it finds out in space_fault()
                *entry = rights ? (*entry & ~(uint64_t)WRITABLE) | (FOR_PROGRAMS - WRITABLE) : *entry & ~(uint64_t)(FOR_PROGRAMS - THERE);
            forget(at);
        }
    }
    return 0;
}

int64_t space_move(struct space *space, uint64_t address, uint64_t size, uint64_t new_size, int may_move) {
    size = whole(size);
    new_size = whole(new_size);
    struct area *area = find(space, address);
    if (address % PAGE || !size || !new_size || !area || size > area->end - address)
        return area ? EINVAL : EFAULT;
    if (new_size <= size) {
        if (new_size < size)
            space_unmap(space, address + new_size, size - new_size);
        return address;
    }
    if (area->end == address + size && (!area->next || area->next->start >= address + new_size + PAGE) && address + new_size <= PROGRAM_TOP) {
        area->end = address + new_size;
        return address;
    }
    if (!may_move)
        return ENOMEM;
    if (!cut(space, address) || !cut(space, address + size))
        return ENOMEM;
    area = find(space, address);
    const int64_t new = space_map(space, 0, new_size, area->rights, area->is_shared, area->node, area->at);
    if (new < 0)
        return new;
    for (uint64_t at = 0; at < size; at += PAGE) {
        uint64_t *from = find_page(space, address + at, 0), *to = from && *from ? find_page(space, new + at, 1) : NULL;
        if (!from) {
            at = ((address + at) | (512 * PAGE - 1)) + 1 - PAGE - address;
            continue;
        }
        if (*from && !to) {
            space_unmap(space, new, new_size);
            return ENOMEM;
        }
        if (to) {
            *to = *from;
            *from = 0;
            forget(address + at);
        }
    }
    space_unmap(space, address, size);
    return new;
}

int64_t space_heap(struct space *space, uint64_t end) {
    if (end < space->heap_start || end > MAP_START)
        return space->heap_end;
    const uint64_t old = whole(space->heap_end), new = whole(end);
    if (new > old && space_map(space, old, new - old, MAY_READ | MAY_WRITE, 0, NULL, 0) < 0)
        return space->heap_end;
    if (new < old)
        space_unmap(space, new, old - new);
    return space->heap_end = end;
}

void space_empty(struct space *space, uint64_t address, uint64_t size) {
    for (struct area *area = space->areas; area; area = area->next)
        if (area->end > address && area->start < address + size)
            take_out_pages(space, area, area->start > address ? area->start : address / PAGE * PAGE,
                           area->end < address + size ? area->end : address + size);
}

struct space *space_copy(struct space *from) {
    struct space *space = space_new(from->most);
    if (!space)
        return NULL;
    space->heap_start = from->heap_start;
    space->heap_end = from->heap_end;
    struct area **place = &space->areas;
    int works = 1;
    for (const struct area *area = from->areas; works && area; area = area->next) {
        struct area *const copy = *place = copy_area(area);
        if (!copy) {
            works = 0;
            break;
        }
        copy->next = NULL;
        place = &copy->next;
        for (uint64_t at = area->start; works && !area->is_shared && at < area->end; at += PAGE) {  // the others come from their file
            uint64_t *entry = find_page(from, at, 0);
            if (!entry)
                at = (at | (512 * PAGE - 1)) + 1 - PAGE;
            if (!entry || !*entry)
                continue;
            uint64_t *to = find_page(space, at, 1);
            if (to && memory_share(at_place(*entry))) {
                *to = *entry &= ~(uint64_t)WRITABLE;
                space->pages++;
            } else {
                uint8_t *page = to ? take_page(space) : NULL;
                if (page)
                    *to = (memcpy(page, at_place(*entry), PAGE) - (void *)memory_window) | FOR_PROGRAMS;
                works = page != NULL;
            }
        }
    }
    space_use(from);  // it may not write into those pages any more
    if (works)
        return space;
    space_drop(space);
    return NULL;
}

void space_drop(struct space *space) {
    if (!space || --space->users)
        return;
    for (struct area *area = space->areas, *next; area; area = next) {
        next = area->next;
        if (area->is_shared && area->node)
            take_out_pages(space, area, area->start, area->end);  // what's new goes into the file
        drop_area(area);
    }
    give_back(space->tables, 4);
    memory_give_back_small(space);
}

int space_fault(struct space *space, uint64_t address, int writes) {
    const struct area *area = find(space, address);
    address = address / PAGE * PAGE;
    if (!area || !area->rights || (writes && !(area->rights & MAY_WRITE)))
        return 0;
    const uint64_t number = (area->at + address - area->start) / PAGE;
    struct node *const node = area->node;
    const int is_shared = area->is_shared, may_write = area->rights & MAY_WRITE;
    if (node && number >= whole(node->size) / PAGE)  // after the end of the file
        return 0;
    uint64_t *entry = find_page(space, address, 1);
    if (!entry)
        return -1;
    if (*entry && !writes) {
        *entry |= FOR_PROGRAMS - WRITABLE;
        return 1;
    }
    if (*entry && is_shared) {
        if (node)
            node_dirty(node, number);
        *entry |= FOR_PROGRAMS;
        forget(address);
        return 1;
    }
    if (*entry && memory_users(at_place(*entry)) == 1) {  // everyone else has gone
        *entry |= FOR_PROGRAMS;
        forget(address);
        return 1;
    }
    uint8_t *new = !node || (writes && !is_shared) ? take_page(space) : NULL, *page = NULL;  // first, because that may take unused pages away
    if (!new && (!node || (writes && !is_shared)))
        return -1;
    if (node && !*entry) {
        node->users++;
        page = node_page(node, number, writes && is_shared);
        node_drop(node);
    }
    if (*entry ? 0 : node && !page) {
        if (new) {
            memory_give_back(new);
            space->pages--;
        }
        return -1;
    }
    if (new && *entry) {
        memcpy(new, at_place(*entry), PAGE);
        memory_give_back(at_place(*entry));
        space->pages--;
    } else if (new && page) {
        memcpy(new, page, PAGE);
    } else if (!new) {
        if (!memory_share(page))  // shortcut: 250 programs can share a page, and the next one fails. Count further if that ever happens
            return -1;
        new = page;
        space->pages++;
        *entry = (new - memory_window) | (FOR_PROGRAMS - (is_shared && writes ? 0 : WRITABLE));
        forget(address);
        return 1;
    }
    *entry = (new - memory_window) | (FOR_PROGRAMS - (may_write ? 0 : WRITABLE));
    forget(address);
    return 1;
}

int space_ready(struct space *space, uint64_t address, uint64_t size, int writes) {
    if (!space || !is_in_range(address, size))
        return 0;
    for (uint64_t at = address / PAGE * PAGE; at < address + size; at += PAGE) {
        const struct area *area = find(space, at);
        if (!area)
            return 0;
        const int will_write = writes < 0 ? area->rights & MAY_WRITE : writes;
        const uint64_t *entry = area->rights & (will_write ? MAY_WRITE : MAY_READ | MAY_RUN) ? find_page(space, at, 0) : NULL;
        if ((!entry || !(*entry & THERE) || (will_write && !(*entry & WRITABLE))) && space_fault(space, at, will_write) != 1)
            return 0;
    }
    return 1;
}

uint64_t space_place(struct space *space, uint64_t address) {
    const uint64_t *entry = find_page(space, address, 0);
    return entry && *entry ? (*entry & ADDRESS_BITS) + address % PAGE : 0;
}

// The kernel was about to use an address that the program has just given up in another thread. It gets an empty page there, so that
// it can go on, and the program has to end.
int space_patch(struct space *space, uint64_t address) {
    uint64_t *entry = find_page(space, address, 1);
    if (!entry || *entry)
        return 0;
    uint8_t *new = memory_take(PAGE);
    if (!new)
        return 0;
    space->pages++;
    *entry = (new - memory_window) | FOR_PROGRAMS;
    return 1;
}
