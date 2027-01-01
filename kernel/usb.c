// USB, for keyboards and mice. In the PCs of the last 12 years or so, the ports belong to a kind of controller that's called xHCI.
// It works with rings in the memory: RYGAN writes orders into some of them, and the controller writes what has happened into
// another one. A job looks at that 100 times a second.
// shortcut: older PCs only have other kinds of controllers. Add EHCI if RYGAN ever has to run on one of those
#include "kernel.h"

#define CONTROLLER    0x0c0330    // how one introduces itself on the PCI bus,
#define OLD_ONE       0x0c0320    // and how the kind before it does
#define CONTROLLERS   8
#define INTEL         0x8086

// A controller's registers, from its place in the memory on.
#define SIZES         0x04        // how many devices it can have, and how many ports
#define MORE_SIZES    0x08        // how much memory it wants for itself
#define ABILITIES     0x10
#define BELLS         0x14        // where this part starts: writing there says that there's a new order
#define NEWS          0x18        // and this one, for the ring with the news
// The next ones start where the first byte says.
#define COMMAND       0x00
#define   RUN         1
#define   RESET       2
#define STATE         0x04
#define   STOPPED     1
#define   NOT_READY   0x800
#define ORDERS_PLACE  0x18
#define DEVICES_PLACE 0x30
#define DEVICES       0x38        // how many we want to have
#define PORTS         0x400       // 16 bytes for each
#define   CONNECTED   1           // a device is there
#define   ENABLED     2
#define   RESETTING   0x10
#define   POWER       0x200
#define   SPEED       10          // from this bit on
#define   CAME_OR_WENT 0x20000
#define   CHANGES     0xfe0000    // all the bits for changes. Writing a 1 clears them, and it also clears ENABLED,
#define   KEEP        0x0e00c200  // so only these may stay as they are in what we write
// And these are for the ring with the news.
#define NEWS_COUNT    0x28
#define NEWS_LIST     0x30
#define NEWS_NEXT     0x38

// What's in the rings. `kind` says what an order is, from bit 10 on.
struct order {
    uint64_t what;
    uint32_t size, kind;
};
#define KIND(number)  ((uint32_t)(number) << 10)
enum { TAKE_IN = 1, SETUP, DATA, STATUS, GO_BACK = 6, NEW_DEVICE = 9, FORGET_DEVICE, GIVE_ADDRESS, SET_UP, CHECK, UNBLOCK, STOP,
       GO_ON_AT, TRANSFER_DONE = 32, ORDER_DONE };
#define TURN          1           // new orders have this bit in the first round through the ring, old ones in the next, and so on
#define TELL          0x20        // when it's done, we want to know
#define WORKED        1           // the results: everything is fine,
#define SHORTER       13          // here it's fine, too, but it was less than there's room for,
#define WAS_STOPPED   26          // and from this one on, we have stopped it ourselves

#define ORDERS        240         // in a ring. After them comes one that leads back to the start
#define PLACES        16          // so many packets of an input can wait until we look
#define ROOM          1024        // for each of them
#define INPUTS        4           // that a device can have
#define DEPTH         5           // so many hubs can be one behind the other

enum { FULL = 1, LOW, HIGH, SUPER };  // the speeds

struct ring {
    volatile struct order *orders;
    uint32_t next, turn;
};

struct field {                    // a number in what a mouse sends
    uint16_t at;                  // its first bit
    uint8_t bits;                 // how many it has, or 0 if there is no such number
    uint8_t report;               // some mice send several kinds of reports, and each starts with its number
    int least, most;
};

// Something that a device tells by itself: a key, a move of the mouse, or that something is new at a hub.
struct input {
    enum { NOTHING, KEYBOARD, MOUSE, HUB } kind;
    uint8_t number, interface, interval;
    uint8_t is_simple;            // it's a mouse that also knows a simple format
    uint16_t packet, size;        // the most that comes at once, and the most that belongs together
    uint16_t description;         // how long the description is that says what's in there
    int is_stuck, failures;
    struct ring ring;
    uint8_t *data;
    uint8_t keys[8];              // the last report of a keyboard
    struct field x, y, button, wheel;
    int is_absolute, has_numbers, is_down;
};

struct device {
    struct controller *controller;
    struct device *hub;           // what it's plugged into, or NULL for the PC itself
    uint8_t slot, port, depth, speed;  // the slot is its number for the controller
    uint8_t first_port;           // the port of the PC that leads to it
    uint8_t slow_hub, slow_port;  // if it's slower than a fast hub on the way, that hub translates at this port
    uint32_t way;                 // the numbers of the hubs' ports on the way to it, 4 bits for each
    volatile int result;          // of the last order for it
    uint8_t *context, *page;      // what the controller keeps about it, and room for what it answers
    struct ring ring;
    int last;                     // the highest number of an input
    struct input inputs[INPUTS];
    uint8_t ports;                // if it's a hub
    uint32_t news;                // a bit for each of them that we have to look at
    struct item_of_usb {
        uint16_t maker, product;  // their numbers
        int kinds;                // what RYGAN uses it for: a bit for each kind of input
        char name[48];
    } item;
};

static struct controller {
    volatile uint8_t *registers, *main, *news_registers;
    volatile uint32_t *bells;
    int ports, works;
    uint32_t context_size;
    volatile uint64_t *contexts;  // where that is for each device
    struct ring orders;
    volatile struct order *news;
    uint32_t next, turn;          // in the news
    volatile int result, slot;    // of the last order
    struct device *devices[256];
    uint8_t is_tried[256];        // whether we've dealt with what's at this port
} controllers[CONTROLLERS];
static int count;

static uint64_t place_of(const volatile void *what) {
    return (const volatile uint8_t *)what - memory_window;
}

static volatile uint32_t *at(volatile uint8_t *registers, uint32_t which) {
    return (volatile uint32_t *)(registers + which);
}

static void put64(volatile uint8_t *registers, uint32_t which, uint64_t value) {
    *at(registers, which) = value;
    *at(registers, which + 4) = value >> 32;
}

// The codes that old keyboards send, in the order of the numbers that USB gives the keys. TWO means that another byte comes first.
#define TWO 0x80
static const uint8_t codes[] = {
    0, 0, 0, 0, 0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19,  // from a on
    0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11,                  // q to z, 1 to 0
    0x1c, 0x01, 0x0e, 0x0f, 0x39, 0x0c, 0x0d, 0x1a, 0x1b, 0x2b, 0x2b, 0x27, 0x28, 0x29, 0x33, 0x34, 0x35, 0x3a,  // Enter to Caps Lock
    0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58, TWO | 0x37, 0x46, 0,                 // F1 to Pause
    TWO | 0x52, TWO | 0x47, TWO | 0x49, TWO | 0x53, TWO | 0x4f, TWO | 0x51, TWO | 0x4d, TWO | 0x4b, TWO | 0x50, TWO | 0x48,
    0x45, TWO | 0x35, 0x37, 0x4a, 0x4e, TWO | 0x1c, 0x4f, 0x50, 0x51, 0x4b, 0x4c, 0x4d, 0x47, 0x48, 0x49, 0x52, 0x53,  // numbers
};
static const uint8_t held_codes[8] = { 0x1d, 0x2a, 0x38, 0, TWO | 0x1d, 0x36, TWO | 0x38, 0 };  // Ctrl, Shift, Alt, Windows

static uint8_t repeated;          // the code of the key that's held down,
static uint64_t repeat_at;        // and when it counts again

static void press(uint8_t code, int is_down) {
    const uint64_t flags = interrupts_off();
    if (code & TWO)
        keyboard_code(0xe0);
    if (code)
        keyboard_code((code & ~TWO) | (is_down ? 0 : 0x80));
    interrupts_restore(flags);
}

static int has(const uint8_t keys[8], uint8_t key) {
    for (int i = 2; i < 8; i++)
        if (keys[i] == key)
            return 1;
    return 0;
}

// A keyboard tells which keys are down now: a byte with a bit for each of those in held_codes, one that means nothing, and the
// numbers of up to 6 others.
static void take_keys(struct input *input, const uint8_t *data, size_t size) {
    uint8_t keys[8] = { 0 };
    memcpy(keys, data, size < sizeof keys ? size : sizeof keys);
    for (int i = 0; i < 8; i++)
        if ((keys[0] ^ input->keys[0]) >> i & 1)
            press(held_codes[i], keys[0] >> i & 1);
    if (keys[2] == 1)  // there are too many for it, so nothing changes until someone lets go
        memcpy(keys + 2, input->keys + 2, 6);
    for (int i = 2; i < 8; i++) {
        const uint8_t old = input->keys[i] < sizeof codes ? codes[input->keys[i]] : 0;
        if (old && !has(keys, input->keys[i])) {
            press(old, 0);
            repeated = repeated == old ? 0 : repeated;
        }
    }
    for (int i = 2; i < 8; i++) {
        const uint8_t new = keys[i] < sizeof codes ? codes[keys[i]] : 0;
        if (new && !has(input->keys, keys[i])) {
            press(new, 1);
            repeated = new;
            repeat_at = ticks + TICKS_PER_SECOND / 2;
        }
    }
    memcpy(input->keys, keys, sizeof keys);
}

// A mouse describes what it sends in a list of items. Each one starts with a byte that says what it is and how long its value is.
// Most of them change a rule for those that come later. Returns whether it's really a mouse.
static int read_description(struct input *input, const uint8_t *data, size_t size) {
    enum { INPUT = 0x80, COLLECTION = 0xa0, END = 0xc0, PAGE_OF = 0x04, LEAST = 0x14, MOST = 0x24, BITS = 0x74, REPORT = 0x84,
           COUNT = 0x94, PUSH = 0xa4, POP = 0xb4, USAGE = 0x08, FIRST = 0x18, LAST = 0x28 };
    enum { A_POINTER = 0x10001, A_MOUSE, X = 0x10030, Y, WHEEL = 0x10038, BUTTON = 0x90001 };
    struct rules {
        uint32_t page, bits, count;
        int least, most;
        uint8_t report;
    } now = { 0 }, kept[4];
    struct { uint32_t first, last; } usages[16];  // what the next numbers mean
    static uint16_t used[256];  // how many bits the reports with this number have so far
    int kept_count = 0, usage_count = 0, level = 0, mouse_level = 0;
    uint32_t longest = 0;
    memset(used, 0, sizeof used);
    for (size_t at = 0; at < size;) {
        const uint8_t item = data[at++], length = (item & 3) == 3 ? 4 : item & 3;
        uint32_t value = 0;
        for (int i = 0; i < length && at < size; i++)
            value |= (uint32_t)data[at++] << 8 * i;
        const int number = length == 1 ? (int8_t)value : length == 2 ? (int16_t)value : (int)value;
        const uint32_t usage = length == 4 ? value : now.page << 16 | value;
        switch (item & 0xfc) {
        case PAGE_OF: now.page = value; break;
        case LEAST: now.least = number; break;
        case MOST: now.most = now.least < 0 ? number : (int)value; break;
        case BITS: now.bits = value & 0xff; break;
        case COUNT: now.count = value & 0xfff; break;
        case REPORT:
            input->has_numbers = 1;
            now.report = value;
            if (!used[now.report])
                used[now.report] = 8;
            break;
        case PUSH:
            if (kept_count < 4)
                kept[kept_count++] = now;
            break;
        case POP:
            if (kept_count)
                now = kept[--kept_count];
            break;
        case USAGE: case FIRST:
            if (usage_count < 16) {
                usages[usage_count].first = usages[usage_count].last = usage;
                usage_count++;
            }
            break;
        case LAST:
            if (usage_count)
                usages[usage_count - 1].last = usage;
            break;
        case COLLECTION:
            level++;
            if (!mouse_level && usage_count && (usages[0].first == A_MOUSE || usages[0].first == A_POINTER))
                mouse_level = level;
            break;
        case END:
            if (level-- == mouse_level)
                mouse_level = 0;
            break;
        case INPUT:
            for (uint32_t i = 0, which = 0, step = 0; i < now.count; i++) {
                const uint32_t what = usage_count ? usages[which].first + step : 0;
                struct field *field = what == X ? &input->x : what == Y ? &input->y : what == WHEEL ? &input->wheel
                    : what == BUTTON ? &input->button : NULL;
                // The lowest bits say: it means nothing, it's a number of its own and not one from a list, and it's a distance.
                if (mouse_level && field && !field->bits && (value & 3) == 2 && now.bits && now.bits <= 32) {
                    *field = (struct field){ used[now.report], now.bits, now.report, now.least, now.most };
                    if (what == X)
                        input->is_absolute = !(value & 4);
                }
                used[now.report] += now.bits;
                if (usage_count && what < usages[which].last) {
                    step++;
                } else if ((int)which + 1 < usage_count) {
                    which++;
                    step = 0;
                }
            }
            longest = used[now.report] > longest ? used[now.report] : longest;
            break;
        }
        if (!(item & 0x0c))  // it was one that uses the rules, so what the numbers mean has to come anew
            usage_count = 0;
    }
    while (input->size * 8u < longest && input->size + input->packet <= ROOM)
        input->size += input->packet;
    return input->x.bits && input->y.bits && (!input->is_absolute || (input->x.most > input->x.least && input->y.most > input->y.least));
}

static int number_in(const struct input *input, const struct field *field, const uint8_t *data, size_t size, int *number) {
    if (!field->bits || field->at + field->bits > size * 8 || (input->has_numbers && data[0] != field->report))
        return 0;
    uint32_t value = 0;
    for (uint32_t i = 0; i < field->bits; i++)
        value |= (uint32_t)(data[(field->at + i) / 8] >> (field->at + i) % 8 & 1) << i;
    if (field->least < 0 && field->bits < 32 && value >> (field->bits - 1))
        value |= -1u << field->bits;
    *number = value;
    return 1;
}

static uint32_t scale(const struct field *field, int number) {
    number = number < field->least ? field->least : number > field->most ? field->most : number;
    return (uint64_t)((int64_t)number - field->least) * 65535 / ((int64_t)field->most - field->least);
}

static void take_move(struct input *input, const uint8_t *data, size_t size) {
    int x = 0, y = 0, wheel = 0;
    const int has_button = number_in(input, &input->button, data, size, &input->is_down);
    const int has_wheel = number_in(input, &input->wheel, data, size, &wheel);
    const int has_place = number_in(input, &input->x, data, size, &x) && number_in(input, &input->y, data, size, &y);
    if (input->is_absolute && has_place)
        mouse_placed(scale(&input->x, x), scale(&input->y, y), input->is_down, -wheel);
    else if (!input->is_absolute && (has_button || has_wheel || has_place))
        mouse_moved(x, y, input->is_down, -wheel);
}

static int ring_start(struct ring *ring) {
    ring->orders = memory_take(PAGE);
    ring->next = 0;
    ring->turn = TURN;
    return ring->orders != NULL;
}

static void write_order(volatile struct order *order, uint64_t what, uint32_t size, uint32_t kind) {
    order->what = what;
    order->size = size;
    order->kind = kind;  // that's the last part, because from then on, the controller may take the order
}

static void add(struct ring *ring, uint64_t what, uint32_t size, uint32_t kind) {
    write_order(&ring->orders[ring->next], what, size, kind | ring->turn);
    if (++ring->next < ORDERS)
        return;
    write_order(&ring->orders[ORDERS], place_of(ring->orders), 0, KIND(GO_BACK) | 2 | ring->turn);
    ring->next = 0;
    ring->turn ^= TURN;
}

// Gives the controller places for the next packets of an input.
static void wait_for_input(struct device *d, struct input *input, int places) {
    while (places--)
        add(&input->ring, place_of(input->data + input->ring.next % PLACES * ROOM), input->size, KIND(TAKE_IN) | TELL);
    d->controller->bells[d->slot] = input->number;
}

static void input_done(struct device *d, struct input *input, uint32_t result, uint32_t left, uint64_t order) {
    if (result >= WAS_STOPPED)
        return;
    if (result != WORKED && result != SHORTER) {
        input->is_stuck = 1;  // look_after() sees to it
        return;
    }
    const uint32_t which = (order - place_of(input->ring.orders)) / sizeof(struct order) % PLACES;
    const uint8_t *data = input->data + which * ROOM;
    const size_t size = left < input->size ? input->size - left : 0;
    input->failures = 0;
    if (input->kind == KEYBOARD && size)
        take_keys(input, data, size);
    if (input->kind == MOUSE && size)
        take_move(input, data, size);
    if (input->kind == HUB && size)
        d->news |= data[0] | (size > 1 ? data[1] << 8 : 0);
    wait_for_input(d, input, 1);
}

static void take_news(struct controller *c) {
    const uint32_t before = c->next;
    while ((c->news[c->next].kind & TURN) == c->turn) {
        volatile struct order *news = &c->news[c->next];
        const uint32_t kind = news->kind, result = news->size >> 24, slot = kind >> 24, number = kind >> 16 & 31;
        struct device *d = c->devices[slot];
        if ((kind >> 10 & 63) == ORDER_DONE) {
            c->slot = slot;
            c->result = result;
        } else if ((kind >> 10 & 63) == TRANSFER_DONE && d && number == 1) {
            d->result = result;
        } else if ((kind >> 10 & 63) == TRANSFER_DONE && d) {
            for (struct input *input = d->inputs; input < d->inputs + INPUTS; input++)
                if (input->kind && input->number == number)
                    input_done(d, input, result, news->size & 0xffffff, news->what);
        }
        c->next = (c->next + 1) % (PAGE / sizeof *news);
        c->turn ^= !c->next;
    }
    if (c->next != before)
        put64(c->news_registers, NEWS_NEXT, place_of(&c->news[c->next]) | 8);
}

// What can't wait, no matter what else this does at the moment.
static void look(void) {
    for (struct controller *c = controllers; c < controllers + count; c++)
        if (c->works)
            take_news(c);
    if (repeated && ticks >= repeat_at) {
        press(repeated, 1);
        repeat_at = ticks + TICKS_PER_SECOND / 30;
    }
}

static void rest(uint64_t count) {
    for (const uint64_t end = ticks + count; ticks < end; look())
        job_sleep(1);
}

static int wait_until(volatile uint32_t *which, uint32_t mask, uint32_t value) {  // 0 if that takes too long
    for (const uint64_t end = ticks + 2 * TICKS_PER_SECOND; (*which & mask) != value; rest(1))
        if (ticks > end)
            return 0;
    return 1;
}

// Waits for the result of an order. Most take only a moment, so it's too early to sleep at first.
static int wait_for(const struct controller *c, const volatile int *result) {
    const uint64_t end = ticks + 5 * TICKS_PER_SECOND;
    for (int tries = 0; !*result && ticks < end && c->works; tries++) {
        look();
        if (!*result && tries > 1000)
            job_sleep(1);
    }
    return *result;
}

// Gives the controller itself an order. Returns whether it worked.
static int order(struct controller *c, uint64_t what, uint32_t kind) {
    if (!c->works)
        return 0;
    c->result = 0;
    add(&c->orders, what, 0, kind);
    c->bells[0] = 0;
    if (!wait_for(c, &c->result))
        c->works = 0;  // it doesn't answer any more
    return c->result == WORKED;
}

// After a problem, no more orders for this part of a device are carried out until someone says where to go on. At most one of the
// first two works, because it may be still waiting, or it may have given up.
static int unblock(struct device *d, uint32_t number, struct ring *ring) {
    const uint32_t where = (uint32_t)d->slot << 24 | number << 16;
    order(d->controller, 0, KIND(STOP) | where);
    order(d->controller, 0, KIND(UNBLOCK) | where);
    return order(d->controller, place_of(&ring->orders[ring->next]) | ring->turn, KIND(GO_ON_AT) | where);
}

// Asks a device for something or tells it something, in the format that all of them know. What it is about is in the lowest bits of
// `who`. The answer is in d->page. Returns whether it worked.
enum { GET_STATUS, CLEAR_FEATURE, SET_FEATURE = 3, GET_DESCRIPTION = 6, SET_CONFIGURATION = 9, SET_LIGHTS = 9, SET_IDLE, SET_PROTOCOL };
#define ANSWER     0x80
#define INTERFACE  1              // a part of the device that does one thing
#define INPUT_OF   2
#define PORT       3
#define SPECIAL    0x20           // only devices of this kind know it
static int ask(struct device *d, uint8_t who, uint8_t request, uint16_t value, uint16_t index, uint16_t size) {
    const int is_answer = who & ANSWER;
    int result = 1;
    for (int tries = 0; result && tries < 3; tries++) {  // some devices need several tries. Without any result, there is no point
        add(&d->ring, who | request << 8 | (uint32_t)value << 16 | (uint64_t)index << 32 | (uint64_t)size << 48, 8,
            KIND(SETUP) | 0x40 | (!size ? 0 : is_answer ? 3 : 2) << 16);
        if (size) {
            memset(d->page, 0, size);
            add(&d->ring, place_of(d->page), size, KIND(DATA) | (is_answer ? 1 << 16 : 0));
        }
        d->result = 0;
        add(&d->ring, 0, 0, KIND(STATUS) | TELL | (is_answer && size ? 0 : 1 << 16));
        d->controller->bells[d->slot] = 1;
        result = wait_for(d->controller, &d->result);
        if (result == WORKED)
            return 1;
        unblock(d, 1, &d->ring);
    }
    return 0;
}

// What the controller wants to know about a device comes in parts of the same size: what's new, the device itself, and then what
// it can send and get, in the order of their numbers.
static uint32_t *context_part(const struct device *d, uint8_t *context, int which) {
    return (uint32_t *)(context + which * d->controller->context_size);
}

static uint8_t *context_start(const struct device *d, uint32_t new) {
    uint8_t *context = memory_take(PAGE);
    if (!context)
        return NULL;
    context_part(d, context, 0)[1] = new;
    uint32_t *part = context_part(d, context, 1);
    part[0] = d->way | (uint32_t)d->speed << 20 | (d->ports ? 1u << 26 : 0) | (uint32_t)d->last << 27;
    part[1] = (uint32_t)d->first_port << 16 | (uint32_t)d->ports << 24;
    part[2] = d->slow_hub | (uint32_t)d->slow_port << 8 | (d->ports && d->speed == HIGH ? 3 << 16 : 0);
    return context;
}

static void context_add(const struct device *d, uint8_t *context, int number, uint32_t kind, uint32_t packet, uint32_t interval,
                        const struct ring *ring) {
    uint32_t *part = context_part(d, context, number + 1);
    const uint64_t start = place_of(&ring->orders[ring->next]) | ring->turn;
    part[0] = interval << 16;
    part[1] = 3 << 1 | kind << 3 | packet << 16;  // it tries everything 3 times
    part[2] = start;
    part[3] = start >> 32;
    part[4] = packet | packet << 16;
}

static int context_send(const struct device *d, uint8_t *context, int kind) {
    const int works = order(d->controller, place_of(context), KIND(kind) | (uint32_t)d->slot << 24);
    memory_give_back(context);
    return works;
}

static struct device *device_at(struct controller *c, const struct device *hub, int port) {
    for (int i = 1; i < 256; i++)
        if (c->devices[i] && c->devices[i]->hub == hub && c->devices[i]->port == port)
            return c->devices[i];
    return NULL;
}

static void give_back(volatile void *block) {
    if (block)
        memory_give_back((void *)block);
}

// It's gone, or it doesn't work. If it was a hub, everything behind it is gone, too.
static void forget(struct device *d) {
    struct controller *c = d->controller;
    for (int i = 1; i < 256 && d->slot; i++)
        if (c->devices[i] && c->devices[i]->hub == d)
            forget(c->devices[i]);
    for (struct input *input = d->inputs; input < d->inputs + INPUTS; input++)
        if (input->kind == KEYBOARD)
            take_keys(input, NULL, 0);  // nobody can let go of its keys any more
    const int may_give_back = !d->slot || order(c, 0, KIND(FORGET_DEVICE) | (uint32_t)d->slot << 24);
    c->devices[d->slot] = NULL;
    if (!may_give_back)
        return;  // the controller may still write there
    c->contexts[d->slot] = d->slot ? 0 : c->contexts[0];
    for (struct input *input = d->inputs; input < d->inputs + INPUTS; input++) {
        give_back(input->ring.orders);
        give_back(input->data);
    }
    give_back(d->ring.orders);
    give_back(d->context);
    give_back(d->page);
    give_back(d);
}

// The numbers in the next ones are from the USB standard.
#define CONTROL   4
#define TELLS     7

static int give_address(struct device *d) {
    const uint32_t size = d->speed >= SUPER ? 512 : d->speed == HIGH ? 64 : 8;
    uint8_t *context = context_start(d, 3);
    if (!context)
        return 0;
    context_add(d, context, 1, CONTROL, size, 0, &d->ring);
    if (!context_send(d, context, GIVE_ADDRESS))
        return 0;
    rest(2);
    if (!ask(d, ANSWER, GET_DESCRIPTION, 0x100, 0, 8))
        return 0;
    if (d->speed >= SUPER || d->page[7] == size)
        return 1;
    context = context_start(d, 2);  // it takes more at once than we thought
    if (!context)
        return 0;
    context_add(d, context, 1, CONTROL, d->page[7], 0, &d->ring);
    return context_send(d, context, CHECK);
}

// How often the controller asks for news: every 1/8 ms times 2 to the power of what this returns, and at least 4 times a second.
// Slow devices tell it in ms.
static uint8_t interval_of(int speed, uint8_t value) {
    if (speed >= HIGH)
        return value > 12 ? 11 : value ? value - 1 : 0;
    uint8_t power = 3;
    while (power < 10 && 2 << power <= value * 8)
        power++;
    return power;
}

// Goes through the description of everything that a device has, which is in d->page.
static void find_inputs(struct device *d, size_t size) {
    struct input next = { 0 }, *input = d->inputs;
    for (size_t at = 0; at + 2 <= size && d->page[at] >= 2 && at + d->page[at] <= size; at += d->page[at]) {
        const uint8_t *part = d->page + at;
        if (part[1] == 4 && part[0] >= 9) {
            next = (struct input){ .interface = part[2], .is_simple = part[6] == 1 && part[7] == 2 };
            if (part[5] == 3 && !part[3])
                next.kind = part[6] == 1 && part[7] == 1 ? KEYBOARD : MOUSE;  // or something else, the description tells
            if (part[5] == 9 && !part[3] && d->speed < SUPER)  // the fastest hubs have a slower one for keyboards, too
                next.kind = HUB;
        }
        if (part[1] == 0x21 && part[0] >= 9)
            next.description = part[7] | part[8] << 8;
        if (part[1] == 5 && part[0] >= 7 && next.kind && part[2] & 0x80 && (part[3] & 3) == 3 && input < d->inputs + INPUTS) {
            next.number = (part[2] & 15) * 2 + 1;
            next.packet = next.size = (part[4] | part[5] << 8) & 0x7ff;
            next.interval = interval_of(d->speed, part[6]);
            if (next.packet && next.packet <= ROOM)
                *input++ = next;
            next.kind = NOTHING;
        }
    }
}

// A hub has ports of its own. The controller has to know how many.
static int hub_start(struct device *d) {
    if (!ask(d, ANSWER | SPECIAL, GET_DESCRIPTION, 0x2900, 0, 8))
        return 0;
    const int wait = d->page[5] / 5 + TICKS_PER_SECOND / 10;
    d->ports = d->page[2] < 15 ? d->page[2] : 15;
    uint8_t *context = context_start(d, 1);
    if (!context || !context_send(d, context, SET_UP))
        return 0;
    for (int port = 1; port <= d->ports; port++)
        ask(d, SPECIAL | PORT, SET_FEATURE, 8, port, 0);  // that's its power
    rest(wait);
    d->news = (2 << d->ports) - 2;
    return 1;
}

// If a mouse's description makes no sense to us, it may still know this: a byte with the buttons, and one for each direction.
static int use_simple_format(struct device *d, struct input *input) {
    input->is_absolute = input->has_numbers = input->wheel.bits = 0;
    input->button = (struct field){ 0, 1, 0, 0, 1 };
    input->x = (struct field){ 8, 8, 0, -127, 127 };
    input->y = (struct field){ 16, 8, 0, -127, 127 };
    return input->is_simple && ask(d, SPECIAL | INTERFACE, SET_PROTOCOL, 0, input->interface, 0);
}

static void input_start(struct device *d, struct input *input) {
    if (input->kind == KEYBOARD) {
        ask(d, SPECIAL | INTERFACE, SET_PROTOCOL, 0, input->interface, 0);  // the simple format that take_keys() knows
        ask(d, SPECIAL | INTERFACE, SET_LIGHTS, 0x200, input->interface, 1);  // all of them off. Some only work after this
    }
    if (input->kind == KEYBOARD || input->kind == MOUSE)
        ask(d, SPECIAL | INTERFACE, SET_IDLE, 0, input->interface, 0);  // it only has to tell what's new
    const int size = input->description < PAGE ? input->description : PAGE;
    if (input->kind == MOUSE && !(size && ask(d, ANSWER | INTERFACE, GET_DESCRIPTION, 0x2200, input->interface, size)
                                  && read_description(input, d->page, size)) && !use_simple_format(d, input))
        input->kind = NOTHING;
    if (input->kind == HUB && !hub_start(d))
        input->kind = NOTHING;
    if (input->kind)
        wait_for_input(d, input, PLACES);
}

static int set_up(struct device *d, uint8_t configuration) {
    uint32_t new = 1;
    for (struct input *input = d->inputs; input < d->inputs + INPUTS && input->kind; input++) {
        input->data = memory_take(PLACES * ROOM);
        if (!ring_start(&input->ring) || !input->data)
            return 0;
        new |= 1u << input->number;
        d->last = input->number > d->last ? input->number : d->last;
    }
    if (new == 1)
        return 1;  // it's something that RYGAN doesn't use
    uint8_t *context = context_start(d, new);
    if (!context)
        return 0;
    for (const struct input *input = d->inputs; input < d->inputs + INPUTS && input->kind; input++)
        context_add(d, context, input->number, TELLS, input->packet, input->interval, &input->ring);
    if (!context_send(d, context, SET_UP) || !ask(d, 0, SET_CONFIGURATION, configuration, 0, 0))
        return 0;
    for (struct input *input = d->inputs; input < d->inputs + INPUTS; input++)
        input_start(d, input);
    return 1;
}

static void read_name(struct device *d, uint8_t which) {  // it has two bytes for each letter
    if (!which || !ask(d, ANSWER, GET_DESCRIPTION, 0x300, 0, 255))
        return;
    const uint16_t language = d->page[2] | d->page[3] << 8;
    if (!ask(d, ANSWER, GET_DESCRIPTION, 0x300 | which, language, 255))
        return;
    for (int i = 2; i + 1 < d->page[0] && i / 2 < (int)sizeof d->item.name; i += 2)
        d->item.name[i / 2 - 1] = d->page[i + 1] || d->page[i] < ' ' || d->page[i] > '~' ? '?' : (char)d->page[i];
}

static int get_to_know(struct device *d) {
    if (!ask(d, ANSWER, GET_DESCRIPTION, 0x100, 0, 18))
        return 0;
    const uint8_t name = d->page[15];
    d->item.maker = d->page[8] | d->page[9] << 8;
    d->item.product = d->page[10] | d->page[11] << 8;
    if (!ask(d, ANSWER, GET_DESCRIPTION, 0x200, 0, 9))
        return 0;
    const uint16_t length = d->page[2] | d->page[3] << 8, size = length < PAGE ? length : PAGE;
    if (!ask(d, ANSWER, GET_DESCRIPTION, 0x200, 0, size))
        return 0;
    find_inputs(d, size);
    if (!set_up(d, d->page[5]))
        return 0;
    for (const struct input *input = d->inputs; input < d->inputs + INPUTS; input++)
        d->item.kinds |= 1 << input->kind;
    read_name(d, name);
    return 1;
}

static int device_start(struct controller *c, struct device *hub, uint8_t port, uint8_t speed) {
    struct device *d = memory_take(sizeof *d);
    if (!d)
        return 0;
    d->controller = c;
    d->hub = hub;
    d->port = d->first_port = port;
    d->speed = speed;
    d->last = 1;
    if (hub) {
        d->first_port = hub->first_port;
        d->way = hub->way | (uint32_t)port << 4 * hub->depth;
        d->depth = hub->depth + 1;
        if (speed < HIGH) {
            d->slow_hub = hub->speed == HIGH ? hub->slot : hub->slow_hub;
            d->slow_port = hub->speed == HIGH ? port : hub->slow_port;
        }
    }
    d->context = memory_take(PAGE);
    d->page = memory_take(PAGE);
    if (ring_start(&d->ring) && d->context && d->page && order(c, 0, KIND(NEW_DEVICE))) {
        d->slot = c->slot;
        c->contexts[d->slot] = place_of(d->context);
        c->devices[d->slot] = d;
        if (give_address(d) && get_to_know(d))
            return 1;
    }
    forget(d);
    return 0;
}

static volatile uint32_t *port_of(struct controller *c, int port) {
    return at(c->main, PORTS + 16 * (port - 1));
}

// What a hub says about one of its ports. What has changed since the last time is in the upper half.
static uint32_t hub_port(struct device *hub, int port) {
    if (!ask(hub, ANSWER | SPECIAL | PORT, GET_STATUS, 0, port, 4))
        return 0;
    const uint32_t state = *(uint32_t *)hub->page;
    for (int i = 16; i <= 20; i++)
        if (state >> i & 1)
            ask(hub, SPECIAL | PORT, CLEAR_FEATURE, i, port, 0);
    return state;
}

// A device only talks after this. It returns its speed, or 0 if that didn't work.
static int reset_port(struct controller *c, struct device *hub, int port) {
    uint32_t state = 0;
    if (hub) {
        ask(hub, SPECIAL | PORT, SET_FEATURE, 4, port, 0);
        for (int tries = 0; tries < 25 && !(state >> 20 & 1); tries++) {
            rest(2);
            state = hub_port(hub, port);
        }
        return !(state & ENABLED) ? 0 : state >> 9 & 1 ? LOW : state >> 10 & 1 ? HIGH : FULL;
    }
    volatile uint32_t *place = port_of(c, port);
    if (!(*place & ENABLED) || (*place >> SPEED & 15) < SUPER) {  // the fastest ones are ready by themselves
        *place = (*place & KEEP) | RESETTING;
        rest(2);
        wait_until(place, RESETTING | ENABLED, ENABLED);
    }
    state = *place;
    *place = (state & KEEP) | CHANGES;
    return state & ENABLED ? state >> SPEED & 15 : 0;
}

static void welcome(struct controller *c, struct device *hub, int port) {
    rest(TICKS_PER_SECOND / 10);  // the plug may still move
    for (int tries = 0, speed = 0; tries < 3 && c->works; tries++) {
        speed = reset_port(c, hub, port);
        rest(2);
        if (speed && device_start(c, hub, port, speed))
            return;
    }
}

static void look_at_port(struct controller *c, int port) {
    const uint32_t state = *port_of(c, port);
    struct device *d = device_at(c, NULL, port);
    if (state & CHANGES)
        *port_of(c, port) = (state & KEEP) | (state & CHANGES);
    if (state & CAME_OR_WENT || !(state & CONNECTED)) {
        c->is_tried[port] = 0;
        if (d)
            forget(d);
    }
    if (state & CONNECTED && !c->is_tried[port]) {
        c->is_tried[port] = 1;
        welcome(c, NULL, port);
    }
}

static void look_after(struct device *d) {
    for (struct input *input = d->inputs; input < d->inputs + INPUTS; input++) {
        if (!input->kind || !input->is_stuck)
            continue;
        input->is_stuck = 0;
        if (++input->failures > 10 || !unblock(d, input->number, &input->ring)) {
            input->kind = NOTHING;  // it's broken, or someone is just pulling the plug
            continue;
        }
        ask(d, INPUT_OF, CLEAR_FEATURE, 0, 0x80 | input->number / 2, 0);
        wait_for_input(d, input, PLACES);
    }
    for (int port = 1; port <= d->ports; port++) {
        if (!(d->news >> port & 1))
            continue;
        d->news &= ~(1u << port);
        const uint32_t state = hub_port(d, port);
        struct device *old = device_at(d->controller, d, port);
        if (old && (state >> 16 & 1 || !(state & CONNECTED))) {
            forget(old);
            old = NULL;
        }
        if (state & CONNECTED && !old && d->depth < DEPTH)
            welcome(d->controller, d, port);
    }
}

// The PC's firmware may still use the controller, for example to play an old keyboard for systems that don't know USB. This asks it
// to stop.
static void take_over(struct controller *c) {
    volatile uint32_t *part = at(c->registers, 0);
    for (uint32_t next = *at(c->registers, ABILITIES) >> 16; next; next = *part >> 8 & 0xff) {
        part += next;
        if ((*part & 0xff) != 1)
            continue;
        *part |= 1 << 24;
        wait_until(part, 1 << 16, 0);
        part[1] = (part[1] & 0xe1fee) | 0xe0000000;  // it isn't told about anything any more
    }
}

static int controller_start(struct controller *c, uint32_t device) {
    if ((pci(device, 0) & 0xffff) == INTEL && pci_find(PCI_KIND, 0xffffff00, OLD_ONE << 8, 0) >= 0) {
        pci_set(device, 0xd8, pci(device, 0xdc));  // some of its chips have both kinds of controllers for the same ports.
        pci_set(device, 0xd0, pci(device, 0xd4));  // This connects all of them with the new one
    }
    pci_allow(device, PCI_MEMORY | PCI_MASTER);
    c->registers = memory_device(pci_place(device, PCI_PLACE), 1 << 20);
    if (!c->registers || *at(c->registers, 0) == -1u)
        return 0;
    c->main = c->registers + (*at(c->registers, 0) & 0xff);
    take_over(c);
    *at(c->main, COMMAND) &= ~RUN;
    wait_until(at(c->main, STATE), STOPPED, STOPPED);
    *at(c->main, COMMAND) |= RESET;
    rest(2);  // some can't even be asked at first
    if (!wait_until(at(c->main, COMMAND), RESET, 0) || !wait_until(at(c->main, STATE), NOT_READY, 0))
        return 0;

    const uint32_t sizes = *at(c->registers, SIZES), more = *at(c->registers, MORE_SIZES);
    c->ports = sizes >> 24;
    c->context_size = *at(c->registers, ABILITIES) & 4 ? 64 : 32;
    c->contexts = memory_take(PAGE);
    c->news = memory_take(PAGE);
    if (!c->contexts || !c->news || !ring_start(&c->orders))
        return 0;
    c->turn = TURN;
    const size_t rooms = (more >> 21 & 31) << 5 | more >> 27, list_size = (rooms * 8 + PAGE - 1) / PAGE * PAGE;
    uint64_t *list = memory_take(list_size + rooms * PAGE);  // these are for the controller itself
    if (rooms && !list)
        return 0;
    for (size_t i = 0; i < rooms; i++)
        list[i] = place_of(list) + list_size + i * PAGE;
    c->contexts[0] = rooms ? place_of(list) : 0;
    c->contexts[256] = place_of(c->news);  // and this is a list with one ring for the news
    c->contexts[257] = PAGE / sizeof(struct order);

    *at(c->main, DEVICES) = sizes & 0xff;
    put64(c->main, DEVICES_PLACE, place_of(c->contexts));
    put64(c->main, ORDERS_PLACE, place_of(c->orders.orders) | TURN);
    c->bells = at(c->registers, *at(c->registers, BELLS) & ~3u);
    c->news_registers = c->registers + (*at(c->registers, NEWS) & ~31u);
    *at(c->news_registers, NEWS_COUNT) = 1;
    put64(c->news_registers, NEWS_NEXT, place_of(c->news));
    put64(c->news_registers, NEWS_LIST, place_of(c->contexts + 256));
    *at(c->main, COMMAND) |= RUN;
    for (int port = 1; port <= c->ports; port++)
        *port_of(c, port) = (*port_of(c, port) & KEEP) | POWER;
    return c->works = wait_until(at(c->main, STATE), STOPPED, 0);
}

// Without a keyboard, nobody can ask what's wrong. So then RYGAN shows by itself what it has found.
static void look_for_keyboard(void) {
    int kinds = 0;
    for (int i = 0; i < count * 256; i++)
        if (controllers[i / 256].devices[i % 256])
            kinds |= controllers[i / 256].devices[i % 256]->item.kinds;
    if (kinds >> KEYBOARD & 1 || ps2_has_keyboard())
        return;
    desktop_terminal();
    print("\nRYGAN can't find a keyboard that it knows. Show Claude a photo of this list:\n");
    hardware();
}

static void usb(void) {
    for (int i = -1; count < CONTROLLERS && (i = pci_find(PCI_KIND, 0xffffff00, CONTROLLER << 8, i + 1)) >= 0; count++)
        controllers[count].works = controller_start(&controllers[count], pci_list[i]);
    for (int has_waited = !uefi_is_here(); count || !has_waited; rest(1)) {
        if (!has_waited && ticks > 6 * TICKS_PER_SECOND) {
            has_waited = 1;
            look_for_keyboard();
        }
        for (struct controller *c = controllers; c < controllers + count; c++) {
            for (int port = 1; port <= c->ports && c->works; port++)
                look_at_port(c, port);
            for (int i = 1; i < 256 && c->works; i++)
                if (c->devices[i])
                    look_after(c->devices[i]);
        }
    }
    job_end();
}

void usb_start(void) {
    job_start(usb, NULL);
}

void usb_print(void) {
    for (int i = 0; i < count * 256; i++) {
        struct item_of_usb item = { 0 };
        const uint64_t flags = interrupts_off();  // the job for all this may be about to forget it
        const struct device *d = controllers[i / 256].devices[i % 256];
        if (d)
            item = d->item;
        interrupts_restore(flags);
        if (!item.maker)
            continue;
        print_numbers(item.maker, item.product);
        print(item.kinds >> KEYBOARD & 1 ? "USB keyboard" : item.kinds >> MOUSE & 1 ? "USB mouse" : item.kinds >> HUB & 1 ? "USB hub" : "USB");
        print(item.kinds >> KEYBOARD & 1 && item.kinds >> MOUSE & 1 ? " and mouse" : "");
        print(*item.name ? ", " : "");
        print(item.name);
        print("\n");
    }
    for (struct controller *c = controllers; c < controllers + count; c++) {
        if (!c->works)
            print("One of the USB controllers doesn't work.\n");
        for (int port = 1; port <= c->ports && c->works; port++) {
            const uint32_t state = *port_of(c, port);
            if (!(state & CONNECTED) || device_at(c, NULL, port))
                continue;
            print("What's plugged into USB port ");
            print_number(port);
            print(" doesn't work: ");
            print_hex(state);
            print("\n");
        }
    }
}
