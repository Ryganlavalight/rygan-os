// TCP: connections, where everything arrives, and in the right order. Each side numbers its bytes and keeps sending them
// until the other side confirms them.
// shortcut: sends at a fixed speed and starts over from the first lost packet, slow down for bad lines if pages ever stall
#include "kernel.h"

#define HEADER       20
#define CONNECTIONS  64
#define ROOM         65536                     // for what came in and nobody has read yet
#define SEGMENT      (PACKET - 14 - 20 - HEADER)  // the most that fits in one packet
#define IN_FLIGHT    (32 * SEGMENT)            // the most that's on its way without being confirmed
#define PATIENCE     (TICKS_PER_SECOND / 2)    // before sending something again
#define SILENCE      (15 * TICKS_PER_SECOND)   // before asking whether they're still there, if that's fine

enum { FINISH = 1, OPEN_UP = 2, REFUSE = 4, CONFIRM = 16 };  // the flags in the header

enum { UNUSED, CALLING, ANSWERING, OPEN, FAILED };
struct connection {
    int state;
    int reserved;            // someone outside this file uses it, so it mustn't disappear
    const volatile int *stop;  // turns 1 once they don't want it any more. NULL if someone called us
    uint32_t address;        // theirs
    uint16_t port, their_port;
    uint32_t start;          // the number of the first byte of the data below
    uint32_t confirmed;      // the first one that they haven't confirmed yet
    uint32_t next, top;      // the next one to send, and the first one that was never sent
    uint32_t window;         // how much they have room for
    uint32_t segment;        // the most they take in one packet
    const uint8_t *data;     // what we send
    size_t length;
    void *block;             // the memory that it's in, if that's ours to give back
    int asked;               // their request was passed on
    int finish;              // there is nothing more to send after the data
    int is_alone;            // whoever wanted it doesn't care about the answer
    int was_refused;         // there was nobody at the other side
    int stays;               // even if nobody says anything
    uint32_t expected;       // the number of their next byte
    int last_known;          // they said where their data ends: at this number
    uint32_t last;
    int they_finished;       // and all of it is here
    uint8_t *received;       // a ring
    uint8_t *filled;         // for each place in it, whether something came too early
    size_t first, count;
    uint64_t retry_at, news_at;
    int tries;
    int repeats;             // how often they confirmed nothing new
};
static struct connection connections[CONNECTIONS];

static int send(uint32_t address, uint16_t port, uint16_t their_port, int flags, uint32_t number, uint32_t expected,
                size_t window, const uint8_t *data, size_t length) {
    uint8_t *tcp = network_out;
    size_t header = HEADER;
    put16(tcp, port);
    put16(tcp + 2, their_port);
    put32(tcp + 4, number);
    put32(tcp + 8, expected);
    if (flags & OPEN_UP) {
        put32(tcp + HEADER, 0x02040000 | SEGMENT);  // the most that we take in one packet
        header += 4;
    }
    tcp[12] = header / 4 << 4;
    tcp[13] = flags;
    put16(tcp + 14, window > 65535 ? 65535 : window);
    put32(tcp + 16, 0);
    if (length)
        memcpy(tcp + header, data, length);
    put16(tcp + 16, network_checksum(address, TCP_PACKET, tcp, header + length));
    return network_send(address, TCP_PACKET, header + length);
}

static int tell(struct connection *c, int flags, uint32_t number, const uint8_t *data, size_t length) {
    return send(c->address, c->port, c->their_port, flags, number, c->expected, ROOM - c->count, data, length);
}

static void release(struct connection *c) {
    if (c->received)
        memory_give_back(c->received);
    if (c->block)
        memory_give_back(c->block);
    *c = (struct connection){ 0 };
}

static void fail(struct connection *c) {
    if (c->reserved)
        c->state = FAILED;
    else
        release(c);
}

// Sends what they have room for.
static void push(struct connection *c) {
    uint32_t room = c->window < IN_FLIGHT ? c->window : IN_FLIGHT;
    int works = 1, waiting = c->next != c->confirmed;
    if (c->state == CALLING || c->state == ANSWERING) {
        works = tell(c, c->state == CALLING ? OPEN_UP : OPEN_UP | CONFIRM, c->start - 1, NULL, 0);
        waiting = 0;
    }
    while (c->state == OPEN && works) {
        uint32_t at = c->next - c->start, used = c->next - c->confirmed;
        size_t size = at < c->length ? c->length - at : 0;
        if (at > c->length || used >= room || (!size && !c->finish))
            break;
        size = size < c->segment ? size : c->segment;
        size = size < room - used ? size : room - used;
        int last = c->finish && at + size == c->length;
        works = tell(c, CONFIRM | (last ? FINISH : 0), c->next, c->data + at, size);
        c->next += size + last;
        if ((int32_t)(c->next - c->top) > 0)
            c->top = c->next;
    }
    if (!works)
        c->retry_at = ticks + TICKS_PER_SECOND / 10;  // the way there isn't known yet
    else if (!waiting)
        c->retry_at = ticks + (PATIENCE << c->tries);
}

static struct connection *new(uint32_t address, uint16_t port, uint16_t their_port, int state) {
    struct connection *c = connections;
    while (c < connections + CONNECTIONS && c->state)
        c++;
    if (c == connections + CONNECTIONS)
        return NULL;
    uint32_t start = cycles();
    *c = (struct connection){ .state = state, .address = address, .port = port, .their_port = their_port, .start = start,
        .confirmed = start - 1, .next = start, .top = start, .segment = 536, .news_at = ticks, .received = memory_take(2 * ROOM) };
    c->filled = c->received + ROOM;
    if (!c->received)
        c->state = UNUSED;
    return c->received ? c : NULL;
}

// Finds out the most that they take in one packet. That's in the options after the header.
static void read_options(struct connection *c, const uint8_t *tcp, size_t header) {
    for (size_t at = HEADER; at + 1 < header && tcp[at];) {
        size_t size = tcp[at] == 1 ? 1 : tcp[at + 1];
        if (!size || at + size > header)
            return;
        if (tcp[at] == 2 && size == 4) {
            uint32_t most = get16(tcp + at + 2);
            c->segment = most < 64 ? 64 : most > SEGMENT ? SEGMENT : most;
        }
        at += size;
    }
}

void tcp_receive(uint32_t from, const uint8_t *tcp, size_t length) {
    if (length < HEADER || network_checksum(from, TCP_PACKET, tcp, length))
        return;
    uint16_t their_port = get16(tcp), port = get16(tcp + 2);
    uint32_t number = get32(tcp + 4), confirms = get32(tcp + 8);
    size_t header = (tcp[12] >> 4) * 4;
    int flags = tcp[13];
    if (header < HEADER || header > length)
        return;
    const uint8_t *data = tcp + header;
    size_t size = length - header;

    struct connection *c = connections;
    while (c < connections + CONNECTIONS
        && (!c->state || c->state == FAILED || c->address != from || c->port != port || c->their_port != their_port))
        c++;
    if (c == connections + CONNECTIONS) {
        if (flags & REFUSE)
            return;
        if (port == WEB_PORT && (flags & (OPEN_UP | CONFIRM)) == OPEN_UP) {
            if ((c = new(from, port, their_port, ANSWERING))) {  // if RYGAN is too busy, they try again
                c->expected = number + 1;
                read_options(c, tcp, header);
                push(c);
            }
        } else if (flags & CONFIRM) {
            send(from, port, their_port, REFUSE, confirms, 0, 0, NULL, 0);
        } else {
            send(from, port, their_port, REFUSE | CONFIRM, 0,
                 number + size + !!(flags & OPEN_UP) + !!(flags & FINISH), 0, NULL, 0);
        }
        return;
    }

    if (c->state == CALLING) {
        if (!(flags & CONFIRM) || confirms != c->start) {  // they still remember an old connection. This makes them forget it
            if ((flags & (CONFIRM | REFUSE)) == CONFIRM)
                send(from, port, their_port, REFUSE, confirms, 0, 0, NULL, 0);
            return;
        }
        if (flags & REFUSE) {
            c->was_refused = 1;
            fail(c);
        } else if (flags & OPEN_UP) {
            c->state = OPEN;
            c->expected = number + 1;
            c->confirmed = c->start;
            c->window = get16(tcp + 14);
            c->news_at = ticks;
            c->tries = 0;
            read_options(c, tcp, header);
            tell(c, CONFIRM, c->next, NULL, 0);
            push(c);
        }
        return;
    }
    if (flags & REFUSE) {
        if (number == c->expected)  // anything else could come from someone who is guessing
            fail(c);
        return;
    }
    if (flags & OPEN_UP) {
        if (c->state == ANSWERING)
            push(c);
        else
            tell(c, CONFIRM, c->next, NULL, 0);
        return;
    }
    if (!(flags & CONFIRM) || (c->state == ANSWERING && confirms != c->start))
        return;
    if (confirms - c->confirmed > c->top - c->confirmed) {  // that's old, or was never sent
        tell(c, CONFIRM, c->next, NULL, 0);
        return;
    }
    c->state = OPEN;
    c->window = get16(tcp + 14);
    if (c->stays)
        c->news_at = ticks;
    if (confirms != c->confirmed) {
        if ((int32_t)(c->next - confirms) < 0)
            c->next = confirms;
        c->confirmed = confirms;
        c->tries = c->repeats = 0;
        c->retry_at = ticks + PATIENCE;
        c->news_at = ticks;
    } else if (!size && c->next != c->confirmed && ++c->repeats == 3) {
        c->next = c->confirmed;  // they got later packets, but this one is missing
    }

    // Take in what's new. What comes too early already goes to its place, and counts once the part before it is there.
    int last = !!(flags & FINISH);
    if (c->is_alone && size) {
        tell(c, REFUSE | CONFIRM, c->next, NULL, 0);
        release(c);
        return;
    }
    if (size + last || number != c->expected) {
        size_t room = c->they_finished ? 0 : ROOM - c->count;
        for (size_t i = 0; i < size; i++) {
            uint32_t early = number + i - c->expected;
            if (early < room) {
                size_t at = (c->first + c->count + early) % ROOM;
                c->received[at] = data[i];
                c->filled[at] = 1;
            }
        }
        if (last && !c->they_finished) {
            c->last_known = 1;
            c->last = number + size;
        }
        for (size_t at; c->count < ROOM && c->filled[at = (c->first + c->count) % ROOM]; c->count++) {
            c->filled[at] = 0;
            c->expected++;
            c->news_at = ticks;
        }
        if (c->last_known && !c->they_finished && c->expected == c->last) {
            c->expected++;
            c->they_finished = 1;
            c->news_at = ticks;
        }
        tell(c, CONFIRM, c->next, NULL, 0);
    }
    if (c->finish && c->they_finished && c->confirmed - c->start == c->length + 1) {
        release(c);
        return;
    }
    push(c);
}

// Sends again what nobody confirmed, and gives up on those who don't answer at all.
void tcp_tick(void) {
    for (struct connection *c = connections; c < connections + CONNECTIONS; c++) {
        if (!c->state || c->state == FAILED)
            continue;
        if (ticks > c->news_at + (c->state != OPEN ? 10 : c->stays ? 60 : 30) * TICKS_PER_SECOND) {
            tell(c, REFUSE | CONFIRM, c->next, NULL, 0);
            fail(c);
            continue;
        }
        if (c->stays && c->next == c->confirmed && ticks > c->news_at + SILENCE && ticks > c->retry_at) {
            tell(c, CONFIRM, c->next - 1, NULL, 0);  // they have that one already, so all they say is that they're there
            c->retry_at = ticks + SILENCE / 3;
            continue;
        }
        int waiting = c->next != c->confirmed || (!c->window && (c->length || c->finish));
        if (!waiting || ticks < c->retry_at)
            continue;
        c->tries += c->tries < 4;
        if (c->state == OPEN) {
            c->next = c->confirmed;
            c->window += !c->window;  // one byte is enough to find out whether they have room again
        }
        push(c);
    }
}

struct connection *tcp_call(uint32_t address, uint16_t port, const volatile int *stop) {
    HOLD(network_lock);
    struct connection *c = new(address, 0, port, CALLING);
    if (c) {
        // No other connection has this port, and none had it a moment ago: they'd still remember that one, and wouldn't answer.
        static uint32_t turn;
        turn = turn ? turn + 1 : cycles() / 64;
        c->port = 49152 + turn % (16384 / CONNECTIONS) * CONNECTIONS + (c - connections);
        c->reserved = 1;
        c->stop = stop;
        push(c);
    }
    return c;
}

int tcp_write(struct connection *c, const uint8_t *data, size_t length) {
    for (int sent = 0;; job_sleep(1)) {
        HOLD(network_lock);
        if (c->state == FAILED || tcp_stopped(c))
            return 0;
        if (c->state != OPEN)
            continue;
        if (!sent++) {
            c->start = c->next;  // all of the data before this is confirmed
            c->data = data;
            c->length = length;
            push(c);
        }
        if (c->confirmed == c->start + c->length)
            return 1;
    }
}

int tcp_read(struct connection *c, uint8_t *to, size_t room, size_t *size) {
    HOLD(network_lock);
    size_t before = ROOM - c->count;
    for (*size = 0; *size < room && c->count; c->count--) {
        to[(*size)++] = c->received[c->first];
        c->first = (c->first + 1) % ROOM;
    }
    if (c->state == OPEN && before < ROOM / 2 && ROOM - c->count >= ROOM / 2)
        tell(c, CONFIRM, c->next, NULL, 0);  // they may be waiting for room
    return *size ? TCP_GOES_ON : c->state == FAILED ? TCP_FAILED : c->they_finished ? TCP_ENDED : TCP_GOES_ON;
}

// The next functions are for programs that don't want to wait until all has arrived. RYGAN keeps what they send until then.

int64_t tcp_add(struct connection *c, const uint8_t *data, size_t length) {
    HOLD(network_lock);
    if (c->state == FAILED || c->finish)
        return -1;
    if (c->state != OPEN)
        return 0;
    if (!c->block && !(c->block = memory_take(ROOM)))
        return 0;
    c->data = c->block;
    const size_t done = c->confirmed - c->start;
    if (done && ROOM - c->length < length) {
        memmove(c->block, c->data + done, c->length - done);
        c->start += done;
        c->length -= done;
    }
    length = length < ROOM - c->length ? length : ROOM - c->length;
    memcpy((uint8_t *)c->block + c->length, data, length);
    c->length += length;
    push(c);
    return length;
}

int tcp_look(struct connection *c) {
    HOLD(network_lock);
    return (c->state == CALLING ? TCP_IS_CALLING : 0) | (c->state == FAILED ? TCP_HAS_FAILED : 0) | (c->was_refused ? TCP_WAS_REFUSED : 0)
        | (c->count ? TCP_HAS_NEWS : 0) | (c->they_finished ? TCP_HAS_ENDED : 0)
        | (c->state == OPEN && ROOM - c->length + (c->confirmed - c->start) >= ROOM / 4 ? TCP_HAS_ROOM : 0);
}

uint16_t tcp_port(const struct connection *c) {
    return c->port;
}

void tcp_finish(struct connection *c) {
    HOLD(network_lock);
    if (c->state != OPEN || c->finish)
        return;
    c->finish = 1;
    push(c);
}

// What they haven't got yet still goes to them.
void tcp_leave(struct connection *c) {
    if (tcp_look(c) & (TCP_IS_CALLING | TCP_HAS_FAILED | TCP_HAS_NEWS)) {
        tcp_close(c);
        return;
    }
    tcp_finish(c);
    HOLD(network_lock);
    c->reserved = c->stays = 0;
    c->is_alone = 1;
    c->news_at = ticks;
    if (c->state == FAILED || (c->they_finished && c->confirmed - c->start == c->length + 1))
        release(c);
}

void tcp_keep(struct connection *c) {
    HOLD(network_lock);
    c->stays = 1;
}

uint32_t tcp_address(struct connection *c) {
    return c->address;
}

int tcp_stopped(struct connection *c) {
    return c->stop && *c->stop;
}

void tcp_close(struct connection *c) {
    HOLD(network_lock);
    c->reserved = 0;
    if (c->state == OPEN && c->they_finished && c->confirmed == c->start + c->length) {
        c->finish = 1;
        push(c);
        return;
    }
    if (c->state != FAILED)
        tell(c, REFUSE | CONFIRM, c->next, NULL, 0);
    release(c);
}

struct connection *tcp_request(char *header, size_t room) {
    HOLD(network_lock);
    for (struct connection *c = connections; c < connections + CONNECTIONS; c++) {
        if (c->state != OPEN || c->port != WEB_PORT || c->asked || c->finish)
            continue;
        const uint8_t *text = c->received;  // nobody has read any of it, so it starts at the front
        size_t end = 0;
        while (end + 3 < c->count
            && (text[end] != '\r' || text[end + 1] != '\n' || text[end + 2] != '\r' || text[end + 3] != '\n'))
            end++;
        if (end + 3 < c->count) {
            const size_t length = end + 2 < room - 1 ? end + 2 : room - 1;
            memcpy(header, text, length);
            header[length] = 0;
            c->first = (end + 4) % ROOM;
            c->count -= end + 4;
            c->asked = c->reserved = 1;
            return c;
        }
        if (c->they_finished) {
            c->finish = 1;
            push(c);
        }
    }
    return NULL;
}

void tcp_answer(struct connection *c, void *block, const uint8_t *data, size_t length) {
    HOLD(network_lock);
    c->reserved = 0;
    c->start = c->next;  // tcp_write() may have sent something before this
    c->block = block;
    c->data = data;
    c->length = length;
    c->finish = 1;
    if (c->state == FAILED)
        release(c);
    else
        push(c);
}
