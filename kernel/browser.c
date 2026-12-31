// RYGAN's side of the web browser. The browser itself is a program (browser/), because a web page can have anything in it. If
// one manages to break the browser, it's still walled off from everything else. This gets pages and pictures for it, and
// shows what it draws.
#include "program.h"

#define JOBS 8            // how many things RYGAN gets at the same time, for all browser windows together
#define MOST (8 << 20)    // how many bytes one of them can have
#define MOST_WIDE 65536   // no picture for the window can be wider than this, or higher

enum { NOTHING, WANTED, COMING, HERE };
static struct order {
    struct fetch fetch;
    struct wanted wanted;
    volatile int state, stop;
} orders[PROGRAMS][FETCHES];

// Whether the order was in this state. If so, it's in the other one now.
static int change(struct order *order, int from, int to) {
    return __atomic_compare_exchange_n(&order->state, &from, to, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static volatile uint64_t save_at;  // when it's time to save the cookies. Some pages change them all the time

static void work(void) {
    for (;; job_sleep(1)) {
        for (struct order *order = orders[0]; order < orders[PROGRAMS]; order++)
            if (change(order, WANTED, COMING)) {
                web_fetch(&order->fetch);
                if (order->wanted.is_page)
                    cookies_save();
                else
                    save_at = save_at ? save_at : ticks + 2 * TICKS_PER_SECOND;
                change(order, COMING, HERE);
            }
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
    order->fetch.data = NULL;
    if (order->wanted.body)
        memory_give_back((void *)order->wanted.body);
    order->wanted.body = order->wanted.lines = 0;
    order->state = NOTHING;
}

void browser_end(int number) {
    for (int i = 0; i < FETCHES; i++)
        drop(&orders[number][i]);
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
    w->address[ADDRESS_ROOM - 1] = w->from[ADDRESS_ROOM - 1] = w->type[sizeof w->type - 1] = w->method[sizeof w->method - 1] = 0;
    if (w->is_form || w->lines_size) {  // both go into one block of memory, each with a 0 at its end
        if (w->size > FORM_ROOM || w->lines_size > LINES_ROOM || (w->size && !program_owns(p, body, w->size))
            || (w->lines_size && !program_owns(p, lines, w->lines_size)))
            program_end(NOT_ITS_MEMORY);
        uint8_t *copy = memory_take(w->size + w->lines_size + 2);
        if (!copy)
            return 0;
        memcpy(copy, (const void *)body, w->size);
        copy[w->size] = 0;
        memcpy(copy + w->size + 1, (const void *)lines, w->lines_size);
        copy[w->size + 1 + w->lines_size] = 0;
        w->body = (uint64_t)copy;
        w->lines = (uint64_t)copy + w->size + 1;
    }
    order->fetch = (struct fetch){ .stop = &order->stop, .most = MOST, .wanted = w };
    memcpy(order->fetch.address, w->address, sizeof w->address);
    return 1;
}

// Tells the browser what became of an order. `to` is where it wants to have what came, or 0.
static int tell(struct program *p, struct order *order, struct fetched *fetched, uint64_t to) {
    if (order->state != HERE)
        return 0;
    const struct fetch *f = &order->fetch;
    const size_t size = f->problem ? 0 : f->size;
    if (!program_owns(p, (uint64_t)fetched, sizeof *fetched) || (to && !program_owns(p, to, size)))
        program_end(NOT_ITS_MEMORY);
    memset(fetched, 0, sizeof *fetched);
    fetched->body = f->problem ? 0 : f->body;
    fetched->size = size;
    memcpy(fetched->address, f->address, sizeof f->address);
    if (f->problem)
        memcpy(fetched->problem, f->problem, strlen(f->problem));
    if (to) {
        memcpy((void *)to, f->data, size);
        drop(order);
    }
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
        if (b > MOST_WIDE || c > MOST_WIDE || !program_owns(p, a, b * c * sizeof(uint32_t)))
            program_end(NOT_ITS_MEMORY);
        text_picture(p->text, (const uint32_t *)a, b, c);
        break;
    case ASK_FETCH:
        drop(order);
        if (!b)
            break;
        order->stop = 0;
        order->state = take(p, order, (const struct wanted *)b) ? WANTED : HERE;
        if (order->state == HERE)
            order->fetch = (struct fetch){ .problem = "There isn't enough memory for that.\n" };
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
    case ASK_COOKIES: case ASK_COOKIE: case ASK_KEPT: case ASK_KEEP:
        return remember(p, number, what, a, b, c);
    }
    return 0;
}
