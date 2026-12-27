// Web addresses, for RYGAN's downloads and for its browser.
#pragma once
#include <stddef.h>

size_t strlen(const char *text);

#define ADDRESS_ROOM 4096  // for one, with a 0 at the end. Some that websites send you on to are very long

// Whether the text starts like this. Capitals don't matter, but `start` mustn't have any.
static inline int starts(const char *text, const char *start) {
    for (; *start; text++, start++)
        if ((*text >= 'A' && *text <= 'Z' ? *text + 32 : *text) != *start)
            return 0;
    return 1;
}

// Returns how long the http:// or https:// at the start is.
static inline size_t scheme_of(const char *url) {
    return starts(url, "http://") ? 7 : starts(url, "https://") ? 8 : 0;
}

// Returns where the path starts in an address like http://192.168.1.10:8000/snake
static inline const char *path_in(const char *url) {
    url += scheme_of(url);
    while (*url && *url != '/' && *url != '?')
        url++;
    return url;
}

// Changes the address of a page to the one that a link on it leads to. Links may leave out the part that stays the same.
// Returns 0 if that isn't a web address, like for a mail address, or if it's too long.
static inline int follow_link(char url[ADDRESS_ROOM], const char *link) {
    while (*link && (unsigned char)*link <= ' ')
        link++;
    size_t length = strlen(link), kept = path_in(url) - url, word = 0;
    while (length && (unsigned char)link[length - 1] <= ' ')
        length--;
    while (word < length && link[word] != ':' && link[word] != '/' && link[word] != '?' && link[word] != '#')
        word++;
    if (scheme_of(link)) {
        kept = 0;
    } else if (word < length && link[word] == ':') {
        return 0;
    } else if (starts(link, "//")) {
        kept = scheme_of(url);
        link += 2;
        length -= 2;
    } else if (!length || *link == '#') {
        kept = strlen(url);
    } else if (*link == '?') {
        while (url[kept] && url[kept] != '?')
            kept++;
    } else if (*link != '/') {
        for (size_t i = kept; url[i] && url[i] != '?'; i++)
            if (url[i] == '/')
                kept = i;
        url[kept++] = '/';
    }
    for (size_t i = 0; i < length && link[i] != '#'; i++) {
        unsigned char c = link[i];
        if (kept + 4 > ADDRESS_ROOM)
            return 0;
        if (c > ' ' && c < 127 && c != '"' && c != '<' && c != '>') {
            url[kept++] = c;
        } else {  // these only work as numbers
            url[kept++] = '%';
            url[kept++] = "0123456789ABCDEF"[c >> 4];
            url[kept++] = "0123456789ABCDEF"[c & 15];
        }
    }
    url[kept] = 0;

    // Take out the parts that lead back to where they came from: "/." and "/name/..".
    char *path = (char *)path_in(url), *to = path;
    const char *from = path;
    while (*from == '/') {
        size_t size = 1;
        while (from[size] && from[size] != '/' && from[size] != '?')
            size++;
        int dots = size == 2 && from[1] == '.' ? 1 : size == 3 && from[1] == '.' && from[2] == '.' ? 2 : 0;
        if (dots == 2)
            while (to > path && *--to != '/')
                ;
        if (!dots)
            for (size_t i = 0; i < size; i++)
                *to++ = from[i];
        from += size;
        if (dots && *from != '/')
            *to++ = '/';
    }
    while (*from)
        *to++ = *from++;
    *to = 0;
    return 1;
}
