// What websites keep in the browser by themselves, like your settings there. Each one has a file of its own. If you delete it,
// RYGAN forgets that.
#include "kernel.h"

#define KEPT       SETTINGS "websites/"
#define MOST_SITES 500           // so that a page can't fill the disk, or the list of files
#define MOST_BYTES (32 << 20)

// The name of the file goes by the name of the website, like settings/websites/example.com or settings/websites/http+192.168.1.10+8006.
// Returns 0 if it can't have one.
static int name_for(char name[NAME_ROOM], const char *address) {
    const char *from = address + scheme_of(address), *end = path_in(address);
    const int is_secure = starts(address, "https://");
    size_t length = 0;
    for (const char *part = is_secure ? KEPT : KEPT "http+"; *part; part++)
        name[length++] = *part;
    const size_t start = length;
    for (; from < end && length < NAME_ROOM - 1; from++) {
        const char c = small(*from);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == ':'))
            return 0;
        name[length++] = c == ':' ? '+' : c;
    }
    name[length] = 0;
    return scheme_of(address) && length > start && from == end;
}

static size_t size_of(const char *name) {
    size_t size;
    file_load(name, NULL, 0, &size);
    return size;
}

// Others have to go if there are too many.
// shortcut: these are the first ones in the list and not the oldest ones, remember when each one was used if that bothers someone
static void make_room(const char *own, size_t length) {
    char name[NAME_ROOM];
    size_t all = length, count = 1;
    const size_t disk = (size_t)disk_sectors * SECTOR / 4, most = disk < MOST_BYTES ? disk : MOST_BYTES;
    for (size_t place = 0; files_next(&place, name);)
        if (begins(name, KEPT) && !same(name, own))
            all += size_of(name), count++;
    for (size_t place = 0; (all > most || count > MOST_SITES) && files_next(&place, name);)
        if (begins(name, KEPT) && !same(name, own)) {
            all -= size_of(name), count--;
            file_delete(name, 0);
        }
}

size_t website_kept(const char *address, char *to, size_t room) {
    char name[NAME_ROOM];
    const size_t size = name_for(name, address) ? size_of(name) : 0;
    char *text = size && size <= room ? memory_take((size + SECTOR - 1) / SECTOR * SECTOR) : NULL;
    size_t loaded = 0;
    if (text && !file_load(name, text, (size + SECTOR - 1) / SECTOR * SECTOR, &loaded))
        memcpy(to, text, loaded < room ? loaded : room);
    if (text)
        memory_give_back(text);
    return size;
}

void website_keep(const char *address, const char *text, size_t length) {
    char name[NAME_ROOM];
    if (!name_for(name, address))
        return;
    if (!length && file_exists(name))
        file_delete(name, 0);
    if (!length)
        return;
    make_room(name, length);
    file_save(name, text, length);
}
