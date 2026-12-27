// The web: downloads files, and shows RYGAN's own website to others.
// shortcut: only http, add encryption to reach the many websites that need https
#include "kernel.h"

#define ANSWER_HEADER 256  // room for what comes before a page
#define FOLDER        "web"  // only files with names that start with web/ are on the website, never your notes

static char *add(char *to, const char *text) {
    while (*text)
        *to++ = *text++;
    *to = 0;
    return to;
}

// Whether the text starts like this. Capitals don't matter, but `start` mustn't have any.
static int starts(const char *text, const char *start) {
    for (; *start; text++, start++)
        if ((*text >= 'A' && *text <= 'Z' ? *text + 32 : *text) != *start)
            return 0;
    return 1;
}

static size_t length_of(const char *text) {
    size_t length = 0;
    while (text[length])
        length++;
    return length;
}

static size_t size_of_file(const char *name) {
    size_t size;
    file_load(name, NULL, 0, &size);
    return size;
}

// Finds the value of this line in the header of an answer, or returns NULL.
static const char *line_in(const char *header, const char *name) {
    for (; *header && *header != '\r'; header++) {
        if (starts(header, name)) {
            header += length_of(name);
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

static void print_line(const char *text) {
    while (*text >= ' ')
        print_char(*text++);
    print("\n");
}

// Reads all of an answer. Returns what went wrong, or NULL. What's in the memory afterwards is *data, which has to be given
// back in either case, and the file starts at *body.
static const char *receive(struct connection *c, uint8_t **data, size_t *body, size_t *size) {
    size_t room = 65536, length = -1;
    *body = *size = 0;
    *data = memory_take(room);
    for (uint64_t news = ticks; *data;) {
        if (keyboard_escape)
            return "Stopped.\n";
        size_t more;
        int state = tcp_read(c, *data + *size, room - 1 - *size, &more);  // there is always a 0 at the end
        *size += more;
        if (more)
            news = ticks;
        if (state == TCP_FAILED || ticks > news + 30 * TICKS_PER_SECOND)
            return *size ? "The connection broke before everything was here.\n" : "That computer doesn't answer.\n";

        const char *text = (const char *)*data;
        for (size_t i = 0; !*body && i + 3 < *size; i++)
            if (starts(text + i, "\r\n\r\n")) {
                *body = i + 4;
                const char *number = line_in(text, "content-length:");
                if (number)
                    for (length = 0; *number >= '0' && *number <= '9' && length < 1ull << 40; number++)
                        length = length * 10 + *number - '0';
            }
        if (*body && *size - *body >= length) {
            *size = *body + length;
            return NULL;
        }
        if (state == TCP_ENDED)
            return !*body ? "That isn't a website.\n"
                : length != (size_t)-1 ? "The connection broke before everything was here.\n" : NULL;
        if (*size > (uint64_t)disk_sectors * SECTOR)
            return "That's too big for RYGAN's disk.\n";
        if (*size == room - 1) {
            uint8_t *bigger = memory_take(room * 2);
            if (!bigger)
                return "There isn't enough memory for that.\n";
            memcpy(bigger, *data, *size);
            memory_give_back(*data);
            *data = bigger;
            room *= 2;
        } else if (!more) {
            job_sleep(1);
        }
    }
    return "There isn't enough memory for that.\n";
}

void web_get(const char *url, const char *name, int is_program) {
    char host[256], file[48], request[1024];
    keyboard_escape = 0;
    if (starts(url, "https://")) {
        print("RYGAN can't open https addresses yet, only http.\n");
        return;
    }
    if (starts(url, "http://"))
        url += 7;
    size_t length = 0;
    while (url[length] && url[length] != '/' && url[length] != ':' && length < sizeof host - 1)
        length++;
    memcpy(host, url, length);
    host[length] = 0;
    url += length;
    uint32_t port = WEB_PORT, address;
    if (*url == ':')
        for (port = 0, url++; *url >= '0' && *url <= '9' && port < 65536; url++)
            port = port * 10 + *url - '0';
    if (!length || !port || port > 65535 || (*url && *url != '/')) {
        print(is_program ? "Type install and an address, like: install http://192.168.1.10:8000/snake\n"
                         : "Type get and an address, like: get http://example.com page\n");
        return;
    }

    // Without a name for the file, take the last part of the address.
    size_t start = 0;
    for (length = 0; !*name && url[length] && url[length] != '?'; length++)
        if (url[length] == '/')
            start = length + 1;
    const char *from = *name ? name : length > start ? url + start : "index.html";
    length = *name || from == url + start ? 0 : length_of(from);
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

    const char *problem = network_find(host, &address);
    if (problem) {
        print(problem);
        return;
    }
    char *end = add(request, "GET ");
    end = add(end, *url ? url : "/");
    end = add(end, " HTTP/1.0\r\nHost: ");
    end = add(end, host);
    if (port != WEB_PORT) {
        char number[8] = { 0 };
        end = add(end, ":");
        end = add(end, digits(number + 7, port, 10));
    }
    end = add(end, "\r\nUser-Agent: RYGAN\r\nConnection: close\r\n\r\n");
    struct connection *c = tcp_call(address, port, request, end - request);
    if (!c) {
        print("RYGAN has too many connections. Try again in a minute.\n");
        return;
    }
    print("Downloading. Esc stops it.\n");
    uint8_t *data;
    size_t body, size;
    problem = receive(c, &data, &body, &size);
    tcp_close(c);

    const char *text = (const char *)data, *status = data ? text : "";
    while (*status > ' ')
        status++;
    if (problem) {
        print(problem);
    } else if (!starts(text, "http/") || !starts(status, " 200")) {
        const char *moved = line_in(text, "location:");
        print(moved ? "That page has moved to " : "The website answered:");
        print_line(moved ? moved : status);
    } else if (line_in(text, "transfer-encoding:")) {
        print("The website sent this in a way that RYGAN doesn't understand yet.\n");
    } else if (is_program && size - body > PROGRAM_MEMORY + PROGRAM_MEMORY_SIZE - PROGRAM_START) {
        print("That's too big for a program.\n");
    } else if ((problem = file_save(file, text + body, size - body))) {
        print(problem);
    } else {
        print(is_program ? "Installed. To start it, type: run " : "Saved ");
        if (!is_program) {
            print_number(size - body);
            print(" bytes in ");
        }
        file[length] = 0;
        print(file);
        print(is_program ? "\n" : ".\n");
    }
    if (data)
        memory_give_back(data);
}

// Tells the browser what a file is, going by the end of its name.
static const char *type_of(const char *name) {
    static const char *const types[][2] = {
        { ".html", "text/html; charset=utf-8" }, { ".css", "text/css" }, { ".js", "text/javascript" }, { ".png", "image/png" },
        { ".jpg", "image/jpeg" }, { ".gif", "image/gif" }, { ".svg", "image/svg+xml" }, { ".ico", "image/x-icon" },
    };
    for (; *name; name++)
        for (size_t i = 0; i < sizeof types / sizeof *types; i++)
            if (starts(name, types[i][0]) && !name[length_of(types[i][0])])
                return types[i][1];
    return "text/plain; charset=utf-8";
}

static const char welcome[] =
    "<!DOCTYPE html><title>RYGAN</title><body style='background:#000;color:#aaa;font:18px monospace;padding:2em'>"
    "<h1 style='color:#2e8b2e'>Hello from RYGAN</h1><p>This page comes from an operating system built from scratch.</p>"
    "<p>To put your own page here, type this in RYGAN's terminal:</p><p>write web/index.html &lt;h1&gt;My page&lt;/h1&gt;</p>";
static const char missing[] = "There is no page with that name.\n";

static void answer(struct connection *c, const char *line) {
    char name[48] = FOLDER;
    size_t length = sizeof FOLDER - 1, size = 0;
    int only_header = starts(line, "head "), known = only_header || starts(line, "get ");
    const char *path = line + (only_header ? 5 : 4), *fixed = missing, *status = "404 Not Found";
    if (known && *path == '/') {
        while (*path > ' ' && *path != '?' && length < sizeof name - 1)
            name[length++] = *path++;
        if (*path > ' ' && *path != '?')
            length = 0;  // it's longer than any name
        name[length] = 0;
        if (length && name[length - 1] == '/' && length + sizeof "index.html" <= sizeof name)
            add(name + length, "index.html");
        size = length ? size_of_file(name) : 0;
        if (!size && starts(name, FOLDER "/index.html") && !name[sizeof FOLDER "/index.html" - 1])
            fixed = welcome;
        if (size || fixed == welcome)
            status = "200 OK";
    }
    size_t room = (size + SECTOR - 1) / SECTOR * SECTOR;
    uint8_t *block = memory_take(ANSWER_HEADER + (size ? room : sizeof welcome));
    if (block && size && (file_load(name, block + ANSWER_HEADER, room, &size) || !size)) {
        memory_give_back(block);  // someone changed the file just now, or the disk failed
        block = NULL;
    }
    if (!block) {
        tcp_answer(c, NULL, NULL, 0);
        return;
    }
    const char *type = size || fixed == welcome ? type_of(name) : "text/plain";
    if (!size) {
        size = length_of(fixed);
        memcpy(block + ANSWER_HEADER, fixed, size);
    }
    char header[ANSWER_HEADER], number[21] = { 0 }, *end = add(header, "HTTP/1.1 ");
    end = add(end, status);
    end = add(end, "\r\nContent-Type: ");
    end = add(end, type);
    end = add(end, "\r\nContent-Length: ");
    end = add(end, digits(number + 20, size, 10));
    end = add(end, "\r\nConnection: close\r\n\r\n");
    uint8_t *start = block + ANSWER_HEADER - (end - header);  // so that the page comes right after it
    memcpy(start, header, end - header);
    tcp_answer(c, block, start, end - header + (only_header ? 0 : size));
}

static void work(void) {
    static char line[128];
    for (;; job_sleep(1))
        for (struct connection *c; (c = tcp_request(line, sizeof line));)
            answer(c, line);
}

void website_start(void) {
    job_start(work);
}
