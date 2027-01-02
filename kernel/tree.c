// The files of the Linux folder. Linux programs need more from them than RYGAN's own files can do: links, rights, names with
// capitals that matter, and thousands of small files that change all the time. So they're in a tree in the memory, and on the
// disk, all of them are in a few big files of RYGAN's, linux/part-1 and so on, in blocks of 4 KB. At their start is where the
// list of everything is. A new version of a block or of the list always goes where nothing is, and the old one only becomes
// free when the new list is complete. So if the power goes off, all is as it was a few seconds before.
// files.c asks this file about all names that start with linux/, so the Files app and the editor get at them, too.
// shortcut: each time, all of the list gets written. With 50,000 files, that's a few MB. Only add what's new when that's too slow
#include "linux.h"

#define PART        "linux/part-"
#define PART_BLOCKS 4096             // a part has 16 MB
#define MOST_PARTS  1024             // and this is 16 GB. shortcut: RYGAN's own list has room for 4,096 files, so this could be more
#define MOST_DIRTY  4096             // after so many pages that the disk doesn't know yet, programs have to wait for it
#define AT_ONCE     256              // pages that go to the disk together,
#define AHEAD       32               // and that come from there
#define RESERVE     (64 + node_count / 8)  // blocks that stay free for the list
#define EVERY       (2 * TICKS_PER_SECOND)

static const char magic[8] = "RYGANLX1";
#define RUNS 500
struct top {                          // of the first part. There are two, and the newer one counts
    char magic[8];
    uint64_t serial, size, sum;       // how long the list is, and a number that's different if there's a mistake in it
    uint32_t runs, next_number;
    struct {
        uint32_t start, count;
    } run[RUNS];                      // the blocks where the list is
    uint64_t own_sum;
};
_Static_assert(sizeof(struct top) <= PAGE, "The start of the first part has to fit in one block");

enum { IN_USE = 1, IN_LIST = 2, IN_NEXT_LIST = 4 };  // what needs a block: the files as they are now, or as the last or the next list has them
static uint8_t *use[MOST_PARTS];      // for each block
static uint32_t parts, free_blocks, cursor = 2;
static uint64_t serial;
static uint32_t next_number = 1, node_count;
static size_t dirty_pages;
static int has_changed, stays, keeps; // the list on the disk isn't right any more; there is a disk; keep() is running
static char saving, reading, starting;
static struct node *nodes;
struct node *tree_root;

uint64_t time_now(void) {
    static uint64_t base, looked_at;
    const uint64_t tick = 1000000000 / TICKS_PER_SECOND;
    if (!base || ticks - looked_at > 60 * TICKS_PER_SECOND) {
        const uint64_t new = clock_now() * 1000000000 - ticks * tick;
        if (new - base + 2000000000 > 4000000000)  // otherwise, it's only because the clock has no parts of a second
            base = new;
        looked_at = ticks;
    }
    return base + ticks * tick;
}

// The disk.

static void part_name(char name[NAME_ROOM], uint32_t part) {
    char text[16];
    text[15] = 0;
    const char *number = digits(text + 15, part + 1, 10);
    memset(name, 0, NAME_ROOM);
    memcpy(name, PART, sizeof PART - 1);
    memcpy(name + sizeof PART - 1, number, strlen(number));
}

// Reads or writes blocks that are next to each other. Returns 0 if that didn't work.
static int move_blocks(uint32_t block, void *data, uint32_t count, int writes) {
    char name[NAME_ROOM];
    for (uint32_t some; count; count -= some, block += some, data = (uint8_t *)data + (size_t)some * PAGE) {
        some = PART_BLOCKS - block % PART_BLOCKS;
        some = count < some ? count : some;
        part_name(name, block / PART_BLOCKS);
        if (!file_piece(name, (uint64_t)(block % PART_BLOCKS) * PAGE, data, (size_t)some * PAGE, writes))
            return 0;
    }
    return 1;
}

static void set_use(uint32_t block, int what, int is_so) {
    uint8_t *of = &use[block / PART_BLOCKS][block % PART_BLOCKS];
    free_blocks -= !*of;
    *of = is_so ? *of | what : *of & ~what;
    free_blocks += !*of;
}

static int add_part(void) {
    char name[NAME_ROOM];
    uint8_t *new = parts < MOST_PARTS ? memory_take(PART_BLOCKS) : NULL;
    if (!new)
        return 0;
    const uint32_t part = parts;
    part_name(name, part);
    const char *problem = file_room(name, (uint64_t)PART_BLOCKS * PAGE);
    if (problem || part != parts) {
        memory_give_back(new);
        return !problem;
    }
    use[parts++] = new;
    free_blocks += PART_BLOCKS;
    if (part == 0) {
        set_use(0, IN_USE, 1);
        set_use(1, IN_USE, 1);
    }
    return 1;
}

// Makes sure that so many more pages will fit on the disk.
static int has_room(size_t pages) {
    while (stays && free_blocks < dirty_pages + pages + RESERVE)
        if (!add_part())
            return 0;
    return stays || memory_left > (64 << 20) + pages * PAGE;
}

static uint32_t take_block(int what) {  // there always is one, because of has_room()
    const uint32_t all = parts * PART_BLOCKS;
    for (uint32_t i = 0; i < all; i++) {
        cursor = cursor + 1 < all ? cursor + 1 : 2;
        if (!use[cursor / PART_BLOCKS][cursor % PART_BLOCKS]) {
            set_use(cursor, what, 1);
            return cursor;
        }
    }
    return 0;
}

void tree_space(uint64_t *all, uint64_t *left) {
    const uint64_t on_disk = stays ? files_left() / PAGE : memory_left / PAGE;
    *left = free_blocks + on_disk;
    *all = (uint64_t)parts * PART_BLOCKS + on_disk;
}

// Nodes: whatever can have a name.

struct node *node_new(uint32_t mode, int is_temporary) {
    struct node *node = memory_take_small(sizeof *node);
    if (!node)
        return NULL;
    node->mode = mode;
    node->users = 1;
    node->is_temporary = is_temporary;
    node->number = next_number++;
    node->read_at = node->written_at = node->changed_at = time_now();
    if (!is_temporary) {
        node->next = nodes;
        if (nodes)
            nodes->before = node;
        nodes = node;
        node_count++;
        has_changed = 1;
    }
    return node;
}

static void mark(struct node *node, struct piece *piece, int is_dirty) {
    if (piece->is_dirty == is_dirty)
        return;
    piece->is_dirty = is_dirty;
    node->dirty += is_dirty ? 1 : -1;
    dirty_pages += node->is_temporary ? 0 : is_dirty ? 1 : -1;
}

static void empty_piece(struct node *node, struct piece *piece) {
    mark(node, piece, 0);
    if (piece->data)
        memory_give_back(piece->data);
    if (piece->block)
        set_use(piece->block, IN_USE, 0);
    *piece = (struct piece){ 0 };
}

void node_drop(struct node *node) {
    if (!node || --node->users || node->links)
        return;
    for (size_t i = 0; i < node->room; i++)
        empty_piece(node, &node->pieces[i]);
    for (struct entry *entry = node->first, *next; entry; entry = next) {
        next = entry->next;
        memory_give_back_small(entry);
    }
    if (!node->is_temporary) {
        *(node->before ? &node->before->next : &nodes) = node->next;
        if (node->next)
            node->next->before = node->before;
        node_count--;
        has_changed = 1;
    }
    memory_give_back_small(node->pieces);
    memory_give_back_small(node->text);
    memory_give_back_small(node);
}

void node_touch(struct node *node, int is_written) {
    node->changed_at = time_now();
    if (is_written)
        node->written_at = node->changed_at;
    has_changed |= !node->is_temporary;
}

struct entry *node_entry(const struct node *folder, const char *name) {
    const size_t length = strlen(name);
    struct entry *entry = folder->first;
    while (entry && (entry->length != length || *entry->name != *name || memcmp(entry->name, name, length)))
        entry = entry->next;
    return entry;
}

static int64_t add_entry(struct node *folder, const char *name, struct node *node) {
    const size_t length = strlen(name);
    struct entry *entry = memory_take_small(sizeof *entry + length + 1);
    if (!entry)
        return ENOMEM;
    entry->node = node;
    entry->number = ++folder->entries;
    entry->length = length;
    memcpy(entry->name, name, length);
    *(folder->last ? &folder->last->next : &folder->first) = entry;
    folder->last = entry;
    node->links++;
    if ((node->mode & KIND) == FOLDER) {
        node->parent = folder;
        folder->links++;  // its .. leads here
    }
    return 0;
}

int64_t node_link(struct node *folder, const char *name, struct node *node) {
    const int64_t problem = add_entry(folder, name, node);
    if (problem)
        return problem;
    node_touch(folder, 1);
    node_touch(node, 0);
    return 0;
}

int64_t node_unlink(struct node *folder, const char *name) {
    struct entry *before = NULL, *entry = folder->first;
    for (; entry && (entry->length != strlen(name) || memcmp(entry->name, name, entry->length)); entry = entry->next)
        before = entry;
    if (!entry)
        return ENOENT;
    struct node *node = entry->node;
    *(before ? &before->next : &folder->first) = entry->next;
    if (folder->last == entry)
        folder->last = before;
    memory_give_back_small(entry);
    node->users++;
    node->links--;
    if ((node->mode & KIND) == FOLDER) {
        folder->links--;
        node->parent = NULL;
    }
    node_touch(folder, 1);
    node_touch(node, 0);
    node_drop(node);
    return 0;
}

int64_t node_make(struct place *place, uint32_t mode, struct node **made) {
    if (!place->folder->links && place->folder != tree_root)
        return ENOENT;  // someone has deleted it
    if (!has_room(1))
        return ENOSPC;
    struct node *node = node_new(mode, 0);
    const int64_t problem = node ? node_link(place->folder, place->name, node) : ENOMEM;
    if (problem || !made)
        node_drop(node);
    if (!problem && made)
        *made = node;
    return problem;
}

// Makes sure that there is an entry for this page of a file.
static int make_pieces(struct node *node, size_t count) {
    if (count <= node->room)
        return 1;
    size_t room = node->room ? node->room : 2;
    while (room < count)
        room *= 2;
    struct piece *bigger = memory_take_small(room * sizeof *bigger);
    if (!bigger)
        return 0;
    memcpy(bigger, node->pieces, node->room * sizeof *bigger);
    memory_give_back_small(node->pieces);
    node->pieces = bigger;
    node->room = room;
    return 1;
}

// Gets a page of a file from the disk, and those after it, because whoever reads this one probably wants them soon.
static int load(struct node *node, size_t number) {
    static uint8_t *buffer;
    HOLD(reading);
    if (!buffer)
        buffer = memory_take(AHEAD * PAGE);
    const struct piece *piece = &node->pieces[number];
    if (!buffer)
        return 0;
    if (piece->data)
        return 1;  // that has happened while this waited
    const uint32_t block = piece->block;
    uint32_t count = 1;
    while (count < AHEAD && number + count < node->room && !piece[count].data && piece[count].block == block + count)
        count++;
    if (!move_blocks(block, buffer, count, 0))
        return 0;
    for (uint32_t i = 0; i < count && number + i < node->room; i++) {
        uint8_t *page = memory_take(PAGE);
        struct piece *place = &node->pieces[number + i];
        if (!page)
            return i > 0;
        if (place->data || place->block != block + i) {
            memory_give_back(page);
            continue;
        }
        place->data = memcpy(page, buffer + i * PAGE, PAGE);
    }
    return 1;
}

uint8_t *node_page(struct node *node, uint64_t number, int writes) {
    if (number >= 1 << 24 || !make_pieces(node, number + 1))
        return NULL;
    if (memory_left < (32 << 20))
        tree_make_room();
    struct piece *piece = &node->pieces[number];
    if (!piece->data && piece->block && !load(node, number))
        return NULL;
    piece = &node->pieces[number];
    if (!piece->data && memory_left > (16 << 20))
        piece->data = memory_take(PAGE);
    if (!piece->data)
        return NULL;
    piece->was_used = 1;
    if (writes)
        node_dirty(node, number);
    return piece->data;
}

void node_dirty(struct node *node, uint64_t number) {
    if (number >= node->room || !node->pieces[number].data)
        return;
    mark(node, &node->pieces[number], 1);
    has_changed |= !node->is_temporary;
}

int64_t node_read(struct node *node, uint64_t at, void *to, size_t size) {
    const uint64_t left = at < node->size ? node->size - at : 0;
    size = size < left ? size : left;
    for (size_t done = 0, some; done < size; done += some) {
        const uint64_t place = at + done;
        some = PAGE - place % PAGE < size - done ? PAGE - place % PAGE : size - done;
        const uint8_t *page = node_page(node, place / PAGE, 0);
        if (!page)
            return done ? (int64_t)done : EIO;
        memcpy((uint8_t *)to + done, page + place % PAGE, some);
    }
    return size;
}

int64_t node_write(struct node *node, uint64_t at, const void *from, size_t size) {
    if (at + size < at || at + size > (uint64_t)1 << 36)
        return EFBIG;
    if (size && at > node->size) {  // what's in between is empty
        const int64_t problem = node_size(node, at);
        if (problem)
            return problem;
    }
    for (size_t done = 0, some; done < size; done += some) {
        const uint64_t place = at + done;
        some = PAGE - place % PAGE < size - done ? PAGE - place % PAGE : size - done;
        if (!node->is_temporary && dirty_pages > MOST_DIRTY && stays)
            tree_save();
        if (!node->is_temporary && !has_room(1))
            return done ? (int64_t)done : ENOSPC;
        uint8_t *page = node_page(node, place / PAGE, 1);
        if (!page)
            return done ? (int64_t)done : ENOMEM;
        memcpy(page + place % PAGE, (const uint8_t *)from + done, some);
        if (place + some > node->size)
            node->size = place + some;
    }
    node_touch(node, 1);
    node->has_changed = 1;
    return size;
}

int64_t node_size(struct node *node, uint64_t size) {
    if (size > (uint64_t)1 << 36)
        return EFBIG;
    if (size < node->size && size % PAGE) {  // the rest of its last page has to be empty, in case it gets longer again
        uint8_t *page = node_page(node, size / PAGE, 1);
        if (!page)
            return EIO;
        memset(page + size % PAGE, 0, PAGE - size % PAGE);
    }
    for (size_t i = (size + PAGE - 1) / PAGE; size < node->size && i < node->room; i++)
        empty_piece(node, &node->pieces[i]);
    node->size = size;
    node_touch(node, 1);
    node->has_changed = 1;
    return 0;
}

// Forgets pages that are on the disk, too, and that nobody has needed for a while.
int tree_make_room(void) {
    int found = 0;
    for (int round = 0; round < 2 && found < 1024; round++)
        for (struct node *node = nodes; node && found < 1024; node = node->next)
            for (size_t i = 0; i < node->room && found < 1024; i++) {
                struct piece *piece = &node->pieces[i];
                if (!piece->data || piece->is_dirty || memory_users(piece->data) > 1)
                    continue;
                if (piece->was_used && !round) {
                    piece->was_used = 0;
                    continue;
                }
                memory_give_back(piece->data);
                piece->data = NULL;
                found++;
            }
    return found;
}

// The list.

struct stream {
    uint8_t *at;                      // NULL to find out how long it gets
    size_t size, room;                // when reading, room is where it ends
    int is_broken;
};

static void put(struct stream *s, const void *data, size_t size) {
    if (s->at)
        memcpy(s->at + s->size, data, size);
    s->size += size;
}

static void get(struct stream *s, void *to, size_t size) {
    if (s->is_broken || size > s->room - s->size) {
        s->is_broken = 1;
        memset(to, 0, size);
        return;
    }
    memcpy(to, s->at + s->size, size);
    s->size += size;
}

struct saved {                        // a node in the list. After that comes what's in a folder, where a link leads, or where a file is
    uint32_t number, mode, owner, group, device, parts;
    uint64_t size, read_at, written_at, changed_at;
};

struct run {
    uint32_t at, block, count;
};

static uint64_t sum_of(const uint8_t *data, size_t size) {
    uint64_t sum = 0xcbf29ce484222325;
    for (size_t i = 0; i < size; i++)
        sum = (sum ^ data[i]) * 0x100000001b3;
    return sum;
}

static void put_runs(struct stream *s, const struct node *node, uint32_t *count) {
    struct run run = { 0 };
    for (size_t i = 0; i < node->room; i++) {
        const uint32_t block = node->pieces[i].block;
        if (run.count && (block != run.block + run.count || i != run.at + run.count)) {
            if (s)
                put(s, &run, sizeof run);
            ++*count;
            run.count = 0;
        }
        if (block && !run.count)
            run = (struct run){ i, block, 0 };
        run.count += block != 0;
    }
    if (run.count && s)
        put(s, &run, sizeof run);
    *count += run.count != 0;
}

static void put_list(struct stream *s) {
    for (const struct node *node = nodes; node; node = node->next) {
        if (!node->links && node != tree_root)
            continue;
        const int kind = node->mode & KIND;
        struct saved saved = { node->number, node->mode, node->owner, node->group, node->device, 0,
                               node->size, node->read_at, node->written_at, node->changed_at };
        uint32_t unused = 0;
        for (const struct entry *entry = node->first; entry; entry = entry->next)
            saved.parts++;
        if (kind == LINK)
            saved.parts = strlen(node->text);
        if (kind == PLAIN_FILE)
            put_runs(NULL, node, &saved.parts);
        put(s, &saved, sizeof saved);
        for (const struct entry *entry = node->first; entry; entry = entry->next) {
            put(s, &entry->node->number, 4);
            put(s, &entry->length, 1);
            put(s, entry->name, entry->length);
        }
        if (kind == LINK)
            put(s, node->text, saved.parts);
        if (kind == PLAIN_FILE)
            put_runs(s, node, &unused);
    }
}

// Writes new pages to the disk. Returns how many there were, or -1 if that didn't work.
static int save_pages(uint8_t *buffer) {
    static uint32_t blocks[AT_ONCE];
    static uint8_t *pages[AT_ONCE];   // nobody else may forget these until they're on the disk
    int count = 0, works = 1;
    for (struct node *node = nodes; node && count < AT_ONCE; node = node->next)
        for (size_t i = 0; node->dirty && i < node->room && count < AT_ONCE; i++) {
            struct piece *piece = &node->pieces[i];
            if (!piece->is_dirty)
                continue;
            const uint32_t block = take_block(IN_USE);
            if (!block) {
                works = 0;
                break;
            }
            if (piece->block)
                set_use(piece->block, IN_USE, 0);
            piece->block = blocks[count] = block;
            pages[count] = memory_share(piece->data) ? piece->data : NULL;
            mark(node, piece, 0);
            memcpy(buffer + count++ * PAGE, piece->data, PAGE);
        }
    for (int i = 0, some; i < count; i += some) {
        for (some = 1; i + some < count && blocks[i + some] == blocks[i] + some;)
            some++;
        works = works && move_blocks(blocks[i], buffer + i * PAGE, some, 1);
    }
    for (int i = 0; i < count; i++)
        if (pages[i])
            memory_give_back(pages[i]);
    return works ? count : -1;
}

enum { BEGIN, COMPLETE, GIVE_UP };    // what happens to the next list
static void change_uses(int how) {
    for (uint32_t i = 0; i < parts * PART_BLOCKS; i++) {
        uint8_t *of = &use[i / PART_BLOCKS][i % PART_BLOCKS];
        if (!*of)
            continue;
        if (how == BEGIN)
            *of |= *of & IN_USE ? IN_NEXT_LIST : 0;
        if (how == COMPLETE)
            *of = (*of & IN_USE) | (*of & IN_NEXT_LIST ? IN_LIST : 0);
        if (how == GIVE_UP)
            *of &= ~IN_NEXT_LIST;
        free_blocks += !*of;
    }
}

static int64_t save(void) {
    static uint8_t *buffer;
    static struct top top;            // it's too big for the stack
    if (!buffer)
        buffer = memory_take(AT_ONCE * PAGE);
    if (!buffer)
        return ENOMEM;
    if (!has_room(0))
        return ENOSPC;
    has_changed = 0;
    for (int count = AT_ONCE; count == AT_ONCE;)
        if ((count = save_pages(buffer)) < 0)
            return EIO;

    // From here on until the list is complete in the memory, nobody else gets a turn.
    struct stream s = { 0 };
    put_list(&s);
    const uint32_t count = (s.size + PAGE - 1) / PAGE;
    while (free_blocks < count + 1)
        if (!add_part())
            return ENOSPC;
    s.size = 0;
    put_list(&s);                     // once more, because add_part() may have waited
    const size_t size = s.size;
    const uint32_t blocks = (size + PAGE - 1) / PAGE;
    s = (struct stream){ .at = memory_take((size_t)blocks * PAGE) };
    if (!s.at || blocks > free_blocks) {
        if (s.at)
            memory_give_back(s.at);
        return s.at ? EAGAIN : ENOMEM;
    }
    put_list(&s);
    change_uses(BEGIN);
    memset(&top, 0, sizeof top);
    memcpy(top.magic, magic, sizeof magic);
    top.serial = serial + 1;
    top.size = size;
    top.sum = sum_of(s.at, size);
    top.next_number = next_number;
    for (uint32_t i = 0; i < blocks; i++) {
        const uint32_t block = take_block(IN_NEXT_LIST);
        if (top.runs && top.run[top.runs - 1].start + top.run[top.runs - 1].count == block) {
            top.run[top.runs - 1].count++;
        } else if (top.runs < RUNS) {
            top.run[top.runs].start = block;
            top.run[top.runs++].count = 1;
        } else {  // shortcut: with such a full and mixed up disk, nothing gets saved any more. Put the blocks in order then
            memory_give_back(s.at);
            change_uses(GIVE_UP);
            return ENOSPC;
        }
    }
    top.own_sum = sum_of((const uint8_t *)&top, offsetof(struct top, own_sum));
    int works = 1;
    for (uint32_t i = 0, at = 0; works && i < top.runs; at += top.run[i++].count)
        works = move_blocks(top.run[i].start, s.at + (size_t)at * PAGE, top.run[i].count, 1);
    memory_give_back(s.at);
    memset(buffer, 0, PAGE);
    memcpy(buffer, &top, sizeof top);
    if (!works || !move_blocks(top.serial % 2, buffer, 1, 1)) {
        change_uses(GIVE_UP);
        return EIO;
    }
    serial++;
    change_uses(COMPLETE);
    return 0;
}

int64_t tree_save(void) {
    HOLD(saving);
    if (!stays || !tree_root || !has_changed)
        return 0;
    const int before = job_stay(1);
    const int64_t problem = save();
    if (problem)
        has_changed = 1;
    job_stay(before);
    return problem;
}

// Brings what's new to the disk every two seconds.
static void keep(void) {
    for (;; job_sleep(EVERY))
        if (has_changed) {
            tree_save();
            file_changes++;
        }
}

static struct node *add_node(const struct saved *saved) {
    struct node *node = node_new(saved->mode, 0);
    if (!node)
        return NULL;
    node->number = saved->number;
    node->owner = saved->owner;
    node->group = saved->group;
    node->device = saved->device;
    node->size = saved->size;
    node->read_at = saved->read_at;
    node->written_at = saved->written_at;
    node->changed_at = saved->changed_at;
    return node;
}

// Makes the nodes from a list. The first round makes them, and the second one fills the folders.
static int read_list(struct stream *s, uint32_t numbers) {
    struct node **all = memory_take((size_t)numbers * sizeof *all);
    for (int round = 0; all && round < 2; round++)
        for (s->size = 0; s->size < s->room && !s->is_broken;) {
            struct saved saved;
            get(s, &saved, sizeof saved);
            const int kind = saved.mode & KIND;
            if (s->is_broken || saved.number >= numbers || (!round && all[saved.number])) {
                s->is_broken = 1;
                break;
            }
            struct node *node = round ? all[saved.number] : (all[saved.number] = add_node(&saved));
            s->is_broken |= !node;
            if (kind == LINK && node) {
                char *text = saved.parts < PATH_ROOM ? memory_take_small(saved.parts + 1) : NULL;
                s->is_broken |= !text;
                if (text)
                    get(s, text, saved.parts);
                memory_give_back_small(node->text);
                node->text = text;
                continue;
            }
            for (uint32_t i = 0; i < saved.parts && !s->is_broken && kind == FOLDER; i++) {
                uint32_t number;
                uint8_t length;
                char name[NAME_MOST + 1] = "";
                get(s, &number, 4);
                get(s, &length, 1);
                get(s, name, length);
                s->is_broken |= !*name || number >= numbers || (round && (!all[number] || add_entry(node, name, all[number])));
            }
            for (uint32_t i = 0; i < saved.parts && !s->is_broken && kind == PLAIN_FILE; i++) {
                struct run run;
                get(s, &run, sizeof run);
                if (round)
                    continue;
                s->is_broken |= run.block < 2 || (uint64_t)run.block + run.count > (uint64_t)parts * PART_BLOCKS || run.at >= 1 << 24
                    || run.count > 1 << 24 || !make_pieces(node, run.at + run.count);
                for (uint32_t n = 0; n < run.count && !s->is_broken; n++) {
                    node->pieces[run.at + n].block = run.block + n;
                    set_use(run.block + n, IN_USE | IN_LIST, 1);
                }
            }
        }
    if (!all)
        return 0;
    for (uint32_t i = 0; i < numbers; i++)
        if (all[i] && !s->is_broken)
            all[i]->users--;  // only the links count now
    if (numbers > 1)
        tree_root = all[1];
    memory_give_back(all);
    if (s->is_broken || !tree_root)
        return 0;
    tree_root->users++;
    tree_root->parent = tree_root;
    return 1;
}

// Deletes everything in a folder.
static void empty(struct node *folder) {
    while (folder->first) {
        struct node *node = folder->first->node;
        char name[NAME_MOST + 1];
        if ((node->mode & KIND) == FOLDER)
            empty(node);
        memcpy(name, folder->first->name, folder->first->length + 1);
        node_unlink(folder, name);
    }
}

static const char broken[] = "The files linux/part-1 and so on are damaged, so RYGAN leaves them alone. If you delete the folder linux, you get a new one.\n";
static const char no_memory[] = "There isn't enough memory for the Linux folder.\n";

// Reads the newest list on the disk that's complete.
static const char *load_list(void) {
    static struct top tops[2];
    uint8_t *block = memory_take(PAGE);
    char name[NAME_ROOM];
    size_t size;
    if (!block)
        return no_memory;
    for (int i = 0; i < 2; i++) {
        if (move_blocks(i, block, 1, 0))
            memcpy(&tops[i], block, sizeof *tops);
        if (memcmp(tops[i].magic, magic, sizeof magic) || tops[i].runs > RUNS
            || tops[i].own_sum != sum_of((const uint8_t *)&tops[i], offsetof(struct top, own_sum)))
            tops[i].serial = 0;
    }
    memory_give_back(block);
    const struct top *top = &tops[tops[1].serial > tops[0].serial];
    if (!top->serial)
        return broken;
    for (part_name(name, parts); parts < MOST_PARTS && file_exists(name); part_name(name, parts)) {
        file_load(name, NULL, 0, &size);
        use[parts] = memory_take(PART_BLOCKS);
        if (size != (size_t)PART_BLOCKS * PAGE || !use[parts])
            return broken;
        parts++;
        free_blocks += PART_BLOCKS;
    }
    struct stream s = { .room = top->size };
    s.at = top->size < memory_left / 2 ? memory_take((top->size + PAGE) / PAGE * PAGE) : NULL;
    if (!s.at)
        return no_memory;
    set_use(0, IN_USE, 1);
    set_use(1, IN_USE, 1);
    int works = 1;
    for (uint32_t i = 0, at = 0; works && i < top->runs; at += top->run[i++].count) {
        works = top->run[i].start + top->run[i].count <= parts * PART_BLOCKS && (uint64_t)(at + top->run[i].count) * PAGE < top->size + PAGE
            && move_blocks(top->run[i].start, s.at + (size_t)at * PAGE, top->run[i].count, 0);
        for (uint32_t n = 0; works && n < top->run[i].count; n++)
            set_use(top->run[i].start + n, IN_LIST, 1);
    }
    works = works && sum_of(s.at, top->size) == top->sum && read_list(&s, top->next_number);
    memory_give_back(s.at);
    serial = top->serial;
    next_number = top->next_number;
    has_changed = 0;
    return works ? NULL : broken;
}

// A new Linux folder.

static int64_t add_text(const char *path, const char *text, uint32_t mode) {
    struct place place;
    struct node *node;
    int64_t problem = tree_find(tree_root, path, NEEDS_PARENT, &place);
    if (!problem && place.node)
        problem = node_size(place.node, 0);
    node = place.node;
    if (!problem && !node) {
        problem = node_make(&place, PLAIN_FILE | mode, &node);
        if (!problem)
            node->users--;
    }
    if (!problem)
        problem = node_write(node, 0, text, strlen(text)) < 0 ? ENOSPC : 0;
    place_end(&place);
    return problem;
}

static uint64_t octal(const char *at, int length) {
    uint64_t number = 0;
    for (; length-- && *at; at++)
        if (*at >= '0' && *at <= '7')
            number = number * 8 + *at - '0';
    return number;
}

// Takes the files out of Alpine's archive. There, each one has 512 bytes with its name and its size in front of it.
static int64_t unpack(const uint8_t *data, size_t left) {
    enum { MODE = 100, OWNER = 108, GROUP = 116, SIZE = 124, TIME = 136, TYPE = 156, TARGET = 157 };
    int64_t problem = 0;
    for (size_t size; !problem && left >= SECTOR && *data; data += size, left -= size) {
        const char *head = (const char *)data;
        char path[101] = "", target[101] = "";
        struct place place;
        struct node *node = NULL;
        memcpy(path, head, 100);
        memcpy(target, head + TARGET, 100);
        size = octal(head + SIZE, 12);
        if (size > left - SECTOR)
            return EIO;
        const char type = head[TYPE];
        const uint32_t kind = type == '5' ? FOLDER : type == '2' ? LINK : PLAIN_FILE;
        problem = tree_find(tree_root, path, NEEDS_PARENT | TO_THE_LINK, &place);
        if (!problem && !place.node)
            problem = node_make(&place, kind | octal(head + MODE, 8), &node);
        else if (!problem)
            node = place.node, node->users++;
        if (!problem && kind == LINK) {
            node->size = strlen(target);
            node->text = memory_take_small(node->size + 1);
            if (node->text)
                memcpy(node->text, target, node->size);
            problem = node->text ? 0 : ENOMEM;
        }
        if (!problem && kind == PLAIN_FILE && node_write(node, 0, data + SECTOR, size) != (int64_t)size)
            problem = ENOSPC;
        if (!problem) {
            node->owner = octal(head + OWNER, 8);
            node->group = octal(head + GROUP, 8);
            node->written_at = octal(head + TIME, 12) * 1000000000;
            node_drop(node);
        }
        place_end(&place);
        size = (SECTOR + size + SECTOR - 1) / SECTOR * SECTOR;
        size = size < left ? size : left;
    }
    return problem;
}

static const char *make_new(void) {
    static const struct {
        const char *path;
        uint32_t mode, device;
    } devices[] = {
        { "/dev/null", 0666, DEVICE(1, 3) }, { "/dev/zero", 0666, DEVICE(1, 5) }, { "/dev/full", 0666, DEVICE(1, 7) },
        { "/dev/random", 0666, DEVICE(1, 8) }, { "/dev/urandom", 0666, DEVICE(1, 9) }, { "/dev/tty", 0666, TTY },
        { "/dev/console", 0600, TTY }, { "/dev/tty1", 0620, TTY }, { "/dev/shm", 01777, 0 },  // the last one is a folder
    };
    static const char *const links[][2] = {
        { "/dev/fd", "/proc/self/fd" }, { "/dev/stdin", "/proc/self/fd/0" }, { "/dev/stdout", "/proc/self/fd/1" },
        { "/dev/stderr", "/proc/self/fd/2" },
    };
    uint8_t *data;
    size_t size;
    const char *problem = file_of_rygan(HOME "linux.tar", &data, &size);
    if (problem)
        return problem;
    struct node *root = node_new(FOLDER | 0755, 0);
    if (!root || root->number != 1) {
        memory_give_back(data);
        return no_memory;
    }
    root->links = 2;
    root->parent = root;
    tree_root = root;
    int64_t worked = unpack(data, size);
    memory_give_back(data);
    struct place place;
    struct node *node;
    for (size_t i = 0; !worked && i < sizeof devices / sizeof *devices; i++) {
        worked = tree_find(root, devices[i].path, NEEDS_PARENT, &place);
        if (!worked && !place.node && !(worked = node_make(&place, (devices[i].device ? LETTERS : FOLDER) | devices[i].mode, &node))) {
            node->device = devices[i].device;
            node_drop(node);
        }
        place_end(&place);
    }
    for (size_t i = 0; !worked && i < sizeof links / sizeof *links; i++) {
        worked = tree_find(root, links[i][0], NEEDS_PARENT | TO_THE_LINK, &place);
        if (!worked && !place.node && !(worked = node_make(&place, LINK | 0777, &node))) {
            node->size = strlen(links[i][1]);
            node->text = memory_take_small(node->size + 1);
            if (node->text)
                memcpy(node->text, links[i][1], node->size);
            node_drop(node);
        }
        place_end(&place);
    }
    if (!worked)
        worked = add_text("/etc/hostname", "rygan\n", 0644);
    if (!worked)
        worked = add_text("/etc/resolv.conf", "nameserver 127.0.0.1\n", 0644);  // network_tell() knows where that is
    if (!worked)
        worked = add_text("/etc/motd", "This is Linux on RYGAN, with the programs of Alpine Linux. They only see\n"
                          "what's in the folder linux. To list your files, type ls. To close this\n"
                          "window, type exit.\n\n", 0644);
    if (!worked)
        worked = add_text("/etc/profile.d/motd.sh", "cat /etc/motd\n", 0644);
    if (!worked)  // Alpine wants a folder of its own for each program's packages. You are the only one here, so pip may just do it
        worked = add_text("/etc/pip.conf", "[global]\nbreak-system-packages = true\nroot-user-action = ignore\n", 0644);
    if (!worked)  // it comes from Alpine's store the first time that someone needs it
        worked = add_text("/usr/local/bin/ssh", "#!/bin/sh\n"
                          "if [ ! -x /usr/bin/ssh ]; then\n"
                          "    echo Getting ssh from Alpine Linux. That only happens once.\n"
                          "    apk add --quiet openssh-client || exit 255\n"
                          "fi\n"
                          "exec /usr/bin/ssh \"$@\"\n", 0755);
    if (!worked)
        worked = tree_save();
    if (!worked)
        return NULL;
    return worked == ENOSPC ? "The disk is too full for the Linux folder. It needs 16 MB.\n" : "RYGAN couldn't make the Linux folder.\n";
}

static void forget(void) {
    if (tree_root) {
        empty(tree_root);
        node_drop(tree_root);
    }
    for (uint32_t i = 0; i < parts; i++)
        if (use[i])
            memory_give_back(use[i]);
    memset(use, 0, sizeof use);
    tree_root = NULL;
    parts = free_blocks = 0;
    next_number = 1;
    cursor = 2;
    has_changed = 0;
}

const char *tree_start(void) {
    HOLD(starting);
    if (tree_root || files_problem())
        return files_problem();
    const int before = job_stay(1);
    stays = files_stay();
    const char *problem = file_exists(PART "1") ? load_list() : make_new();
    if (problem) {
        forget();
    } else {
        const struct entry *proc = node_entry(tree_root, "proc");
        if (proc && (proc->node->mode & KIND) == FOLDER)
            proc->node->what = PROC_ROOT;
        if (!keeps)
            keeps = job_start(keep, NULL);
    }
    job_stay(before);
    return problem;
}

const char *tree_forget(void) {
    if (processes_in_tree())
        return "Close the Linux window first.\n";
    HOLD(saving);
    const int before = job_stay(1);
    forget();
    job_stay(before);
    return NULL;
}

const char *tree_rest(void) {
    if (tree_root && !processes_in_tree() && tree_save())
        return "RYGAN can't save the folder linux.\n";
    return tree_forget();
}

// Paths.

void place_end(struct place *place) {
    node_drop(place->folder);
    node_drop(place->node);
    place->folder = place->node = NULL;
}

int64_t tree_find(struct node *from, const char *path, int how, struct place *to) {
    static char work[2][PATH_ROOM * 2];  // nobody else gets a turn here
    char *at = work[0];
    int links = 0, number = 0;
    const size_t length = strlen(path);
    memset(to, 0, sizeof *to);
    if (!length)
        return ENOENT;
    if (length >= PATH_ROOM)
        return ENAMETOOLONG;
    memcpy(at, path, length + 1);
    struct node *node = *at == '/' ? tree_root : from;
    node->users++;
    for (;;) {
        while (*at == '/')
            at++;
        if (!*at)  // the path leads to a folder that we're in already
            break;
        size_t size = 0;
        while (at[size] && at[size] != '/')
            size++;
        const char *rest = at + size;
        while (*rest == '/')
            rest++;
        const int is_last = !*rest, has_slash = at[size] == '/';
        int64_t problem = (node->mode & KIND) != FOLDER ? ENOTDIR : size > NAME_MOST ? ENAMETOOLONG : 0;
        if (problem) {
            node_drop(node);
            return problem;
        }
        memset(to->name, 0, sizeof to->name);
        memcpy(to->name, at, size);
        at += size;
        const struct entry *entry = NULL;
        struct node *next = same(to->name, ".") ? node : !same(to->name, "..") ? NULL : node->parent ? node->parent : node;
        if (!next && node->what)
            next = proc_find(node, to->name);  // that's a new one with one user
        else if (next || (entry = node_entry(node, to->name)))
            (next = next ? next : entry->node)->users++;
        if (!next) {
            to->folder = node;
            to->wants_folder = has_slash;
            if (is_last && how & NEEDS_PARENT)
                return 0;
            place_end(to);
            return ENOENT;
        }
        if ((next->mode & KIND) == LINK && (!is_last || has_slash || !(how & TO_THE_LINK))) {
            struct node *behind = next->what ? proc_behind(next) : NULL;  // some of these lead to things without a name
            if (behind) {
                node_drop(next);
                next = behind;
            } else {
                const size_t target = strlen(next->text), left = strlen(at);
                problem = ++links > 40 ? ELOOP : target + left >= sizeof *work ? ENAMETOOLONG : !target ? ENOENT : 0;
                if (!problem) {
                    char *other = work[number ^= 1];
                    memcpy(other, next->text, target);
                    memcpy(other + target, at, left + 1);
                    at = other;
                }
                node_drop(next);
                if (problem || *at == '/') {
                    node_drop(node);
                    node = tree_root;
                }
                if (problem)
                    return problem;
                if (*at == '/')
                    node->users++;
                continue;
            }
        }
        if (is_last) {
            to->folder = node;
            to->node = next;
            to->wants_folder = has_slash;
            if (has_slash && (next->mode & KIND) != FOLDER) {
                place_end(to);
                return ENOTDIR;
            }
            return 0;
        }
        node_drop(node);
        node = next;
    }
    to->node = node;
    to->folder = node->parent ? node->parent : node;
    to->folder->users++;
    memcpy(to->name, ".", 2);
    to->wants_folder = 1;
    return 0;
}

// For files.c: what RYGAN's own apps do with files in the Linux folder. Names come without linux/ here.

#define INSIDE(name) ((name) + sizeof LINUX - 1)

int tree_has(const char *name) {
    return begins(name, LINUX) && !begins(name, PART) && (tree_root || file_exists(PART "1")) && !tree_start();
}

static const char *explain(int64_t problem) {
    return !problem ? NULL : problem == ENOSPC ? "The disk is full. Delete a file first.\n" : problem == ENOENT ? "There is no file with that name in the folder linux.\n"
        : problem == EEXIST ? "There already is a file or a folder with that name.\n" : problem == ENOTDIR ? "One of these folders is a file.\n"
        : problem == EISDIR ? "That's the name of a folder.\n" : problem == ENOTEMPTY ? "That folder isn't empty. Delete what's in it first, or use the Files app.\n"
        : problem == ENOMEM ? "There isn't enough memory for that.\n" : "That didn't work in the folder linux.\n";
}

static int64_t find(const char *name, int how, struct place *place) {
    const char *path = INSIDE(name);
    return tree_find(tree_root, *path ? path : ".", how, place);
}

int tree_file_exists(const char *name) {
    struct place place;
    const int before = job_stay(1), is_there = !find(name, 0, &place) && (place.node->mode & KIND) == PLAIN_FILE;
    place_end(&place);
    job_stay(before);
    return is_there;
}

size_t tree_list(const char *folder, struct item items[FILES]) {
    struct place place;
    size_t count = 0;
    const int before = job_stay(1);
    if (!find(folder, 0, &place))
        for (const struct entry *entry = place.node->first; entry && count < FILES; entry = entry->next) {
            const int kind = entry->node->mode & KIND, is_folder = kind == FOLDER;
            if (strlen(folder) + entry->length + is_folder >= NAME_ROOM || (kind != FOLDER && kind != PLAIN_FILE) || entry->node->what)
                continue;  // shortcut: RYGAN's names are shorter than Linux's, so its apps don't show all files
            struct item *item = &items[count++];
            memset(item, 0, sizeof *item);
            memcpy(item->name, entry->name, entry->length);
            item->name[entry->length] = is_folder ? '/' : 0;
            item->size = entry->node->size;
        }
    place_end(&place);
    job_stay(before);
    return count;
}

const char *tree_load(const char *name, void *to, size_t room, size_t *size) {
    struct place place;
    const int before = job_stay(1);
    const int64_t found = find(name, 0, &place);
    const char *problem = NULL;
    *size = !found && (place.node->mode & KIND) == PLAIN_FILE ? place.node->size : 0;
    if ((*size + SECTOR - 1) / SECTOR * SECTOR > room) {
        problem = "That file is too big.\n";
    } else if (*size && to) {
        problem = node_read(place.node, 0, to, *size) == (int64_t)*size ? NULL : explain(EIO);
        memset((uint8_t *)to + *size, 0, (SECTOR - *size % SECTOR) % SECTOR);
    }
    place_end(&place);
    job_stay(before);
    return problem;
}

const char *tree_put(const char *name, uint64_t kept, const char *text, size_t length, int must_be_new) {
    struct place place;
    struct node *node = NULL;
    const int before = job_stay(1);
    int64_t problem = find(name, NEEDS_PARENT, &place);
    if (!problem && place.node)
        problem = must_be_new ? EEXIST : (place.node->mode & KIND) != PLAIN_FILE ? EISDIR : 0;
    if (!problem && place.node)
        node = place.node, node->users++;
    else if (!problem)
        problem = place.wants_folder ? EISDIR : node_make(&place, PLAIN_FILE | 0644, &node);
    if (!problem && kept < node->size)
        problem = node_size(node, kept);
    if (!problem && node_write(node, node->size, text, length) != (int64_t)length)
        problem = ENOSPC;
    node_drop(node);
    place_end(&place);
    job_stay(before);
    if (!problem)
        problem = tree_save();
    file_changes++;
    return explain(problem);
}

const char *tree_delete(const char *name, int with_contents) {
    struct place place;
    const int before = job_stay(1);
    int64_t problem = find(name, TO_THE_LINK, &place);
    if (!problem && (place.node == tree_root || place.node->what))
        problem = EACCES;
    if (!problem && place.node->first && !with_contents)
        problem = ENOTEMPTY;
    if (!problem)
        empty(place.node);
    if (!problem)
        problem = node_unlink(place.folder, place.name);
    place_end(&place);
    job_stay(before);
    if (!problem)
        problem = tree_save();
    file_changes++;
    return explain(problem);
}

const char *tree_folder(const char *name) {
    struct place place;
    const int before = job_stay(1);
    int64_t problem = find(name, NEEDS_PARENT, &place);
    if (!problem)
        problem = place.node ? EEXIST : node_make(&place, FOLDER | 0755, NULL);
    place_end(&place);
    job_stay(before);
    file_changes++;
    return explain(problem);
}

// Both names are in the Linux folder.
const char *tree_rename(const char *from, const char *to) {
    struct place old, new = { 0 };
    const int before = job_stay(1);
    int64_t problem = find(from, TO_THE_LINK, &old);
    if (!problem)
        problem = find(to, NEEDS_PARENT | TO_THE_LINK, &new);
    for (const struct node *node = new.folder; !problem && node && node != tree_root; node = node->parent)
        if (node == old.node)
            problem = EINVAL;
    if (!problem && new.node)
        problem = EEXIST;
    if (!problem)
        problem = node_link(new.folder, new.name, old.node);
    if (!problem) {
        node_unlink(old.folder, old.name);
        if ((old.node->mode & KIND) == FOLDER)
            old.node->parent = new.folder;
    }
    place_end(&old);
    place_end(&new);
    job_stay(before);
    file_changes++;
    return explain(problem);
}
