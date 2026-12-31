// What websites want RYGAN's browser to remember, mostly who you are. The browser only gets to see what the scripts of a page may
// see, because a web page can have anything in it. Each cookie is a line with tabs in it:
//     .example.com  SH  1798761600  /shop  name=value
// The dot means that it's for names like www.example.com, too. The letters say what's special, see below, or - if nothing is.
// The number is until when it counts, in seconds since 1970, or 0 if that's when the last window of the browser gets closed.
// All others are in a file, too. If you delete that, RYGAN forgets everything.
#include "kernel.h"

#define COOKIES   SETTINGS "cookies"
#define MOST      (256 << 10)    // bytes for all of them
#define MOST_SITE (16 << 10)     // for those of one website, because they're sent along with everything that it's asked for
#define MOST_ONE  4096           // for a name with its value
#define MOST_PATH 1024
#define MOST_HOST 255
#define MOST_TIME (400 * 86400)  // seconds

enum { SECURE = 'S', HIDDEN = 'H', STRICT = 'T', FOR_OTHERS = 'N' };  // only with https; not for scripts; only on the website
                                 // itself; even if another website sends a form there
enum { HOST, LETTERS, UNTIL, PATH, PAIR, PARTS };
struct part { const char *text; size_t length; };

static char jar[MOST + SECTOR];  // with a 0 at its end. Those for a longer path come first, because websites count on that
static size_t size;
static int has_file, has_news;   // has_news: the file isn't up to date
static char lock;

static int is_digit(char c) { return c >= '0' && c <= '9'; }

static int is_same(struct part a, struct part b) {  // capitals matter
    return a.length == b.length && !memcmp(a.text, b.text, a.length);
}

static int is_like(struct part a, struct part b) {  // here they don't
    size_t i = 0;
    while (i < a.length && i < b.length && small(a.text[i]) == small(b.text[i]))
        i++;
    return i == a.length && i == b.length;
}

static int is_text(struct part a, const char *text) {
    return is_like(a, (struct part){ text, strlen(text) });
}

// Splits a line. Returns where the next one starts, or NULL if this isn't a cookie.
static const char *split(const char *line, struct part parts[PARTS]) {
    for (int i = 0; i < PARTS; i++) {
        parts[i].text = line;
        while ((uint8_t)*line >= ' ')
            line++;
        parts[i].length = line - parts[i].text;
        if (*line++ != (i < PARTS - 1 ? '\t' : '\n') || !parts[i].length)
            return NULL;
    }
    return line;
}

static int has(const struct part parts[PARTS], char letter) {
    size_t i = 0;
    while (i < parts[LETTERS].length && parts[LETTERS].text[i] != letter)
        i++;
    return i < parts[LETTERS].length;
}

static char *put(char *to, struct part from, char after) {
    memcpy(to, from.text, from.length);
    to[from.length] = after;
    return to + from.length + 1;
}

static uint64_t read_number(struct part from) {
    uint64_t number = 0;
    for (size_t i = 0; i < from.length && is_digit(from.text[i]) && number < 1ull << 40; i++)
        number = number * 10 + from.text[i] - '0';
    return number;
}

static struct part name_in(struct part pair) {
    size_t length = 0;
    while (length < pair.length && pair.text[length] != '=')
        length++;
    return (struct part){ pair.text, length };
}

// Which website is which.

static struct part host_of(const char *address) {
    struct part host = { address + scheme_of(address), 0 };
    while (host.text + host.length < path_in(address) && host.text[host.length] != ':')
        host.length++;
    host.length -= host.length && host.text[host.length - 1] == '.';  // it's the same with or without
    return host;
}

static int is_number(struct part host) {  // like 192.168.1.10
    size_t i = 0;
    while (i < host.length && (is_digit(host.text[i]) || host.text[i] == '.'))
        i++;
    return i == host.length;
}

static int is_inside(struct part host, struct part name) {  // like www.example.com in example.com
    const size_t more = host.length - name.length;
    return host.length > name.length && host.text[more - 1] == '.' && is_like((struct part){ host.text + more, name.length }, name);
}

// Whether many websites share this end of their names, like co.uk or github.io.
// shortcut: only the usual ones, take the list with thousands of them that other browsers have if one ever matters
static int is_shared(struct part name) {
    static const char *const first[] = { "ac", "co", "com", "edu", "go", "gob", "gouv", "gov", "mil", "ne", "net", "nom", "or", "org" };
    static const char *const whole[] = { "github.io", "gitlab.io", "pages.dev", "workers.dev", "herokuapp.com", "netlify.app",
        "vercel.app", "web.app", "firebaseapp.com", "blogspot.com", "azurewebsites.net", "cloudfront.net", "onrender.com", "duckdns.org" };
    for (size_t i = 0; i < sizeof whole / sizeof *whole; i++)
        if (is_text(name, whole[i]))
            return 1;
    for (size_t i = 0; i < sizeof first / sizeof *first && name.length > 3 && name.text[name.length - 3] == '.'; i++)
        if (is_text((struct part){ name.text, name.length - 3 }, first[i]))
            return 1;
    return 0;
}

// The end of a name that belongs to one website, like example.co.uk in www.example.co.uk.
static struct part site_of(struct part host) {
    int count = 0, wanted = 2;
    for (size_t i = host.length; i-- && !is_number(host);) {
        const struct part end = { host.text + i + 1, host.length - i - 1 };
        if (host.text[i] != '.')
            continue;
        if (++count == 2 && is_shared(end))
            wanted = 3;
        if (count == wanted)
            return end;
    }
    return host;
}

static struct part without_dot(struct part host) {
    return *host.text == '.' ? (struct part){ host.text + 1, host.length - 1 } : host;
}

static int belongs(const struct part parts[PARTS], struct part host) {
    return is_like(without_dot(parts[HOST]), host) || (*parts[HOST].text == '.' && is_inside(host, without_dot(parts[HOST])));
}

static int covers(struct part path, const char *of) {
    size_t i = 0;
    of = *of == '/' ? of : "/";
    while (i < path.length && of[i] == path.text[i])
        i++;
    return i == path.length && (path.text[i - 1] == '/' || !of[i] || of[i] == '/' || of[i] == '?');
}

// Whether another website wants this, and not the website itself or you.
static int is_strange(const char *address, const struct wanted *wanted) {
    return *wanted->from && !is_like(site_of(host_of(wanted->from)), site_of(host_of(address)));
}

// Sending them.

// Reads the file the first time, and forgets everything once it's gone.
static void look_at_file(void) {
    static int is_known;
    struct part parts[PARTS];
    if (has_file && !file_exists(COOKIES))
        size = *jar = has_file = has_news = 0;
    if (is_known)
        return;
    is_known = 1;
    has_file = file_exists(COOKIES);
    if (file_load(COOKIES, jar, MOST, &size))
        size = 0;
    jar[size] = 0;
    for (const char *line = jar, *next; *line; line = next)
        if (!(next = split(line, parts))) {  // someone changed it, and the rest makes no sense
            size = line - jar;
            jar[size] = 0;
            break;
        }
}

// Puts those for this address one after the other. Returns where they end.
static char *list(char *to, size_t room, const char *address, int is_strange, int sends_form, int for_script) {
    const uint64_t now = clock_now();
    const int is_secure = starts(address, "https://");
    struct part parts[PARTS];
    char *end = to;
    look_at_file();
    for (const char *line = jar, *next; *line; line = next) {
        next = split(line, parts);
        const uint64_t until = read_number(parts[UNTIL]);
        if (!belongs(parts, host_of(address)) || !covers(parts[PATH], path_in(address)) || (until && until <= now)
            || (has(parts, SECURE) && !is_secure) || (is_strange && (has(parts, STRICT) || (sends_form && !has(parts, FOR_OTHERS))))
            || (for_script && has(parts, HIDDEN)) || end - to + parts[PAIR].length + 3 > room)
            continue;
        end = end == to ? end : put(end, (struct part){ ";", 1 }, ' ');
        end = put(end, parts[PAIR], 0) - 1;
    }
    return end;
}

char *cookies_send(char *to, const char *address, const struct wanted *wanted, int sends_form) {
    const int strange = is_strange(address, wanted);
    HOLD(lock);
    char *start = put(to, (struct part){ "Cookie:", 7 }, ' ');
    char *end = strange && !wanted->is_page ? start : list(start, MOST_SITE, address, strange, sends_form, 0);
    return end == start ? to : put(end, (struct part){ "\r", 1 }, '\n');
}

size_t cookies_show(char *to, size_t room, const char *address) {
    HOLD(lock);
    return list(to, room, address, 0, 0, 1) - to;
}

// Taking new ones.

// There are many ways to write a date, like "Wed, 21 Oct 2026 07:28:00 GMT" or "Wednesday, 21-Oct-26 7:28:0". The day always
// comes before the year. Returns 0 if it makes no sense.
static uint64_t read_date(struct part from) {
    static const char months[] = "janfebmaraprmayjunjulaugsepoctnovdec";
    int day = 0, month = 0, year = -1, time = -1;
    for (size_t i = 0, end; i < from.length; i = end + 1) {
        int numbers[3] = { 0 }, count = 0;
        for (end = i; end < from.length; end++) {
            const char c = from.text[end];
            if (c == ':')
                count++;
            else if (is_digit(c) && count < 3 && numbers[count] < 1000)
                numbers[count] = numbers[count] * 10 + c - '0';
            else if (!is_digit(c) && !((c | 32) >= 'a' && (c | 32) <= 'z'))
                break;
        }
        const int number = numbers[0], is_number = !count && end > i && is_digit(from.text[i]);
        if (count == 2 && time < 0)
            time = number * 3600 + numbers[1] * 60 + numbers[2];
        else if (is_number && !day)
            day = number;
        else if (is_number && year < 0)  // there may be more numbers after it, like +0000
            year = number > 99 ? number : number + (number < 70 ? 2000 : 1900);
        for (int m = 0; m < 12 && end > i + 2 && !month; m++)
            if (is_like((struct part){ from.text + i, 3 }, (struct part){ months + 3 * m, 3 }))
                month = m + 1;
    }
    if (!day || day > 31 || !month || year < 1601 || time < 0)
        return 0;
    const uint64_t date = year < 1970 ? 0 : clock_of(year, month, day) + time;
    return date ? date : 1;  // the very start of 1970 is the usual way to delete a cookie
}

static int is_blank(char c) { return c == ' ' || c == '\t'; }

static struct part trim(struct part a) {
    while (a.length && is_blank(*a.text))
        a.text++, a.length--;
    while (a.length && is_blank(a.text[a.length - 1]))
        a.length--;
    return a;
}

// Reads up to the next ; or the end of the line, without the blanks around it.
static struct part next_piece(const char **at) {
    struct part piece = { *at, 0 };
    while (**at && **at != '\r' && **at != '\n' && **at != ';')
        ++*at;
    piece.length = *at - piece.text;
    return trim(piece);
}

static struct part value_in(struct part pair) {
    const size_t start = name_in(pair).length + 1;
    return start < pair.length ? trim((struct part){ pair.text + start, pair.length - start }) : (struct part){ "", 0 };
}

static int is_clean(struct part a) {  // others would break the list
    size_t i = 0;
    while (i < a.length && (uint8_t)a.text[i] >= ' ')
        i++;
    return i == a.length;
}

struct cookie { struct part domain, path, pair, name, value; uint64_t until; int is_secure, is_hidden, is_strict, is_for_others; };

// Reads something like "name=value; Domain=example.com; Path=/; Max-Age=3600; Secure; HttpOnly; SameSite=Lax".
static struct cookie read_cookie(const char *at) {
    struct cookie c = { .pair = next_piece(&at) };
    const uint64_t now = clock_now();
    c.name = trim(name_in(c.pair)), c.value = value_in(c.pair);
    int has_age = 0;
    while (*at == ';') {
        at++;
        const struct part piece = next_piece(&at), name = trim(name_in(piece)), value = value_in(piece);
        if (is_text(name, "domain"))
            c.domain = value.length ? without_dot(value) : value;
        else if (is_text(name, "path"))
            c.path = value;
        else if (is_text(name, "max-age") && value.length && (*value.text == '-' || is_digit(*value.text)))
            c.until = now + read_number(value), has_age = 1;
        else if (is_text(name, "expires") && !has_age)
            c.until = read_date(value);
        else if (is_text(name, "samesite"))
            c.is_strict = is_text(value, "strict"), c.is_for_others = is_text(value, "none");
        c.is_secure |= is_text(name, "secure");
        c.is_hidden |= is_text(name, "httponly");
    }
    c.until = c.until < now + MOST_TIME ? c.until : now + MOST_TIME;
    return c;
}

static void take_out(const char *line, const char *next, const struct part parts[PARTS]) {
    has_news |= *parts[UNTIL].text != '0';
    memmove(jar + (line - jar), next, jar + size + 1 - next);
    size -= next - line;
}

// The first ones go away if there are too many.
static void make_room(struct part site, size_t length) {
    struct part parts[PARTS];
    size_t used = length;
    for (const char *line = jar, *next; *line; line = next) {
        next = split(line, parts);
        used += is_like(site_of(without_dot(parts[HOST])), site) ? next - line : 0;
    }
    for (const char *line = jar; *line && (used > MOST_SITE || size + length > MOST);) {
        const char *next = split(line, parts);
        const int is_ours = is_like(site_of(without_dot(parts[HOST])), site);
        if (is_ours || size + length > MOST) {
            used -= is_ours ? next - line : 0;
            take_out(line, next, parts);
        } else {
            line = next;
        }
    }
}

static struct part folder_of(const char *address) {
    struct part path = { path_in(address), 0 };
    for (size_t i = 1; *path.text == '/' && path.text[i] && path.text[i] != '?'; i++)
        path.length = path.text[i] == '/' ? i : path.length;
    return path.length ? path : (struct part){ "/", 1 };
}

// Whether this makes sense. Nobody can have a cookie for another website, or one that looks safer than it is.
static int is_allowed(const struct cookie *c, struct part host, int is_secure) {
    const struct part name = c->name;
    return name.length && name_in(c->pair).length < c->pair.length && c->pair.length <= MOST_ONE && c->path.length <= MOST_PATH
        && host.length && host.length <= MOST_HOST && is_clean(c->pair) && is_clean(c->path) && (is_secure || !c->is_secure)
        && (c->is_secure || (!c->is_for_others && !starts(name.text, "__secure-") && !starts(name.text, "__host-")))
        && (!starts(name.text, "__host-") || (!c->domain.length && c->path.length == 1))
        && (!c->domain.length || is_like(c->domain, host) || (is_inside(host, c->domain) && c->domain.length >= site_of(host).length));
}

static void take(const char *text, const char *address, int by_script) {
    static char made[MOST_HOST + MOST_PATH + MOST_ONE + 100];
    struct cookie c = read_cookie(text);
    c.path = c.path.length && *c.path.text == '/' ? c.path : folder_of(address);
    const struct part host = host_of(address);
    const int is_secure = starts(address, "https://"), is_wide = c.domain.length && !is_number(host) && !is_shared(c.domain);
    if (!is_allowed(&c, host, is_secure) || (by_script && c.is_hidden))
        return;

    // The new one takes the place of an old one.
    struct part parts[PARTS];
    const char *old = NULL, *after = NULL;
    for (const char *line = jar, *next; *line; line = next) {
        next = split(line, parts);
        if (!is_same(name_in(parts[PAIR]), c.name) || !belongs(parts, host))
            continue;
        if (has(parts, SECURE) && !is_secure)
            return;
        if (is_same(parts[PATH], c.path) && is_like(without_dot(parts[HOST]), is_wide ? c.domain : host) && (*parts[HOST].text == '.') == is_wide)
            old = line, after = next;
    }
    if (old) {
        split(old, parts);
        if (by_script && has(parts, HIDDEN))
            return;
        take_out(old, after, parts);
    }
    if (c.until && c.until <= clock_now())  // it was only there to delete the old one
        return;

    char *end = made, number[21] = { 0 };
    if (is_wide)
        *end++ = '.';
    end = put(end, is_wide ? c.domain : host, '\t');
    for (char *i = made; i < end; i++)
        *i = small(*i);
    const char letters[] = { c.is_secure ? SECURE : '-', c.is_hidden ? HIDDEN : '-', c.is_strict ? STRICT : c.is_for_others ? FOR_OTHERS : '-' };
    end = put(end, (struct part){ letters, sizeof letters }, '\t');
    const char *until = digits(number + 20, c.until, 10);
    end = put(end, (struct part){ until, strlen(until) }, '\t');
    end = put(put(put(end, c.path, '\t'), c.name, '='), c.value, '\n');
    make_room(site_of(host), end - made);
    const char *place = jar;
    for (const char *next; *place && (next = split(place, parts)) && parts[PATH].length >= c.path.length;)
        place = next;
    memmove(jar + (place - jar) + (end - made), place, jar + size + 1 - place);
    memcpy(jar + (place - jar), made, end - made);
    size += end - made;
    has_news |= c.until != 0;
}

void cookies_take(const char *answer, const char *address, const struct wanted *wanted) {
    if (!wanted->is_page && is_strange(address, wanted))
        return;
    HOLD(lock);
    look_at_file();
    for (const char *line = answer; *line && *line != '\r' && *line != '\n';) {  // the header ends with an empty line
        if (starts(line, "set-cookie:"))
            take(line + sizeof "set-cookie:" - 1, address, 0);
        while (*line && *line != '\n')
            line++;
        line += *line == '\n';
    }
}

void cookies_set(const char *text, const char *address) {
    HOLD(lock);
    look_at_file();
    take(text, address, 1);
}

// Takes out what doesn't count any more.
static void clean(int is_end) {
    const uint64_t now = clock_now();
    struct part parts[PARTS];
    for (const char *line = jar; *line;) {
        const char *next = split(line, parts);
        const uint64_t until = read_number(parts[UNTIL]);
        if (until ? until <= now : is_end)
            take_out(line, next, parts);
        else
            line = next;
    }
}

static void save(void) {
    struct part parts[PARTS];
    char *text = has_news ? memory_take(size + 1) : NULL, *end = text;
    if (!text)
        return;
    for (const char *line = jar, *next; *line; line = next) {
        next = split(line, parts);
        if (*parts[UNTIL].text != '0')
            end = put(end, (struct part){ line, next - line - 1 }, '\n');
    }
    has_news = 0;
    if (!file_save(COOKIES, text, end - text))
        has_file = 1;
    memory_give_back(text);
}

void cookies_save(void) {
    HOLD(lock);
    look_at_file();
    clean(0);
    save();
}

void cookies_end(void) {
    HOLD(lock);
    look_at_file();
    clean(1);
    save();
}
