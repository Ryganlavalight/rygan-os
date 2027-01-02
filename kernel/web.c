// The web: downloads files, and shows RYGAN's own website to others.
#include "kernel.h"

#define FOLDER        "web"  // only files with names that start with web/ are on the website, never your notes
#define FIRST_ROOM    65536  // for an answer. It gets more if that's not enough, but not for a socket
#define PART_ROOM     (1 << 20)  // and not more than this if the browser takes it away in parts. When it's full, the website has to wait
#define HOST_ROOM     256    // for the name of a computer

static char *add(char *to, const char *text) {
    while (*text)
        *to++ = *text++;
    *to = 0;
    return to;
}

static size_t size_of_file(const char *name) {
    size_t size;
    file_load(name, NULL, 0, &size);
    return size;
}

const char *line_in(const char *header, const char *name) {
    for (; *header && *header != '\r'; header++) {
        if (starts(header, name)) {
            header += strlen(name);
            while (*header == ' ')
                header++;
            return header;
        }
        while (*header && *header != '\n')
            header++;
        if (!*header)
            return NULL;
    }
    return NULL;
}

void print_line(const char *text) {
    while (*text >= ' ')
        print_char(*text++);
    print("\n");
}

// What comes after the start of an answer.
struct rest {
    int is_endless;              // it's over when the connection is
    int in_pieces;               // some websites send it in pieces, with the size of each one before it
    enum { SIZE, LINE, PIECE, GAP, LAST } at;  // which part of a piece comes next
    int digits;                  // of its size, so far
    size_t left;                 // how much of it, or of the piece, is still missing
};

// Joins those pieces. `more` new bytes are behind the end of what's there already. Returns 1 after the last piece, and -1 if the
// sizes make no sense.
static int join(struct fetch *f, struct rest *r, size_t more) {
    for (const uint8_t *from = f->data + f->size, *end = from + more; from < end && r->at != LAST;) {
        if (r->at == PIECE) {
            const size_t size = r->left < (size_t)(end - from) ? r->left : (size_t)(end - from);
            memcpy(f->data + f->size, from, size);
            from += size;
            f->size += size;
            r->left -= size;
            r->at = r->left ? PIECE : GAP;
            continue;
        }
        const char c = small(*from++);
        const int is_number = c >= '0' && c <= '9';
        if (r->at == SIZE && (is_number || (c >= 'a' && c <= 'f'))) {
            if (r->left >> 40)
                return -1;
            r->left = r->left * 16 + (is_number ? c - '0' : c - 'a' + 10);
            r->digits++;
            continue;
        }
        if (r->at == SIZE && !r->digits)
            return -1;
        r->at = r->at == SIZE ? LINE : r->at;  // there can be something else behind it
        if (c == '\n' && r->at == GAP)
            r->at = SIZE, r->digits = r->left = 0;
        else if (c == '\n')
            r->at = r->left ? PIECE : LAST;
    }
    return r->at == LAST;
}

// Adds `more` bytes to an answer. They're behind its end already. Returns 1 if nothing is missing now, or -1 if it makes no sense.
static int add_more(struct fetch *f, struct rest *r, size_t more) {
    if (r->in_pieces)
        return join(f, r, more);
    more = r->is_endless || more < r->left ? more : r->left;
    f->size += more;
    r->left -= r->is_endless ? 0 : more;
    return !r->is_endless && !r->left;
}

// Returns what comes after the first word of an answer, like " 200 OK".
static const char *status_of(const struct fetch *f) {
    const char *status = (const char *)f->data;
    while (*status > ' ')
        status++;
    return status;
}

static struct rest rest_of(const struct fetch *f, int only_start) {
    const char *text = (const char *)f->data, *kind = line_in(text, "transfer-encoding:"), *number = line_in(text, "content-length:");
    struct rest r = { 0 };
    if (only_start || starts(status_of(f), " 204") || starts(status_of(f), " 304"))
        return r;
    if (f->wanted && f->wanted->is_socket) {
        r.is_endless = starts(status_of(f), " 101");  // anything else means that it doesn't want to
        return r;
    }
    r.in_pieces = kind && starts(kind, "chunked");
    r.is_endless = !number && !r.in_pieces;
    for (; number && !r.in_pieces && *number >= '0' && *number <= '9' && r.left < 1ull << 40; number++)
        r.left = r.left * 10 + *number - '0';
    return r;
}

// Finds out whether the start of an answer is complete now. If so, it returns 1, and *more is how much of the rest is behind it already.
static int find_body(struct fetch *f, size_t *more) {
    size_t size = f->size + *more, at = f->size > 3 ? f->size - 3 : 0;
    while (at + 3 < size) {
        if (!starts((const char *)f->data + at++, "\r\n\r\n"))
            continue;
        f->body = f->size = at += 3;
        *more = size - at;
        if (!starts(status_of(f), " 1") || starts(status_of(f), " 101"))
            return 1;
        memmove(f->data, f->data + at, *more);  // this only said that the answer comes soon
        size = *more, at = f->body = 0;
    }
    f->size = size;
    return 0;
}

static const char again[] = "";  // instead of a problem: the website gets the same question once more

// What comes for a page may be something for RYGAN's disk. Returns why that doesn't work, or NULL.
static const char *look_at_page(struct fetch *f) {
    const struct wanted *w = f->wanted;
    const char *header = (const char *)f->data, *status = status_of(f);
    const int is_good = starts(status, " 2");
    if (!w || !w->is_page || starts(status, " 3") || !(w->is_file || (is_good && download_is(header))))
        return NULL;
    if (is_good && line_in(header, "content-encoding:") && !f->is_plain && !w->is_form) {
        f->is_plain = 1;
        return again;
    }
    download_name(f->file, header, f->address, w->file);
    f->most = (size_t)disk_sectors * SECTOR;
    return is_good ? NULL : "The website doesn't have that file.\n";
}

// Reads all of an answer. Some only have a start, and nothing comes after that. If the browser wants to have it in parts, it gets each
// one as soon as it's here, and what it sends through a socket goes out. Returns what went wrong, or NULL.
static const char *receive(struct fetch *f, struct connection *c, struct secure *secure, int only_start) {
    static const char broke[] = "The connection broke before everything was here.\n";
    const int in_parts = f->wanted && f->wanted->in_parts;
    const size_t most = !in_parts ? SIZE_MAX : f->wanted->is_socket ? FIRST_ROOM : PART_ROOM;
    size_t room = FIRST_ROOM, more;
    struct rest rest = { 0 };
    int is_quiet = 0;
    for (uint64_t news = ticks;;) {
        if (*f->stop)
            return "Stopped.\n";
        if (f->out) {
            const int is_sent = secure ? secure_write(secure, f->out, f->out_size) : tcp_write(c, f->out, f->out_size);
            memory_give_back(f->out);
            f->out = NULL;
            if (!is_sent)
                return broke;
        }
        if (is_quiet)
            job_sleep(1);
        HOLD(f->lock);
        if (f->given && f->given == f->size)
            f->given = f->size = 0;
        const size_t left = room - 1 - f->size;  // there is always a 0 at the end
        more = 0;
        const int state = !left ? TCP_GOES_ON : secure ? secure_read(secure, f->data + f->size, left, &more) : tcp_read(c, f->data + f->size, left, &more);
        is_quiet = !more;
        news = is_quiet ? news : ticks;
        if (!f->body && find_body(f, &more)) {
            if (!starts((const char *)f->data, "http/"))
                return "That isn't a website.\n";
            if (f->wanted && !f->wanted->no_cookies)
                cookies_take((const char *)f->data, f->address, f->wanted);
            const char *problem = look_at_page(f);
            if (problem)
                return problem;
            rest = rest_of(f, only_start);
            if (rest.left > f->most && !in_parts)
                return "That's too big.\n";
            if (f->dots && rest.left >> 20) {
                print("It has ");
                print_number(rest.left >> 20);
                print(" MB.\n");
            }
        }
        const int is_over = f->body ? add_more(f, &rest, more) : 0;
        f->data[f->size] = 0;
        f->is_open = in_parts && f->body;
        for (; f->dots && f->size >> 20 >= f->dots; f->dots++)
            print(".");
        if (is_over < 0)
            return "The website's answer makes no sense.\n";
        if (is_over || (f->body && state == TCP_ENDED && rest.is_endless))
            return NULL;
        if (state == TCP_ENDED)
            return f->body ? broke : "That isn't a website.\n";
        if (state == TCP_FAILED || (!in_parts && ticks > news + 30 * TICKS_PER_SECOND))
            return f->size ? broke : "That computer doesn't answer.\n";
        if (f->size > f->most)
            return "That's too big.\n";
        if (f->size == room - 1 && (!f->body || room < most)) {
            // shortcut: all of a file has to fit into the memory, write it to the disk in parts once someone needs bigger ones
            const size_t left = in_parts ? 0 : rest.left < f->most - f->size ? rest.left : f->most - f->size + 1;  // as far as the website has said it
            const size_t next = f->size + left + 1 > room * 2 ? f->size + left + 1 : room * 2;
            uint8_t *bigger = memory_take(next);
            if (!bigger)
                return "There isn't enough memory for that.\n";
            memcpy(bigger, f->data, f->size);
            memory_give_back(f->data);
            f->data = bigger;
            room = next;
        }
    }
}

// Tells a website where someone comes from, because many only take a form if it's from one of their own pages. Others only
// get to know which website it was. For what scripts send, the browser says that itself.
static char *add_origin(char *end, const struct fetch *f, int sends_form) {
    const char *from = f->wanted->from;
    const size_t length = path_in(from) - from;
    if (!length || (starts(from, "https://") && !starts(f->address, "https://")))
        return end;
    const int is_ours = path_in(f->address) - f->address == (ptrdiff_t)length && !memcmp(from, f->address, length);
    end = add(add(end, "\r\nReferer: "), from);
    if (!is_ours)
        end = add(end - strlen(from) + length, "/");
    if (sends_form)
        end = add(add(end, "\r\nOrigin: "), from) - strlen(from) + length;
    return end;
}

// Finds the name of the computer in an address. Returns what comes after it.
static const char *read_host(const char *url, char host[HOST_ROOM]) {
    const char *path = path_in(url);
    url += scheme_of(url);
    size_t length = 0;
    while (url + length < path && url[length] != ':' && length < HOST_ROOM - 1)
        length++;
    memcpy(host, url, length);
    host[length] = 0;
    return url + length;
}

static int is_at_home(uint32_t address) {  // and not somewhere on the internet
    const uint32_t first = address >> 24, second = address >> 16 & 255;
    return first == 10 || first == 127 || (first == 172 && second >= 16 && second < 32) || (first == 192 && second == 168)
           || (first == 169 && second == 254);
}

// Where the pages of a website come from. Once it was the internet, that's how it stays until RYGAN restarts: a bad website could give
// its name the address of a computer at home later. If they come from somewhere right now, "seen" says so. Otherwise, it's UNKNOWN.
enum place { UNKNOWN, AT_HOME, OUTSIDE };
static enum place place_of(const char *host, enum place seen) {
    static struct { uint64_t name; enum place place; } all[1024];  // shortcut: only the last ones that are new, more if that's too few
    static uint32_t next;
    static char lock;
    uint64_t name = 14695981039346656037u;
    for (; *host; host++)
        name = (name ^ (uint8_t)(*host >= 'A' && *host <= 'Z' ? *host + 32 : *host)) * 1099511628211u;
    HOLD(lock);
    for (size_t i = 0; i < sizeof all / sizeof *all; i++)
        if (all[i].name == name) {
            if (seen == OUTSIDE)
                all[i].place = OUTSIDE;
            return all[i].place;
        }
    if (seen) {
        all[next].name = name;
        all[next].place = seen;
        next = (next + 1) % (sizeof all / sizeof *all);
    }
    return seen;
}

// Pages from the internet have no business with what's at home, like the settings of a router. Only you can go there.
static int is_intruder(const struct wanted *w, uint32_t address) {
    char own[HOST_ROOM];
    if (!w || !*w->from || (w->is_page && !w->is_form) || !is_at_home(address))
        return 0;
    read_host(w->from, own);
    return place_of(own, UNKNOWN) != AT_HOME;
}

// Pages mustn't talk to other programs than websites, like mail servers. All browsers refuse these ports.
static int is_for_others(uint32_t port) {
    static const uint16_t ports[] = { 1, 7, 9, 11, 13, 15, 17, 19, 20, 21, 22, 23, 25, 37, 42, 43, 53, 69, 77, 79, 87, 95, 101, 102, 103,
        104, 109, 110, 111, 113, 115, 117, 119, 123, 135, 137, 139, 143, 161, 179, 389, 427, 465, 512, 513, 514, 515, 526, 530, 531, 532,
        540, 548, 554, 556, 563, 587, 601, 636, 989, 990, 993, 995, 1719, 1720, 1723, 2049, 3659, 4045, 4190, 5060, 5061, 6000, 6566,
        6665, 6666, 6667, 6668, 6669, 6679, 6697, 10080 };
    for (size_t i = 0; i < sizeof ports / sizeof *ports; i++)
        if (ports[i] == port)
            return 1;
    return 0;
}

static int is_in_name(char c) {  // of a line, or of a method
    for (const char *other = "\"(),/:;<=>?@[\\]{}"; *other; other++)
        if (c == *other)
            return 0;
    return c > ' ' && c < 127;
}

// Whether what a script adds to a question makes sense, and doesn't change what RYGAN says itself.
static int is_fine(const char *method, const char *lines) {
    static const char *const own[] = { "host:", "cookie:", "connection:", "upgrade:", "content-length:", "transfer-encoding:" };
    while (is_in_name(*method))
        method++;
    if (*method)
        return 0;
    while (*lines) {
        for (size_t i = 0; i < sizeof own / sizeof *own; i++)
            if (starts(lines, own[i]))
                return 0;
        const char *start = lines;
        while (is_in_name(*lines))
            lines++;
        if (lines == start || *lines != ':')
            return 0;
        while ((uint8_t)*lines >= ' ' || *lines == '\t')
            lines++;
        if (*lines++ != '\r' || *lines++ != '\n')
            return 0;
    }
    return 1;
}

// Scripts can put a line break into an address. Behind that, a website would read one more request.
static int is_one_line(const char *text) {
    while ((uint8_t)*text >= ' ')
        text++;
    return !*text;
}

// Asks a website for this page and reads the answer. Returns what went wrong, or NULL.
static const char *request(struct fetch *f, int sends_form) {
    char host[HOST_ROOM];
    const int is_secure = starts(f->address, "https://");
    const char *path = path_in(f->address), *url = read_host(f->address, host);
    const uint32_t usual_port = is_secure ? 443 : WEB_PORT;
    uint32_t port = usual_port, address;
    if (*url == ':')
        for (port = 0, url++; *url >= '0' && *url <= '9' && port < 65536; url++)
            port = port * 10 + *url - '0';
    if (!*host || !port || port > 65535 || url != path || !is_one_line(f->address))
        return "That isn't an address. They look like this: http://192.168.1.10:8080\n";
    const struct wanted *w = f->wanted;
    const char *lines = w && w->lines ? (const char *)w->lines : "", *method = w && *w->method ? w->method : sends_form ? "POST" : "GET";
    if (!is_fine(method, lines) || (w && (!is_one_line(w->from) || (*w->from && is_for_others(port)))))
        return "The page asks for something that makes no sense.\n";

    const char *problem = network_find(host, &address, f->stop);
    if (problem)
        return problem;
    if (is_intruder(w, address))
        return "Pages from the internet can't do anything with the computers at your home.\n";
    if (f->only_home && !is_at_home(address))
        return "That computer isn't in your home, so RYGAN doesn't send it anything.\n";
    if (w && w->is_page)
        place_of(host, is_at_home(address) ? AT_HOME : OUTSIDE);
    const size_t sent = sends_form ? w->size : 0, joined = sent < FIRST_ROOM ? sent : 0;  // something big goes out on its own
    f->body = f->size = *f->file = 0;
    f->data = memory_take(FIRST_ROOM + joined);  // the question is in there first, until the answer comes
    if (!f->data)
        return "There isn't enough memory for that.\n";
    char number[21] = { 0 };
    char *text = (char *)f->data, *end = add(add(add(text, method), " "), *path == '/' ? "" : "/");
    end = add(add(add(end, path), " HTTP/1.1\r\nHost: "), host);
    if (port != usual_port)
        end = add(add(end, ":"), digits(number + 20, port, 10));
    // Websites want to know which browser this is. RYGAN doesn't say its name, because it would give away who you are.
    const int is_socket = w && w->is_socket, wants_news = w && w->lines && line_in(lines, "accept:") && starts(line_in(lines, "accept:"), "text/event-stream");
    end = add(add(end, "\r\nUser-Agent: Mozilla/5.0 (compatible)\r\nConnection: "), is_socket ? "Upgrade\r\nUpgrade: websocket" : "close");
    if (w) {
        if (!is_socket && !line_in(lines, "accept:"))
            end = add(end, w->is_page ? "\r\nAccept: text/html,application/xhtml+xml,*/*;q=0.8" : "\r\nAccept: */*");
        if (!line_in(lines, "accept-language:"))
            end = add(end, "\r\nAccept-Language: en-US,en;q=0.9");
        // Some have to be read bit by bit, or go to the disk. A form can't be sent twice only to find that out.
        if (!is_socket && !wants_news && !f->is_plain && !(sends_form && w->is_page))
            end = add(end, "\r\nAccept-Encoding: gzip");
        end = is_socket ? end : add_origin(end, f, sends_form && !*lines);
        end = add(end, "\r\n");
        end = w->no_cookies ? end : cookies_send(end, f->address, w, sends_form);
        end = add(end, lines) - 2;
    }
    if (sends_form) {
        end = *w->type ? add(add(end, "\r\nContent-Type: "), w->type) : end;
        end = add(add(end, "\r\nContent-Length: "), digits(number + 20, sent, 10));
    }
    end = add(end, "\r\n\r\n");
    memcpy(end, joined ? (const char *)w->body : "", joined);
    end += joined;
    struct connection *c = tcp_call(address, port, f->stop);
    struct secure *secure = NULL;
    if (!c)
        return "RYGAN has too many connections. Try again in a minute.\n";
    if (is_secure)
        problem = secure_start(&secure, c, host, text, end - text, f->details);
    else if (!tcp_write(c, f->data, end - text))
        problem = *f->stop ? "Stopped.\n" : "That computer doesn't answer.\n";
    if (!problem && joined < sent && !(secure ? secure_write(secure, (const void *)w->body, sent) : tcp_write(c, (const uint8_t *)w->body, sent)))
        problem = *f->stop ? "Stopped.\n" : "The connection broke before everything was sent.\n";
    if (w && w->in_parts)
        tcp_keep(c);
    if (!problem)
        problem = receive(f, c, secure, same(method, "HEAD"));
    tcp_close(c);
    if (secure)
        memory_give_back(secure);
    return problem;
}

// A website with too many guests says in how many seconds it has time again. Returns 0 if it has time now, or if it takes long.
static int seconds_to_wait(const struct fetch *f) {
    const char *number = starts(status_of(f), " 429") ? line_in((const char *)f->data, "retry-after:") : NULL;
    return number && number[0] >= '1' && number[0] <= '5' && number[1] < '0' ? number[0] - '0' : 0;
}

int web_fetch(struct fetch *f) {
    int sends_form = f->wanted && f->wanted->is_form;
    for (int moves = 0; moves < 20; moves++) {  // logins often go back and forth between several websites
        f->problem = request(f, sends_form);
        if (f->problem == again) {
            memory_give_back(f->data);
            f->data = NULL;
            continue;
        }
        if (f->problem)
            return 0;
        if (f->wanted && f->wanted->one_answer)
            return 1;
        int wait = moves < 5 ? seconds_to_wait(f) : 0;
        if (wait) {
            for (int i = 0; i < wait * 100 && !*f->stop; i++)
                job_sleep(1);
            memory_give_back(f->data);
            f->data = NULL;
            continue;
        }
        char *moved = starts(status_of(f), " 3") ? (char *)line_in((const char *)f->data, "location:") : NULL, *end = moved;
        if (!moved)
            return 1;
        while ((uint8_t)*end >= ' ')
            end++;
        *end = 0;
        sends_form &= !starts(status_of(f), " 301") && !starts(status_of(f), " 302") && !starts(status_of(f), " 303");
        int was_secure = starts(f->address, "https://");
        if (!follow_link(f->address, moved))
            f->problem = "The website sent RYGAN on to an address that makes no sense.\n";
        else if (was_secure && !starts(f->address, "https://"))
            f->problem = "The website wants to go on without encryption, so RYGAN stopped.\n";
        if (f->problem)
            return 0;
        memory_give_back(f->data);
        f->data = NULL;
    }
    f->problem = "It moves again and again, so RYGAN gave up.\n";
    return 0;
}

const struct fetch *web_download(const char *address) {
    static struct fetch f;
    f = (struct fetch){ .stop = &keyboard_escape, .most = (size_t)disk_sectors * SECTOR, .dots = 1 };
    keyboard_escape = 0;
    if (strlen(address) >= sizeof f.address) {
        print("That address is too long.\n");
        return NULL;
    }
    add(f.address, address);
    const int is_here = web_fetch(&f);
    print(f.dots > 1 ? "\n" : "");
    if (is_here) {
        if (starts(status_of(&f), " 200"))
            return &f;
        print("The website answered:");
        print_line(status_of(&f));
    } else {
        print(f.problem);
    }
    if (f.data)
        memory_give_back(f.data);
    return NULL;
}

void web_get(const char *url, const char *name, int is_program) {
    char file[NAME_ROOM];
    if (!*url) {
        print("Type get and an address, like: get https://example.com page\n");
        return;
    }

    // Without a name for the file, take the last part of the address.
    const char *from = name;
    if (!*name)
        for (const char *path = from = path_in(url); *path && *path != '?'; path++)
            if (*path == '/')
                from = path + 1;
    if (!*from || *from == '?')
        from = "index.html";
    size_t length = 0;
    while (from[length] && from[length] != '?')
        length++;
    const size_t ending = is_program ? sizeof PROGRAM_ENDING : 1;
    if (length + ending > sizeof file) {
        print("The name of that file is too long. Type a shorter one after the address.\n");
        return;
    }
    memcpy(file, from, length);
    add(file + length, is_program ? PROGRAM_ENDING : "");
    if (!is_program && size_of_file(file)) {
        print("You already have a file with the name ");
        print(file);
        print(". Delete it first, or type another name after the address.\n");
        return;
    }

    print("Downloading. Esc stops it.\n");
    const struct fetch *f = web_download(url);
    if (!f)
        return;
    const size_t size = f->size - f->body;
    const char *problem = (is_program ? program_save : file_save)(file, (const char *)f->data + f->body, size);
    if (problem) {
        print(problem);
    } else {
        print(is_program ? "Installed. To start it, type: run " : "Saved ");
        if (!is_program) {
            print_number(size);
            print(" bytes in ");
        }
        file[length] = 0;
        print(file);
        print(is_program ? "\n" : ".\n");
    }
    memory_give_back(f->data);
}

// Tells the browser what a file is, going by the end of its name.
static const char *type_of(const char *name) {
    static const char *const types[][2] = {
        { ".html", "text/html; charset=utf-8" }, { ".css", "text/css" }, { ".js", "text/javascript" }, { ".png", "image/png" },
        { ".jpg", "image/jpeg" }, { ".gif", "image/gif" }, { ".svg", "image/svg+xml" }, { ".ico", "image/x-icon" },
        { ".iso", "application/octet-stream" },
    };
    for (; *name; name++)
        for (size_t i = 0; i < sizeof types / sizeof *types; i++)
            if (starts(name, types[i][0]) && !name[strlen(types[i][0])])
                return types[i][1];
    return "text/plain; charset=utf-8";
}

static const char welcome[] =
    "<!DOCTYPE html><title>RYGAN</title><body style='background:#000;color:#aaa;font:18px monospace;padding:2em'>"
    "<h1 style='color:#2e8b2e'>Hello from RYGAN</h1><p>This page comes from an operating system built from scratch.</p>"
    "<p>To put your own page here, type this in RYGAN's terminal:</p><p>write web/index.html &lt;h1&gt;My page&lt;/h1&gt;</p>"
    "<p>To send files to RYGAN or get them, <a style='color:#4c4' href=/pc>go to this page</a>.</p>";

uint64_t web_number(const char *request, const char *name) {
    const char *text = line_in(request, name);
    uint64_t number = 0;
    for (; text && *text >= '0' && *text <= '9' && number < 1ull << 40; text++)
        number = number * 10 + *text - '0';
    return number;
}

char *web_body(struct connection *c, size_t size, uint64_t end) {
    uint8_t *data = memory_take(size + 1);
    for (size_t at = 0, more; data && at < size; at += more) {
        if (tcp_read(c, data + at, size - at, &more) != TCP_GOES_ON || ticks > end) {
            memory_give_back(data);
            return NULL;
        }
        if (!more)
            job_sleep(1);
    }
    return (char *)data;
}

void web_answer(struct connection *c, const char *request, const char *status, const char *type, uint8_t *block, size_t size) {
    char header[WEB_HEADER], number[21] = { 0 }, *end = add(header, "HTTP/1.1 ");
    end = add(end, status);
    end = add(end, "\r\nContent-Type: ");
    end = add(end, type);
    end = add(end, "\r\nContent-Length: ");
    end = add(end, digits(number + 20, size, 10));
    end = add(end, "\r\nConnection: close\r\n\r\n");
    uint8_t *start = block + WEB_HEADER - (end - header);  // so that the page comes right after it
    memcpy(start, header, end - header);
    tcp_answer(c, block, start, end - header + (starts(request, "head ") ? 0 : size));
}

void web_answer_text(struct connection *c, const char *request, const char *status, const char *type, const char *text) {
    const size_t size = strlen(text);
    uint8_t *block = memory_take(WEB_HEADER + size);
    if (!block) {
        tcp_answer(c, NULL, NULL, 0);
        return;
    }
    memcpy(block + WEB_HEADER, text, size);
    web_answer(c, request, status, type, block, size);
}

void web_answer_file(struct connection *c, const char *request, const char *type, const char *name) {
    size_t size = size_of_file(name);
    const size_t room = (size + SECTOR - 1) / SECTOR * SECTOR;
    uint8_t *block = memory_take(WEB_HEADER + room);
    if (block && file_load(name, block + WEB_HEADER, room, &size)) {
        memory_give_back(block);  // someone changed the file just now, or the disk failed
        block = NULL;
    }
    if (block)
        web_answer(c, request, "200 OK", type, block, size);
    else
        tcp_answer(c, NULL, NULL, 0);
}

static void answer(struct connection *c, const char *request) {
    static char line[LINE_SIZE];
    char name[NAME_ROOM] = FOLDER;
    size_t length = sizeof FOLDER - 1;
    const char *path = request + (starts(request, "head ") || starts(request, "post ") ? 5 : 4);
    if (starts(path, "/pc ")) {
        pc_answer(c, request);
        return;
    }
    if (starts(path, "/phone ")) {
        phone_answer(c, request);
        return;
    }
    if (starts(path, "/rygan ")) {
        friends_answer(c, request);
        return;
    }
    const int is_form = starts(request, "post ");
    if (*path == '/' && (is_form || starts(request, "head ") || starts(request, "get "))) {
        for (int code; *path > ' ' && *path != '?' && length < sizeof name - 1; path += code ? 3 : 1)
            name[length++] = (code = byte_in(path)) ? code : *path;  // a blank comes as %20
        if (*path > ' ' && *path != '?')
            length = 0;  // it's longer than any name
        name[length] = 0;
        if (length && name[length - 1] == '/' && length + sizeof "index.html" <= sizeof name)
            add(name + length, "index.html");
    }
    if (length > sizeof FOLDER && pages_find(name + sizeof FOLDER, line)) {
        pages_answer(c, request, line);
        return;
    }
    length = is_form ? 0 : length;  // files don't take any
    if (length > sizeof FOLDER - 1 && file_exists(name))
        web_answer_file(c, request, type_of(name), name);
    else if (length && starts(name, FOLDER "/index.html") && !name[sizeof FOLDER "/index.html" - 1])
        web_answer_text(c, request, "200 OK", type_of(name), welcome);
    else
        web_answer_text(c, request, "404 Not Found", "text/plain", "There is no page with that name.\n");
}

static void work(void) {
    static char request[4096];
    for (;; job_sleep(1))
        for (struct connection *c; (c = tcp_request(request, sizeof request));)
            answer(c, request);
}

void website_start(void) {
    job_start(work, NULL);
    pages_start();
}
