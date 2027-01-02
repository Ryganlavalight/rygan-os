// RYGAN's side of the web browser. The browser itself is a program (browser/), because a web page can have anything in it. If
// one manages to break the browser, it's still walled off from everything else. This gets pages and pictures for it, and
// shows what it draws.
#include "program.h"

#define JOBS 8            // how many things RYGAN gets at the same time, for all browser windows together
#define MOST (8 << 20)    // how many bytes one of them can have, if it doesn't come in parts
#define MOST_SENT 65536   // through a socket at once
#define MOST_WIDE 65536   // no picture for the window can be wider than this, or higher

enum { NOTHING, WANTED, COMING, HERE };
static struct order {
    struct fetch fetch;
    struct wanted wanted;
    struct program *program;
    volatile int state, stop;
} orders[PROGRAMS][FETCHES];

enum { NOBODY_ASKS, ASKING, CHOSEN, REFUSED };
static struct {                  // the file that someone chooses for a page
    volatile int state;
    char name[NAME_ROOM];
} choices[PROGRAMS];

// Whether the order was in this state. If so, it's in the other one now.
static int change(struct order *order, int from, int to) {
    return __atomic_compare_exchange_n(&order->state, &from, to, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static volatile uint64_t save_at;  // when it's time to save the cookies. Some pages change them all the time

// Without this, a page could fill up the disk, or open the Files app again and again.
static int may_use_file(struct program *p) {
    const int may = p->may_use_files > 0;
    p->may_use_files -= may;
    return may;
}

static const char *save(struct program *p, char name[NAME_ROOM], const void *data, size_t size) {
    return may_use_file(p) ? download_save(name, data, size) : "The page wants to save it, but nobody has clicked on anything.\n";
}

static void save_soon(void) { save_at = save_at ? save_at : ticks + 2 * TICKS_PER_SECOND; }

// Gets the next thing that a browser has ordered. Returns 0 if there is none.
static int get_next(int in_parts) {
    for (struct order *order = orders[0]; order < orders[PROGRAMS]; order++)
        if (order->state == WANTED && !order->wanted.in_parts == !in_parts && change(order, WANTED, COMING)) {
            struct fetch *f = &order->fetch;
            if (web_fetch(f) && *f->file) {
                f->problem = save(order->program, f->file, f->data + f->body, f->size - f->body);
                HOLD(f->lock);
                memory_give_back(f->data);
                f->data = NULL;
            }
            if (order->wanted.is_page)
                cookies_save();
            else
                save_soon();
            change(order, COMING, HERE);
            return 1;
        }
    return 0;
}

// What comes in parts can take as long as it wants, so each of those has a job of its own.
static void work_once(void) {
    get_next(1);
    job_end();
}

static void work(void) {
    for (;; job_sleep(1)) {
        while (get_next(0))
            ;
        uint64_t at = save_at;
        if (at && ticks > at && __atomic_compare_exchange_n(&save_at, &at, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            cookies_save();
    }
}

void browser_start(void) {
    static int jobs;
    while (jobs < JOBS && job_start(work, NULL))
        jobs++;
}

static void drop(struct order *order) {
    order->stop = 1;
    if (!change(order, WANTED, NOTHING))
        while (order->state == COMING)  // it notices soon
            job_sleep(1);
    if (order->fetch.data)
        memory_give_back(order->fetch.data);
    if (order->fetch.out)
        memory_give_back(order->fetch.out);
    order->fetch.data = order->fetch.out = NULL;
    if (order->wanted.body)
        memory_give_back((void *)order->wanted.body);
    order->wanted.body = order->wanted.lines = 0;
    order->state = NOTHING;
}

// Lets someone choose a file for a page, or stops that. Returns 0 if the page can't have one.
static int choose(struct program *p, int number, int wants) {
    if (choices[number].state == ASKING)
        filer_ask(-1);
    choices[number].state = NOBODY_ASKS;
    if (!wants || !may_use_file(p))
        return 0;
    for (int i = 0; i < PROGRAMS; i++)  // the Files app can only ask for one of them
        choices[i].state = choices[i].state == ASKING ? REFUSED : choices[i].state;
    choices[number].state = ASKING;
    filer_ask(number);
    desktop_files();
    return 1;
}

void browser_gets_file(int number, const char *name) {
    if (name)
        memcpy(choices[number].name, name, strlen(name) + 1);
    choices[number].state = name ? CHOSEN : REFUSED;
}

void browser_end(int number) {
    choose(NULL, number, 0);
    for (int i = 0; i < FETCHES; i++)
        drop(&orders[number][i]);
    if (!program_is_browser(number))  // it was only there for a picture
        return;
    for (int i = 0; i < PROGRAMS; i++)
        if (i != number && program_is_browser(i))
            return;
    cookies_end();
}

// Copies what the browser wants to have, because it can change its own memory at any time. Returns 0 if there's no memory.
static int take(struct program *p, struct order *order, const struct wanted *from) {
    struct wanted *w = &order->wanted;
    if (!program_owns(p, (uint64_t)from, sizeof *from))
        program_end(NOT_ITS_MEMORY);
    *w = *from;
    const uint64_t body = w->body, lines = w->lines;
    w->body = w->lines = 0;
    w->size = w->is_form ? w->size : 0;
    w->in_parts |= w->is_socket;
    w->address[ADDRESS_ROOM - 1] = w->from[ADDRESS_ROOM - 1] = w->type[sizeof w->type - 1] = w->method[sizeof w->method - 1] = w->file[sizeof w->file - 1] = 0;
    if (w->is_form || w->lines_size) {  // both go into one block of memory, each with a 0 at its end
        if (w->size > FORM_ROOM || w->lines_size > LINES_ROOM || (w->size && !program_owns(p, body, w->size))
            || (w->lines_size && !program_owns(p, lines, w->lines_size)))
            program_end(NOT_ITS_MEMORY);
        uint8_t *copy = memory_take(w->size + w->lines_size + 2);
        if (!copy)
            return 0;
        if (w->size)
            memcpy(copy, (const void *)body, w->size);
        copy[w->size] = 0;
        if (w->lines_size)
            memcpy(copy + w->size + 1, (const void *)lines, w->lines_size);
        copy[w->size + 1 + w->lines_size] = 0;
        w->body = (uint64_t)copy;
        w->lines = (uint64_t)copy + w->size + 1;
    }
    order->fetch = (struct fetch){ .stop = &order->stop, .most = MOST, .wanted = w };
    memcpy(order->fetch.address, w->address, sizeof w->address);
    return 1;
}

static void start(struct program *p, struct order *order, const struct wanted *from) {
    order->stop = 0;
    order->program = p;
    int works = take(p, order, from);
    order->state = works ? WANTED : HERE;
    if (works && order->wanted.in_parts && !job_start(work_once, NULL))
        works = !change(order, WANTED, HERE);
    if (!works)
        order->fetch = (struct fetch){ .problem = "There isn't enough memory for that.\n" };
}

// Tells the browser what became of an order. `to` is where it wants to have what came, or 0.
static int tell(struct program *p, struct order *order, struct fetched *fetched, uint64_t to) {
    struct fetch *f = &order->fetch;
    const int in_parts = f->is_open, is_coming = order->state == COMING && *f->file;
    if (order->state != HERE && !in_parts && !is_coming)
        return 0;
    HOLD(f->lock);
    const char *problem = in_parts || is_coming ? NULL : f->problem;  // what happens after the start is for give_more()
    const size_t size = problem || *f->file ? 0 : in_parts ? f->body : f->size;
    if (!program_owns(p, (uint64_t)fetched, sizeof *fetched) || (to && !program_owns(p, to, size)))
        program_end(NOT_ITS_MEMORY);
    memset(fetched, 0, sizeof *fetched);
    fetched->body = problem ? 0 : f->body;
    fetched->size = *f->file ? f->size - f->body : size;
    memcpy(fetched->address, f->address, sizeof f->address);
    memcpy(fetched->file, f->file, sizeof f->file);
    if (problem)
        memcpy(fetched->problem, problem, strlen(problem));
    if (is_coming)
        return IS_COMING;
    if (to) {
        if (size)
            memcpy((void *)to, f->data, size);
        if (in_parts)
            f->given = size, save_soon();
        else
            drop(order);
    }
    return 1;
}

// Gives the browser what has come since the last part.
static uint64_t give_more(struct program *p, struct order *order, uint64_t to, uint64_t room) {
    struct fetch *f = &order->fetch;
    if (!program_owns(p, to, room))
        program_end(NOT_ITS_MEMORY);
    if (!f->is_open)
        return BROKEN;
    HOLD(f->lock);
    const size_t size = room < f->size - f->given ? room : f->size - f->given;
    memcpy((void *)to, f->data + f->given, size);
    f->given += size;
    return size || order->state != HERE ? size : f->problem ? BROKEN : ALL_HERE;
}

// Takes what goes back through a socket. Returns how much of it there was room for.
static uint64_t send(struct program *p, struct order *order, uint64_t from, uint64_t size) {
    struct fetch *f = &order->fetch;
    size = size < MOST_SENT ? size : MOST_SENT;
    if (!program_owns(p, from, size))
        program_end(NOT_ITS_MEMORY);
    if (!size || f->out || order->state != COMING || !f->is_open || !order->wanted.is_socket)
        return 0;
    uint8_t *copy = memory_take(size);
    if (!copy)
        return 0;
    memcpy(copy, (const void *)from, size);
    f->out_size = size;
    f->out = copy;               // from here on, the other job takes it
    return size;
}

// Puts something that a script has made on the disk.
static void save_made(struct program *p, struct fetched *fetched, uint64_t from, uint64_t size) {
    char name[NAME_ROOM];
    if (!program_owns(p, (uint64_t)fetched, sizeof *fetched) || !program_owns(p, from, size))
        program_end(NOT_ITS_MEMORY);
    fetched->file[sizeof fetched->file - 1] = 0;
    download_name(name, "", "", fetched->file);
    const char *problem = save(p, name, (const void *)from, size);
    memset(fetched, 0, sizeof *fetched);
    memcpy(fetched->file, name, sizeof name);
    if (problem)
        memcpy(fetched->problem, problem, strlen(problem));
}

static void open_window(struct program *p, struct fetched *fetched) {
    if (!program_owns(p, (uint64_t)fetched, sizeof *fetched))
        program_end(NOT_ITS_MEMORY);
    char address[WORDS_ROOM - 1];
    size_t length = 0;
    while (length < sizeof address - 1 && fetched->address[length])
        length++;
    memcpy(address, fetched->address, length);
    address[length] = 0;
    // shortcut: longer addresses can't be opened like that, until a website needs one.
    const char *problem = fetched->address[length] ? "The page wants to open a window with an address that's too long.\n"
        : may_use_file(p) ? program_browse(address) : "The page wants to open a window, but nobody has clicked on anything.\n";
    memset(fetched, 0, sizeof *fetched);
    if (problem)
        memcpy(fetched->problem, problem, strlen(problem));
}

// Gives the browser the file that someone has chosen. It doesn't get to know the folder.
static uint64_t give_file(struct program *p, int number, struct fetched *fetched, uint64_t to, uint64_t room) {
    if (!program_owns(p, (uint64_t)fetched, sizeof *fetched) || (to && !program_owns(p, to, room)))
        program_end(NOT_ITS_MEMORY);
    if (choices[number].state != CHOSEN)
        return choices[number].state == ASKING ? 0 : NOTHING_CHOSEN;
    const char *name = choices[number].name, *problem;
    size_t size, start = strlen(name);
    while (start && name[start - 1] != '/')
        start--;
    problem = file_load(name, (void *)to, to ? room : 0, &size);  // without room for it, that only finds out the size
    memset(fetched, 0, sizeof *fetched);
    fetched->size = size;
    memcpy(fetched->file, name + start, strlen(name + start));
    if (to && problem)
        memcpy(fetched->problem, problem, strlen(problem));
    if (to)
        choices[number].state = NOBODY_ASKS;
    return 1;
}

// What websites want to have remembered. `a` is where the address of the page is, and the text is at b, with room for c.
static uint64_t remember(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c) {
    static char addresses[PROGRAMS][ADDRESS_ROOM];
    char *address = addresses[number];
    if (!program_owns(p, a, ADDRESS_ROOM) || (c && !program_owns(p, b, c)) || c > KEPT_ROOM)
        program_end(NOT_ITS_MEMORY);
    memcpy(address, (const void *)a, ADDRESS_ROOM);
    address[ADDRESS_ROOM - 1] = 0;
    if (what == ASK_COOKIES)
        return cookies_show((char *)b, c, address);
    if (what == ASK_KEPT)
        return website_kept(address, (char *)b, c);
    if (what == ASK_KEEP) {
        website_keep(address, (const char *)b, c);
        return 0;
    }
    char *text = memory_take(c + 1);
    if (!text)
        return 0;
    memcpy(text, (const void *)b, c);
    text[c] = 0;
    cookies_set(text, address);
    memory_give_back(text);
    save_at = save_at ? save_at : ticks + 2 * TICKS_PER_SECOND;
    return 0;
}

uint64_t browser_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c) {
    struct order *order = &orders[number][a % FETCHES];
    switch (what) {
    case ASK_NAME:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        program_title(p, (const char *)a, b);
        break;
    case ASK_DRAW:
        if ((uint32_t)b > MOST_WIDE || b >> 32 > MOST_WIDE || !program_owns(p, a, (b >> 32) * (uint32_t)b * sizeof(uint32_t)))
            program_end(NOT_ITS_MEMORY);
        if (p->is_painter)
            settings_get_picture((const uint32_t *)a, (uint32_t)b, b >> 32);
        else if ((uint32_t)c + (c >> 32) <= b >> 32)
            text_picture(p->text, (const uint32_t *)a, (uint32_t)b, b >> 32, (uint32_t)c, c >> 32);
        break;
    case ASK_FETCH:
        drop(order);
        if (b)
            start(p, order, (const struct wanted *)b);
        break;
    case ASK_COPY:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        clipboard_set((const char *)a, b);
        break;
    case ASK_PASTE:
        if (!p->may_paste)
            break;
        p->may_paste = 0;
        b = b < clipboard_length ? b : clipboard_length;
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        memcpy((void *)a, clipboard, b);
        return b;
    case ASK_FETCHED:
        return tell(p, order, (struct fetched *)b, c);
    case ASK_MORE:
        return give_more(p, order, b, c);
    case ASK_SEND:
        return send(p, order, b, c);
    case ASK_SAVE:
        save_made(p, (struct fetched *)a, b, c);
        break;
    case ASK_OPEN:
        open_window(p, (struct fetched *)a);
        break;
    case ASK_CHOOSE:
        return choose(p, number, a != 0);
    case ASK_CHOSEN:
        return give_file(p, number, (struct fetched *)a, b, c);
    case ASK_COOKIES: case ASK_COOKIE: case ASK_KEPT: case ASK_KEEP:
        return remember(p, number, what, a, b, c);
    default:
        program_end(UNKNOWN_WISH);
    }
    return 0;
}
