// Reads the language of web pages, HTML: tags like <a href="/page">, their attributes like href, and letters.
#include "browser.h"
#include <ctype.h>

// Whether the list has this name. There is a space before and after each one.
int is_in(const char *list, const char *name, size_t length) {
    for (; *list; list++) {
        size_t i = 0;
        while (*list == ' ' && i < length && list[1 + i] == tolower((unsigned char)name[i]))
            i++;
        if (length && i == length && list[1 + i] == ' ')
            return 1;
    }
    return 0;
}

int tag_is(const struct tag *tag, const char *list) {
    return is_in(list, tag->name, tag->length);
}

const char *tag_read(const char *at, struct tag *tag) {
    tag->closes = at[1] == '/';
    tag->name = at + 1 + tag->closes;
    tag->length = 0;
    if (starts(at, "<!--")) {
        const char *end = strstr(at + 4, "-->");
        return end ? end + 3 : at + strlen(at);
    }
    if (!isalpha((unsigned char)*tag->name) && *tag->name != '!' && *tag->name != '?')
        return NULL;
    while (isalnum((unsigned char)tag->name[tag->length]) || tag->name[tag->length] == '-' || tag->name[tag->length] == ':')
        tag->length++;
    char quote = 0;  // a > between quotes doesn't end the tag
    for (at = tag->name + tag->length; *at && (quote || *at != '>'); at++) {
        if (quote)
            quote = *at == quote ? 0 : quote;
        else if ((*at == '"' || *at == '\'') && at[-1] == '=')
            quote = *at;
    }
    tag->end = at;
    return at + !!*at;
}

const char *tag_find(const struct tag *tag, const char *name, size_t *length) {
    for (const char *at = tag->name + tag->length; at < tag->end;) {
        while (at < tag->end && (isspace((unsigned char)*at) || *at == '/'))
            at++;
        const char *start = at;
        while (at < tag->end && !isspace((unsigned char)*at) && *at != '=')
            at++;
        size_t size = at - start;
        while (at < tag->end && isspace((unsigned char)*at))
            at++;
        const char *value = at;
        *length = 0;
        if (at < tag->end && *at == '=') {
            for (at++; at < tag->end && isspace((unsigned char)*at);)
                at++;
            char quote = at < tag->end && (*at == '"' || *at == '\'') ? *at++ : 0;
            for (value = at; at < tag->end && (quote ? *at != quote : !isspace((unsigned char)*at));)
                at++;
            *length = at - value;
            at += at < tag->end && quote;
        }
        if (size == strlen(name) && starts(start, name))
            return value;
    }
    return NULL;
}

int tag_says(const struct tag *tag, const char *name, const char *text) {
    size_t length, size = strlen(text);
    const char *value = tag_find(tag, name, &length);
    for (; value && length >= size; value++, length--)
        if (starts(value, text))
            return 1;
    return 0;
}

int tag_number(const struct tag *tag, const char *name, int usual, int most) {
    size_t length, i = 0;
    const char *value = tag_find(tag, name, &length);
    int number = 0;
    for (; value && i < length && isdigit((unsigned char)value[i]); i++) {
        number = number * 10 + value[i] - '0';
        number = number < most ? number : most;
    }
    return !i || (i < length && value[i] == '%') ? usual : number;
}

// Reads a number like the one in &#233; or &#xe9; which is a character's place in Unicode.
static const char *read_number(const char *at, uint32_t *character) {
    int base = (*at | 32) == 'x' ? 16 : 10;
    at += base == 16;
    const char *start = at;
    for (*character = 0; base == 16 ? isxdigit((unsigned char)*at) : isdigit((unsigned char)*at); at++) {
        if (at - start == 8)
            return NULL;
        *character = *character * base + (isdigit((unsigned char)*at) ? *at - '0' : (*at | 32) - 'a' + 10);
    }
    return at > start ? at + (*at == ';') : NULL;
}

// Some characters are written as a name or a number, like &lt; for a "<". Returns where that ends, or NULL if it isn't one.
static const char *read_code(const char *at, uint32_t *character) {
    static const char latin[] =  // from 160 on
        "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr deg plusmn sup2 sup3 acute micro "
        "para middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil "
        "Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde Ouml times Oslash Ugrave "
        "Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc atilde auml aring aelig ccedil egrave eacute ecirc euml "
        "igrave iacute icirc iuml eth ntilde ograve oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute "
        "thorn yuml ";
    static const struct { const char *name; uint16_t character; } others[] = {
        { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "ndash", 0x2013 },
        { "mdash", 0x2014 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "sbquo", 0x201a }, { "ldquo", 0x201c },
        { "rdquo", 0x201d }, { "bdquo", 0x201e }, { "dagger", 0x2020 }, { "bull", 0x2022 }, { "hellip", 0x2026 },
        { "prime", 0x2032 }, { "euro", 0x20ac }, { "trade", 0x2122 }, { "larr", 0x2190 }, { "uarr", 0x2191 },
        { "rarr", 0x2192 }, { "darr", 0x2193 }, { "minus", 0x2212 }, { "ne", 0x2260 }, { "le", 0x2264 }, { "ge", 0x2265 },
        { "ensp", ' ' }, { "emsp", ' ' }, { "thinsp", ' ' }, { "zwnj", 0x200c }, { "zwj", 0x200d },
    };
    const char *name = ++at;
    if (*at == '#')
        return read_number(at + 1, character);
    while (isalnum((unsigned char)*at) && at - name < 10)
        at++;
    size_t length = at - name;
    if (*at++ != ';')
        return NULL;
    for (size_t i = 0; i < sizeof others / sizeof *others; i++)
        if (strlen(others[i].name) == length && !memcmp(others[i].name, name, length)) {
            *character = others[i].character;
            return at;
        }
    *character = 160;
    for (const char *start = latin; *start; ++*character, start = strchr(start, ' ') + 1)
        if (!strncmp(start, name, length) && start[length] == ' ')
            return at;
    return NULL;
}

// Most pages are in UTF-8, where a character has up to 4 bytes. What isn't must be an old page, with one byte for each.
const char *read_character(const char *from, uint32_t *character, int has_codes) {
    static const uint16_t windows[32] = {  // what Windows had from 128 on. The others are the same as in Unicode
        0x20ac, 0, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17d, 0,
        0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0, 0x17e, 0x178,
    };
    const char *next = *from == '&' && has_codes ? read_code(from, character) : NULL;
    if (next)
        return next;
    const uint8_t *at = (const uint8_t *)from;
    int more = *at >= 0xf0 ? 3 : *at >= 0xe0 ? 2 : *at >= 0xc0 ? 1 : 0;
    if (*at < 0x80) {
        *character = *at;
        return from + 1;
    }
    *character = *at & (0x3f >> more);
    for (int i = 1; more && i <= more; i++) {
        if ((at[i] & 0xc0) != 0x80)
            more = 0;
        *character = *character << 6 | (at[i] & 0x3f);
    }
    if (!more)
        *character = *at < 0xa0 ? windows[*at - 0x80] : *at;
    return from + 1 + more;
}

void read_text(char *to, size_t room, const char *from, size_t length) {
    size_t size = 0;
    for (const char *end = from + length; from < end && size + 5 < room;) {
        uint32_t c = 0;
        const char *next = *from == '&' ? read_code(from, &c) : NULL;
        if (!next) {
            to[size++] = *from++;
            continue;
        }
        from = next;
        if (c < 0x80) {
            to[size++] = c ? c : ' ';
            continue;
        }
        const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        to[size++] = (0xff00 >> (more + 1) & 0xff) | (c >> 6 * more & 0x1f);  // the first byte says how many there are
        for (int i = more - 1; i >= 0; i--)
            to[size++] = 0x80 | (c >> 6 * i & 0x3f);
    }
    to[size] = 0;
}

// This leaves out accents, and makes all dashes and dots the same.
char plain(uint32_t c) {
    static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";  // from À on
    if (c && c < 127)
        return c;
    if (c >= 0xc0 && c < 0x100)
        return latin[c - 0xc0];
    if (c == 0x2018 || c == 0x2019)
        return '\'';
    if (c == 0x201c || c == 0x201d)
        return '"';
    return c == 0xa0 ? ' ' : (c && c < 0xc0) || c >> 12 == 2 ? '-' : '?';
}
