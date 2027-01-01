// What comes for the browser and isn't a page goes into the folder downloads. A website can suggest a name for it, but nothing more.
#include "kernel.h"

#define FOLDER "downloads/"
#define NUMBER 3                 // so many letters for it, like -99
#define ENDING 12                // the longest one that a name keeps if it's too long, like .html

int download_is(const char *header) {
    static const char *const shown[] = { "text/", "image/", "application/xhtml", "application/xml", "application/json", "application/javascript",
                                         "application/x-javascript", "application/rss", "application/atom", "application/ld+json" };
    const char *type = line_in(header, "content-type:"), *way = line_in(header, "content-disposition:");
    if (way && starts(way, "attachment"))
        return 1;
    for (size_t i = 0; type && i < sizeof shown / sizeof *shown; i++)
        if (starts(type, shown[i]))
            return 0;
    return type && *type >= ' ';
}

// Finds a value like filename="my file.txt" in a line of the header. Returns what's behind the =, or NULL.
static const char *value_in(const char *line, const char *name) {
    int is_quoted = 0;
    for (; line && (uint8_t)*line >= ' '; line++) {
        is_quoted ^= *line == '"';
        if (*line != ';' || is_quoted)
            continue;
        while (line[1] == ' ')
            line++;
        if (starts(line + 1, name))
            return line + 1 + strlen(name);
    }
    return NULL;
}

static int digit_of(char c) {
    c = small(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int byte_in(const char *from) {
    const int high = *from == '%' ? digit_of(from[1]) : -1, low = high < 0 ? -1 : digit_of(from[2]);
    return low < 0 ? 0 : high * 16 + low;
}

// Copies a name up to one of these characters, where %20 stands for a space. A name can't lead to another folder, and the terminal takes
// a space for the end of a name, so both turn into a -. One that's too long loses something in the middle.
static void read_name(char name[NAME_ROOM], const char *from, const char *ends) {
    char all[1000];
    size_t length = 0, ending = 0;
    for (; from && (uint8_t)*from >= ' ' && length < sizeof all; from++) {
        const char *end = ends;
        while (*end && *end != *from)
            end++;
        if (*end)
            break;
        const int code = byte_in(from);
        const char c = code ? code : *from;
        from += code ? 2 : 0;
        if (length || (c != '.' && c != ' '))
            all[length++] = (uint8_t)c <= ' ' || c == 127 || c == '/' || c == '\\' || c == '"' ? '-' : c;
    }
    while (ending < length && ending < ENDING && all[length - ending - 1] != '.')
        ending++;
    ending = ending < length && ending < ENDING && all[length - ending - 1] == '.' ? ending + 1 : 0;
    size_t kept = length - ending;
    if (kept > NAME_ROOM - sizeof FOLDER - NUMBER - ending)
        for (kept = NAME_ROOM - sizeof FOLDER - NUMBER - ending; kept && ((uint8_t)all[kept] & 0xc0) == 0x80; kept--)
            ;                    // not in the middle of a letter
    memcpy(name, FOLDER, sizeof FOLDER - 1);
    name += sizeof FOLDER - 1;
    memcpy(name, all, kept);
    memcpy(name + kept, all + length - ending, ending);
    name[kept + ending] = 0;
}

void download_name(char name[NAME_ROOM], const char *header, const char *address, const char *wish) {
    const char *way = line_in(header, "content-disposition:"), *found = value_in(way, "filename*="), *path = path_in(address);
    if (found) {                 // like UTF-8''my%20file.txt
        for (int marks = 0; marks < 2 && (uint8_t)*found >= ' '; found++)
            marks += *found == '\'';
        read_name(name, found, "; \"");
    } else if ((found = value_in(way, "filename="))) {
        read_name(name, found + (*found == '"'), *found == '"' ? "\"" : ";");
    } else if (*wish) {
        read_name(name, wish, "");
    } else {
        for (const char *at = found = path; *at && *at != '?'; at++)
            found = *at == '/' ? at + 1 : found;
        read_name(name, found, "?#");
    }
    if (!name[sizeof FOLDER - 1])
        read_name(name, "download", "");
}

const char *download_save(char name[NAME_ROOM], const void *data, size_t size) {
    static char lock;            // or two with the same name could find the same free one
    HOLD(lock);
    const size_t length = strlen(name);
    size_t ending = length;
    while (ending >= sizeof FOLDER && name[ending] != '.')
        ending--;
    ending = ending < sizeof FOLDER ? length : ending;
    char end[NAME_ROOM];
    memcpy(end, name + ending, length - ending + 1);
    for (int number = 2; file_exists(name); number++) {  // like page-2.html
        char text[NUMBER + 1] = { 0 }, *start = digits(text + NUMBER, number, 10);
        if (number > 99)
            return "There are too many files with that name already.\n";
        *--start = '-';
        memcpy(name + ending, start, strlen(start));
        memcpy(name + ending + strlen(start), end, strlen(end) + 1);
    }
    return file_save(name, data, size);
}
