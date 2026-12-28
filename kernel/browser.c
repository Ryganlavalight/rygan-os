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
    volatile int state, stop;
} orders[PROGRAMS][FETCHES];

// Whether the order was in this state. If so, it's in the other one now.
static int change(struct order *order, int from, int to) {
    return __atomic_compare_exchange_n(&order->state, &from, to, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static void work(void) {
    for (;; job_sleep(1))
        for (struct order *order = orders[0]; order < orders[PROGRAMS]; order++)
            if (change(order, WANTED, COMING)) {
                web_fetch(&order->fetch);
                change(order, COMING, HERE);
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
    order->state = NOTHING;
}

void browser_end(int number) {
    for (int i = 0; i < FETCHES; i++)
        drop(&orders[number][i]);
}

static void set_name(struct program *p, const char *name, size_t length) {
    length = length < sizeof p->title ? length : sizeof p->title - 1;
    uint64_t flags = interrupts_off();
    memset(p->title, 0, sizeof p->title);
    memcpy(p->title, name, length);
    p->text->changed = 1;
    interrupts_restore(flags);
    print_log(p->title);  // the tests want to know which page it is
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

uint64_t browser_asks(struct program *p, int number, uint64_t what, uint64_t a, uint64_t b, uint64_t c) {
    struct order *order = &orders[number][a % FETCHES];
    switch (what) {
    case ASK_NAME:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        set_name(p, (const char *)a, b);
        break;
    case ASK_DRAW:
        if (b > MOST_WIDE || c > MOST_WIDE || !program_owns(p, a, b * c * sizeof(uint32_t)))
            program_end(NOT_ITS_MEMORY);
        text_picture(p->text, (const uint32_t *)a, b, c);
        break;
    case ASK_FETCH:
        if (c >= ADDRESS_ROOM || (c && !program_owns(p, b, c)))
            program_end(NOT_ITS_MEMORY);
        drop(order);
        if (!c)
            break;
        memset(order, 0, sizeof *order);
        order->fetch.stop = &order->stop;
        order->fetch.most = MOST;
        order->fetch.may_pack = 1;
        memcpy(order->fetch.address, (const void *)b, c);
        order->state = WANTED;
        break;
    case ASK_COPY:
        if (!program_owns(p, a, b))
            program_end(NOT_ITS_MEMORY);
        clipboard_set((const char *)a, b);
        break;
    case ASK_FETCHED:
        return tell(p, order, (struct fetched *)b, c);
    }
    return 0;
}
