// Other RYGANs in the same home: they find each other, and programs on them can talk and send files. Each one tells the network every few
// seconds that it's there. Everything else goes through its website, at /rygan, in a line that starts with "rygan:".
// Anyone can send anything, so only computers on this network get an answer, and no file gets here before someone wants it.
// shortcut: no encryption and no password, so someone on your network could read along or use another one's name. Add both if
// RYGANs ever talk to each other outside of a home
#include "program.h"

#define HELLO       "RYGAN 1 "   // the name comes after it. Another number would mean that something else has changed
#define HELLO_EVERY (5 * TICKS_PER_SECOND)
#define GONE        (20 * TICKS_PER_SECOND)  // after that much silence
#define MESSAGES    200          // so many are kept
#define WAITING     8            // so many can be on their way
#define OFFERS      32
#define NAME_FILE   SETTINGS "name"

static char lock;                // for everything here. Who holds it mustn't wait for network_lock
static struct rygan rygans[RYGANS];
static uint64_t seen[RYGANS], next_hello;
static struct message messages[MESSAGES];
static volatile uint64_t said, heard;  // the number of the last one, and of the last that a program has read
static volatile uint64_t from_others;  // the last one that came from someone else, and that one's name
static char writer[RYGAN_NAME];
static struct { uint32_t to; char text[MESSAGE_ROOM]; } outbox[WAITING];
static uint64_t added, sent;
static struct offer { uint64_t number; uint32_t to; char name[NAME_ROOM]; } offers[OFFERS];
static uint64_t offered;
static uint32_t choosing_for[PROGRAMS];  // for whom someone chooses a file there, or 0
static volatile int takes;       // 1 while a file is on its way to this RYGAN
static struct { uint32_t from; uint64_t number; char name[MESSAGE_ROOM]; } taken;

// A question for another RYGAN's website.
struct call {
    struct fetch fetch;
    struct wanted wanted;
    char line[MESSAGE_ROOM + 16];
};

// Copies a text up to its end, or to anything that isn't a character. Returns where the copy ends.
static char *copy(char *to, const char *from, size_t left, size_t room) {
    for (; left && room > 1 && (uint8_t)*from >= ' ' && *from != 127; left--, room--)
        *to++ = *from++;
    *to = 0;
    return to;
}

static char *add_text(char *to, const char *text) {
    memcpy(to, text, strlen(text) + 1);
    return to + strlen(text);
}

static char *add_number(char *to, uint64_t number) {
    char text[21] = { 0 };
    return add_text(to, digits(text + 20, number, 10));
}

static uint64_t take_number(const char **at) {
    uint64_t number = 0;
    for (; **at >= '0' && **at <= '9' && number < 1ull << 50; ++*at)
        number = number * 10 + **at - '0';
    *at += **at == ' ';
    return number;
}

// The place of another RYGAN in the list, or 0 if nobody knows it. Needs the lock.
static int find(uint32_t address) {
    int i = RYGANS - 1;
    while (i && (!address || rygans[i].address != address))
        i--;
    return i;
}

static int knows(uint32_t address) {
    HOLD(lock);
    return find(address) && network_is_near(address);
}

static void remember(uint32_t address, int kind, const char *text) {
    HOLD(lock);
    struct message *m = &messages[(said + 1) % MESSAGES];
    *m = (struct message){ .number = said + 1, .address = address, .kind = kind };
    copy(m->text, text, MESSAGE_ROOM, MESSAGE_ROOM);
    said++;
    if (kind == FROM_THEM) {
        copy(writer, rygans[find(address)].name, RYGAN_NAME, RYGAN_NAME);
        from_others = said;
    }
    print_log(m->text);          // for the tests
}

const char *friends_news(void) {
    return from_others > heard ? writer : "";
}

void friends_receive(uint32_t from, const uint8_t *data, size_t length) {
    const size_t start = sizeof HELLO - 1;
    char name[RYGAN_NAME];
    if (length <= start || memcmp(data, HELLO, start) || !network_is_near(from)
        || copy(name, (const char *)data + start, length - start, sizeof name) == name)
        return;
    HOLD(lock);
    int place = find(from);
    for (int i = 1; !place && i < RYGANS; i++)
        if (!rygans[i].address)
            place = i;
    for (int i = 1, is_known = place; !is_known && i < RYGANS; i++)
        if (!rygans[i].is_here && (!place || seen[i] < seen[place]))
            place = i;
    if (!place)
        return;
    if (rygans[place].address != from || !rygans[place].is_here)
        next_hello = ticks;      // so that it doesn't have to wait until it knows this one
    rygans[place].address = from;
    rygans[place].is_here = 1;
    memcpy(rygans[place].name, name, sizeof name);
    seen[place] = ticks;
}

void friends_tick(void) {
    if (ticks < next_hello || !network_address())
        return;
    next_hello = ticks + HELLO_EVERY;
    HOLD(lock);
    for (int i = 1; i < RYGANS; i++)
        rygans[i].is_here &= ticks < seen[i] + GONE;
    rygans[0].address = network_address();
    char text[sizeof HELLO + RYGAN_NAME];
    network_shout(FRIENDS_PORT, text, add_text(add_text(text, HELLO), rygans[0].name) - text);
}

void friends_print(void) {
    print("Name:        ");
    print(rygans[0].name);
    print(" (to change it, type something like: name kitchen)\n");
    for (int i = 1; i < RYGANS; i++) {
        struct rygan r;
        {
            HOLD(lock);
            r = rygans[i];
        }
        if (!r.is_here)
            continue;
        print("Other RYGAN: ");
        print(r.name);
        print(" (");
        network_print_address(r.address);
        print(")\n");
    }
}

void friends_name(const char *name) {
    const size_t length = strlen(name);
    const char *problem = !length || length < RYGAN_NAME ? NULL : "That name is too long. It can have up to 19 letters.\n";
    if (length && !problem)
        problem = file_save(NAME_FILE, name, length);
    if (problem) {
        print(problem);
        return;
    }
    if (length) {
        HOLD(lock);
        add_text(rygans[0].name, name);
        next_hello = ticks;
    }
    print("This RYGAN's name is ");
    print(rygans[0].name);
    print(".\n");
}

// Asks another RYGAN for something. Returns what went wrong, or NULL. Afterwards, the answer has to be given back.
static const char *ask(struct call *call, uint32_t to, const char *what, const char *text, size_t most) {
    static const volatile int never;
    memset(call, 0, sizeof *call);
    call->fetch.stop = &never;
    call->fetch.most = most;
    call->fetch.wanted = &call->wanted;
    char *end = add_text(call->fetch.address, "http://");
    for (int shift = 24; shift >= 0; shift -= 8)
        end = add_text(add_number(end, to >> shift & 255), shift ? "." : "/rygan");
    add_text(add_text(add_text(add_text(call->line, "rygan: "), what), text), "\r\n");
    call->wanted.lines = (uint64_t)call->line;
    call->wanted.no_cookies = call->wanted.one_answer = 1;
    if (!web_fetch(&call->fetch))
        return call->fetch.problem;
    return starts((const char *)call->fetch.data, "http/1.1 200") ? NULL : "The other RYGAN doesn't take it, or doesn't have it any more.\n";
}

static void let_go(struct call *call) {
    if (call->fetch.data)
        memory_give_back(call->fetch.data);
}

static void send_all(void) {
    static struct call call;
    for (;; job_sleep(1)) {
        uint32_t to;
        char text[MESSAGE_ROOM];
        {
            HOLD(lock);
            if (sent == added)
                continue;
            to = outbox[sent % WAITING].to;
            memcpy(text, outbox[sent % WAITING].text, sizeof text);
        }
        const char *problem = ask(&call, to, "", text, 1000);
        char news[MESSAGE_ROOM];
        if (problem)
            add_text(add_text(news, "That didn't arrive. "), problem);
        remember(to, problem ? FROM_RYGAN : FROM_ME, problem ? news : text);
        let_go(&call);
        HOLD(lock);
        sent++;
    }
}

static void take_all(void) {
    static struct call call;
    for (;; job_sleep(1)) {
        if (!takes)
            continue;
        char number[21], name[NAME_ROOM], news[MESSAGE_ROOM];
        add_number(number, taken.number);
        const char *problem = ask(&call, taken.from, "take ", number, (size_t)disk_sectors * SECTOR);
        if (!problem) {
            download_name(name, "", "", taken.name);
            problem = download_save(name, call.fetch.data + call.fetch.body, call.fetch.size - call.fetch.body);
        }
        if (problem)
            add_text(add_text(news, "The file isn't here. "), problem);
        else
            add_text(add_text(add_text(news, "Saved as "), name), ".");
        remember(taken.from, FROM_RYGAN, news);
        let_go(&call);
        takes = 0;
    }
}

void friends_start(void) {
    char name[SECTOR + 1] = "";
    size_t size;
    if (file_load(NAME_FILE, name, SECTOR, &size) || copy(rygans[0].name, name, SECTOR, RYGAN_NAME) == rygans[0].name) {
        char *end = add_text(rygans[0].name, "RYGAN-");  // and a number that stays the same
        add_number(end, network_number());
    }
    job_start(send_all, NULL);
    job_start(take_all, NULL);
}

void friends_answer(struct connection *c, const char *request) {
    const char *line = line_in(request, "rygan:");
    const uint32_t from = tcp_address(c);
    char text[MESSAGE_ROOM];
    if (!line || !knows(from) || copy(text, line, MESSAGE_ROOM, MESSAGE_ROOM) == text) {
        web_answer_text(c, request, "403 Forbidden", "text/plain", "This is only for other RYGANs.\n");
        return;
    }
    if (!starts(text, "take ")) {
        remember(from, FROM_THEM, text);
        web_answer_text(c, request, "200 OK", "text/plain", "");
        return;
    }
    const char *at = text + 5;
    const uint64_t number = take_number(&at);
    struct offer offer;
    {
        HOLD(lock);
        offer = offers[number % OFFERS];
    }
    if (!number || offer.number != number || offer.to != from || !file_exists(offer.name)) {
        web_answer_text(c, request, "404 Not Found", "text/plain", "That file isn't there any more.\n");
        return;
    }
    editor_save();               // it may be open there
    web_answer_file(c, request, "application/octet-stream", offer.name);
}

static int tell(uint32_t to, const char *text, size_t length) {
    HOLD(lock);
    if (!length || length >= MESSAGE_ROOM || !find(to) || added - sent == WAITING)
        return 0;
    outbox[added % WAITING].to = to;
    copy(outbox[added % WAITING].text, text, length, MESSAGE_ROOM);
    added++;
    return 1;
}

static int hear(struct message *to, uint64_t from) {
    HOLD(lock);
    const uint64_t oldest = said < MESSAGES ? 1 : said - MESSAGES + 1;
    from = from < oldest ? oldest : from;
    if (from > said)
        return 0;
    *to = messages[from % MESSAGES];
    heard = heard < from ? from : heard;
    return 1;
}

static int offer(struct program *p, int number, uint32_t to) {
    if (p->is_hidden || !filer_page || !knows(to) || !program_may_use_file(p))
        return 0;
    filer_ask(number);           // this may tell the program before that it gets nothing, and that can be the same one
    choosing_for[number] = to;
    desktop_files();
    return 1;
}

void friends_get_file(int program, const char *name) {
    const uint32_t to = choosing_for[program];
    choosing_for[program] = 0;
    if (!to || !name)
        return;
    size_t size;
    file_load(name, NULL, 0, &size);
    uint64_t number;
    {
        HOLD(lock);
        number = ++offered;
        offers[number % OFFERS].number = number;
        offers[number % OFFERS].to = to;
        add_text(offers[number % OFFERS].name, name);
    }
    const char *last = name;
    for (const char *c = name; *c; c++)
        last = *c == '/' ? c + 1 : last;
    char text[MESSAGE_ROOM];
    char *end = add_text(add_number(add_text(text, "file "), number), " ");
    end = add_text(add_text(add_number(end, size), " "), last);
    tell(to, text, end - text);
}

void friends_end(int program) {
    if (program >= PROGRAMS || !choosing_for[program])  // without a window, it can't ask for a file
        return;
    filer_ask(-1);
    choosing_for[program] = 0;
}

// Gets the file that this message is about. Returns 0 if there is none, or if another one is still on its way.
static int take(struct program *p, uint64_t number) {
    HOLD(lock);
    const struct message *m = &messages[number % MESSAGES];
    if (takes || !number || m->number != number || m->kind != FROM_THEM || !starts(m->text, "file ") || !program_may_use_file(p))
        return 0;
    const char *at = m->text + 5;
    taken.from = m->address;
    taken.number = take_number(&at);
    take_number(&at);            // its size
    add_text(taken.name, at);
    takes = 1;
    return 1;
}

static void check_memory(struct program *p, uint64_t at, size_t size) {
    if (!program_owns(p, at, size))
        program_end(NOT_ITS_MEMORY);
}

uint64_t friends_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c) {
    if (what == ASK_RYGANS) {
        check_memory(p, a, sizeof rygans);
        HOLD(lock);
        memcpy((void *)a, rygans, sizeof rygans);
        return 1;
    }
    if (what == ASK_TELL) {
        check_memory(p, b, c);
        return tell(a, (const char *)b, c);
    }
    if (what == ASK_HEAR) {
        check_memory(p, a, sizeof(struct message));
        return hear((struct message *)a, b);
    }
    return what == ASK_OFFER ? offer(p, number, a) : take(p, a);
}
