// The internet for programs of Linux, and connections between them. All of these are called sockets there.
// shortcut: nobody from outside can connect to a program in the Linux window. Let the home network in once someone wants a server there
#include "linux.h"

enum { LOCAL_FILE = 1, INTERNET = 2 };  // where the other side is: another program here, or anywhere
enum { STREAM = 1, PACKETS = 2, RAW = 3, WHOLE_PACKETS = 5, SOCKET_NO_WAIT = 04000, SOCKET_CLOSES = 02000000 };
enum { NEW, CALLING, OPEN, LISTENS };
enum { PEEK = 2, DONT_WAIT = 0x40, WAIT_FOR_ALL = 0x100, NO_SIGNAL = 0x4000 };  // flags for sending and receiving
#define MOST_PACKETS 64               // that wait for a program
#define MOST_DATA    (PACKET - 14 - 20 - 8)  // in one of them
#define AT_ONCE      65536
#define HELD         2048

struct packet {
    struct packet *next;
    uint32_t from;
    uint16_t port, size;
    uint8_t data[];
};
struct socket {
    struct socket *next;              // all of them
    int family, type, protocol, state, error;
    int is_shut;                      // it won't send anything more
    uint32_t their_address;
    uint16_t port, their_port;
    char *name;                       // of one that listens for programs here, or the one that it's connected to
    struct connection *connection;    // if that goes through the network,
    struct handle *in, *out;          // and two pipes if it doesn't
    struct packet *first, *last;
    int packets;
    struct socket *waiting, *listener;  // for accept(): those that want to connect, and who they want
    int most_waiting;
    uint8_t *held;                    // what a program looked at without taking it
    size_t held_at, held_size;
    uint64_t patience;                // so many ticks it waits for data, or 0
};
static struct socket *sockets;
static const volatile int never;               // tcp.c asks this whether it should stop

struct internet_name {
    uint16_t family;
    uint8_t port[2], address[4], unused[8];
};

static uint16_t new_port(void) {
    static uint16_t last;
    for (;;) {
        last = last < 32768 || last > 49000 ? 32768 + (int)(cycles() % 16000) : last + 1;
        const struct socket *s = sockets;
        while (s && s->port != last)
            s = s->next;
        if (!s)
            return last;
    }
}

static struct packet *take_packet(struct socket *s) {
    struct packet *packet = s->first;
    s->first = packet->next;
    s->last = s->first ? s->last : NULL;
    s->packets--;
    return packet;
}

void sockets_receive(int kind, uint32_t from, uint16_t from_port, uint16_t port, const uint8_t *data, size_t length) {
    for (struct socket *s = sockets; s; s = s->next) {
        if (s->family != INTERNET || s->type == STREAM || s->packets == MOST_PACKETS || (s->type == RAW) != (kind == PING_PACKET)
            || (kind == UDP_PACKET && (!s->port || s->port != port))
            || (s->state == OPEN && (s->their_address != from || (kind == UDP_PACKET && s->their_port != from_port))))
            continue;
        struct packet *packet = memory_take_small(sizeof *packet + length);
        if (!packet)
            return;
        *packet = (struct packet){ .from = from, .port = from_port, .size = length };
        memcpy(packet->data, data, length);
        *(s->last ? &s->last->next : &s->first) = packet;
        s->last = packet;
        s->packets++;
    }
}

static int64_t find_problem(struct socket *s) {  // with the network
    const int now = tcp_look(s->connection);
    return !(now & TCP_HAS_FAILED) ? 0 : now & TCP_WAS_REFUSED ? ECONNREFUSED : s->state == CALLING ? ETIMEDOUT : ECONNRESET;
}

static int64_t read_held(struct socket *s, void *to, size_t size) {
    size = size < s->held_size ? size : s->held_size;
    memcpy(to, s->held + s->held_at, size);
    s->held_at += size;
    s->held_size -= size;
    return size;
}

static int64_t receive_stream(struct program *p, struct socket *s, void *to, size_t size, int waits) {
    const uint64_t end = s->patience ? ticks + s->patience : FOREVER;
    if (s->held_size)
        return read_held(s, to, size);
    if (s->in)
        return s->in->kind->read(p, s->in, to, size, waits);
    if (!s->connection || s->state == CALLING)
        return s->state == CALLING ? EAGAIN : ENOTCONN;
    for (;;) {
        size_t some;
        const int how = tcp_read(s->connection, to, size, &some);
        if (some || !size || how == TCP_ENDED)
            return some;
        if (how == TCP_FAILED)
            return ECONNRESET;
        if (!waits)
            return EAGAIN;
        const int64_t problem = wait_step(p, end);
        if (problem)
            return problem == EINTR ? EINTR : EAGAIN;
    }
}

static int64_t peek(struct program *p, struct socket *s, void *to, size_t size, int waits) {
    if (!s->held && !(s->held = memory_take_small(HELD)))
        return ENOMEM;
    if (!s->held_size) {
        const int64_t got = receive_stream(p, s, s->held, HELD, waits);
        if (got <= 0)
            return got;
        s->held_at = 0;
        s->held_size = got;
    }
    size = size < s->held_size ? size : s->held_size;
    memcpy(to, s->held + s->held_at, size);
    return size;
}

// `from` can be NULL.
static int64_t receive(struct program *p, struct socket *s, void *to, size_t size, int flags, struct internet_name *from) {
    const int waits = !(flags & DONT_WAIT);
    if (s->type == STREAM || s->family == LOCAL_FILE) {
        int64_t got = flags & PEEK ? peek(p, s, to, size, waits) : receive_stream(p, s, to, size, waits);
        while (got > 0 && flags & WAIT_FOR_ALL && !(flags & PEEK) && (size_t)got < size) {
            const int64_t more = receive_stream(p, s, (uint8_t *)to + got, size - got, waits);
            if (more <= 0)
                break;
            got += more;
        }
        return got;
    }
    const uint64_t end = s->patience ? ticks + s->patience : FOREVER;
    while (!s->first) {
        const int64_t problem = waits ? wait_step(p, end) : EAGAIN;
        if (problem)
            return problem == EINTR ? EINTR : EAGAIN;
    }
    struct packet *packet = flags & PEEK ? s->first : take_packet(s);
    size = size < packet->size ? size : packet->size;
    memcpy(to, packet->data, size);
    if (from) {
        *from = (struct internet_name){ .family = INTERNET };
        put16(from->port, packet->port);
        put32(from->address, packet->from);
    }
    if (!(flags & PEEK))
        memory_give_back_small(packet);
    return size;
}

static int64_t transmit(struct program *p, struct socket *s, const void *data, size_t size, int flags, const struct internet_name *to) {
    const int waits = !(flags & DONT_WAIT);
    if (s->is_shut) {
        if (!(flags & NO_SIGNAL))
            signal_thread(p, SIGPIPE);
        return EPIPE;
    }
    if (s->out) {
        const int64_t done = s->out->kind->write(p, s->out, data, size, waits);
        if (done == EPIPE && flags & NO_SIGNAL)
            p->signals &= ~BIT(SIGPIPE);
        return done;
    }
    if (s->type != STREAM) {
        const uint32_t address = to ? get32(to->address) : s->their_address;
        const uint16_t port = to ? get16(to->port) : s->their_port;
        if (s->family != INTERNET || !address || (!to && s->state != OPEN))
            return s->family == INTERNET ? EDESTADDRREQ : ENOTCONN;
        if (size > MOST_DATA)
            return -90;               // EMSGSIZE
        if (network_problem())
            return ENETUNREACH;
        s->port = s->port || s->type == RAW ? s->port : new_port();
        for (const uint64_t end = ticks + 2 * TICKS_PER_SECOND; ticks < end;) {  // the way there may not be known yet
            if (network_tell(address, s->type == RAW ? PING_PACKET : UDP_PACKET, s->port, port, data, size))
                return size;
            if (wait_step(p, end) == EINTR)
                return EINTR;
        }
        return s->type == RAW || (address ^ network_address()) >> 8 ? (int64_t)size : EHOSTUNREACH;
    }
    if (!s->connection || s->state == CALLING)
        return s->state == CALLING ? EAGAIN : ENOTCONN;
    for (size_t done = 0; size;) {
        const int64_t some = tcp_add(s->connection, (const uint8_t *)data + done, size - done);
        if (some < 0) {
            if (!(flags & NO_SIGNAL))
                signal_thread(p, SIGPIPE);
            return done ? (int64_t)done : EPIPE;
        }
        done += some;
        if (done == size)
            return done;
        if (!waits)
            return done ? (int64_t)done : EAGAIN;
        if (wait_step(p, FOREVER) == EINTR)
            return done ? (int64_t)done : EINTR;
    }
    return 0;
}

static int64_t read_socket(struct program *p, struct handle *h, void *to, size_t size, int waits) {
    return receive(p, h->thing, to, size, waits ? 0 : DONT_WAIT, NULL);
}

static int64_t write_socket(struct program *p, struct handle *h, const void *from, size_t size, int waits) {
    return transmit(p, h->thing, from, size, waits ? 0 : DONT_WAIT, NULL);
}

static int socket_ready(struct program *p, struct handle *h) {
    const struct socket *s = h->thing;
    const int held = s->held_size ? CAN_READ : 0;
    if (s->state == LISTENS)
        return s->waiting ? CAN_READ : 0;
    if (s->in) {
        const int in = s->in->kind->ready(p, s->in), out = s->out ? s->out->kind->ready(p, s->out) : 0;
        return held | (in & CAN_READ) | (in & HAS_ENDED ? CAN_READ | OTHER_LEFT : 0) | (out & CAN_WRITE)
            | (in & HAS_ENDED && out & HAS_ERROR ? HAS_ENDED | CAN_WRITE : 0);
    }
    if (s->type != STREAM)
        return CAN_WRITE | (s->first ? CAN_READ : 0);
    if (!s->connection)
        return CAN_WRITE | HAS_ENDED;
    const int now = tcp_look(s->connection);
    return held | (now & TCP_HAS_FAILED ? HAS_ERROR | HAS_ENDED | CAN_READ | CAN_WRITE : 0) | (now & (TCP_HAS_NEWS | TCP_HAS_ENDED) ? CAN_READ : 0)
        | (now & TCP_HAS_ENDED ? OTHER_LEFT : 0) | (now & TCP_HAS_ROOM ? CAN_WRITE : 0);
}

static void drop_socket(struct socket *s) {
    struct socket **place = &sockets;
    while (*place != s)
        place = &(*place)->next;
    *place = s->next;
    while (s->first)
        memory_give_back_small(take_packet(s));
    while (s->waiting) {              // nobody will take these now
        struct socket *other = s->waiting;
        s->waiting = other->waiting;
        drop_socket(other);
    }
    handle_drop(s->in);
    handle_drop(s->out);
    if (s->connection)
        tcp_leave(s->connection);
    memory_give_back_small(s->name);
    memory_give_back_small(s->held);
    memory_give_back_small(s);
}

static void close_socket(struct handle *h) {
    drop_socket(h->thing);
    job_wake();
}

static const struct kind socket_kind = { read_socket, write_socket, socket_ready, close_socket };

static struct socket *socket_new(int family, int type, int protocol) {
    struct socket *s = memory_take_small(sizeof *s);
    if (!s)
        return NULL;
    *s = (struct socket){ .next = sockets, .family = family, .type = type, .protocol = protocol };
    return sockets = s;
}

static int64_t give_number(struct program *p, struct socket *s, int how) {
    struct handle *h = handle_new(&socket_kind, O_BOTH | (how & SOCKET_NO_WAIT ? O_NO_WAIT : 0));
    if (h && !(h->node = node_new(SOCKET | 0777, 1))) {
        memory_give_back_small(h);
        h = NULL;
    }
    if (!h) {
        drop_socket(s);
        return ENOMEM;
    }
    h->thing = s;
    return handle_add(p, h, 0, how & SOCKET_CLOSES);
}

static int64_t make_socket(struct program *p, int family, int how, int protocol) {
    const int type = how & 15;
    if (!p->is_linux || (family != INTERNET && family != LOCAL_FILE))
        return EAFNOSUPPORT;
    if (type != STREAM && type != PACKETS && !(type == RAW && protocol == PING_PACKET) && !(type == WHOLE_PACKETS && family == LOCAL_FILE))
        return type == RAW ? EPERM : EPROTOTYPE;
    if (family == INTERNET && type == PACKETS && protocol && protocol != UDP_PACKET)
        return EACCES;
    struct socket *s = socket_new(family, type, protocol);
    return s ? give_number(p, s, how) : ENOMEM;
}

// Connects two programs here with two pipes.
static int64_t join(struct socket *one, struct socket *two) {
    if (!pipe_pair(&one->in, &two->out, 0))
        return ENOMEM;
    if (!pipe_pair(&two->in, &one->out, 0)) {
        handle_drop(one->in);
        handle_drop(two->out);
        one->in = two->out = NULL;
        return ENOMEM;
    }
    one->state = two->state = OPEN;
    return 0;
}

static int64_t make_two(struct program *p, int family, int how, uint64_t to) {
    if (family != LOCAL_FILE)
        return EOPNOTSUPP;
    if (!sets(p, to, 8))
        return EFAULT;
    struct socket *one = socket_new(LOCAL_FILE, how & 15, 0), *two = socket_new(LOCAL_FILE, how & 15, 0);
    if (!one || !two || join(one, two)) {
        if (one)
            drop_socket(one);
        if (two)
            drop_socket(two);
        return ENOMEM;
    }
    const int64_t first = give_number(p, one, how), second = give_number(p, two, how);
    if (first < 0 || second < 0)
        return first < 0 ? first : second;
    return give(p, to, (const int[]){ first, second }, 8);
}

// Reads the name of the other side: a path here, or an address and a port.
static int64_t read_name(struct program *p, const struct socket *s, uint64_t from, size_t size, struct internet_name *to, char path[110]) {
    memset(path, 0, 110);
    if (size < 2 || size > 128 || !gets(p, from, size))
        return size < 2 || size > 128 ? EINVAL : EFAULT;
    const int family = *(const uint16_t *)from;
    if (family != s->family)
        return family ? EAFNOSUPPORT : EINVAL;
    if (family == INTERNET && size < sizeof *to)
        return EINVAL;
    if (family == INTERNET)
        memcpy(to, (const void *)from, sizeof *to);
    else
        memcpy(path, (const char *)from + 2, size - 2 < 108 ? size - 2 : 108);
    if (family == LOCAL_FILE && !*path && size > 3)
        *path = '@';                  // a name that isn't a file
    return 0;
}

static struct socket *find_listener(const struct socket *like, const char *path, uint16_t port) {
    struct socket *s = sockets;
    while (s && (s->state != LISTENS || s->family != like->family || s->type != like->type
                 || (s->family == LOCAL_FILE ? !s->name || !same(s->name, path) : s->port != port)))
        s = s->next;
    return s;
}

static int64_t connect(struct program *p, struct socket *s, uint64_t from, size_t size, int waits) {
    struct internet_name to = { 0 };
    char path[110];
    int64_t problem = read_name(p, s, from, size, &to, path);
    if (problem == EINVAL && s->type != STREAM && s->family == INTERNET) {
        s->state = NEW;               // it wants to hear from everyone again
        return 0;
    }
    if (problem)
        return problem;
    const uint32_t address = get32(to.address) ? get32(to.address) : LOCAL;
    const uint16_t port = get16(to.port);
    if (s->type != STREAM && s->family == INTERNET) {
        s->their_address = address;
        s->their_port = port;
        s->port = s->port ? s->port : new_port();
        s->state = OPEN;
        return 0;
    }
    if (s->state == OPEN || s->state == LISTENS)
        return EISCONN;
    if (s->state == NEW && (s->family == LOCAL_FILE || address >> 24 == 127 || address == network_address()) && port != NAME_PORT) {
        struct socket *listener = find_listener(s, path, port), *other;
        int count = 0;
        for (other = listener ? listener->waiting : NULL; other; other = other->waiting)
            count++;
        if (!listener || count > listener->most_waiting)
            return ECONNREFUSED;
        other = socket_new(s->family, s->type, 0);
        if (!other || join(s, other)) {
            if (other)
                drop_socket(other);
            return ENOMEM;
        }
        s->port = s->port ? s->port : new_port();
        s->their_port = other->port = port;
        s->their_address = other->their_address = address;
        other->their_port = s->port;
        struct socket **place = &listener->waiting;
        while (*place)
            place = &(*place)->waiting;
        *place = other;
        job_wake();
        return 0;
    }
    if (s->state == NEW) {
        if (network_problem())
            return ENETUNREACH;
        s->connection = tcp_call(address == LOCAL ? network_name_server() : address, port, &never);
        if (!s->connection)
            return ENOBUFS;
        tcp_keep(s->connection);
        s->their_address = address;
        s->their_port = port;
        s->port = tcp_port(s->connection);
        s->state = CALLING;
        if (!waits)
            return EINPROGRESS;
    }
    while (tcp_look(s->connection) & TCP_IS_CALLING) {
        if (!waits)
            return EALREADY;
        if (wait_step(p, FOREVER))
            return EINTR;
    }
    problem = find_problem(s);
    s->state = problem ? NEW : OPEN;
    if (problem) {
        tcp_close(s->connection);
        s->connection = NULL;
    }
    return problem;
}

// A program that didn't wait for its connection may just go on once it's there.
static void look_at_call(struct socket *s) {
    if (s->state != CALLING || tcp_look(s->connection) & TCP_IS_CALLING)
        return;
    s->error = find_problem(s);
    s->state = OPEN;
}

static int64_t bind(struct program *p, struct socket *s, uint64_t from, size_t size) {
    struct internet_name name = { 0 };
    char path[110];
    const int64_t problem = read_name(p, s, from, size, &name, path);
    if (problem)
        return problem;
    if (s->family == INTERNET) {
        const uint16_t port = get16(name.port);
        for (const struct socket *other = sockets; other && port; other = other->next)
            if (other != s && other->port == port && other->type == s->type && other->family == INTERNET && other->state != OPEN)
                return EADDRINUSE;
        s->port = port ? port : new_port();
        return 0;
    }
    if (*path != '@' && *path) {
        struct place place;
        int64_t wrong = find_path(p, -100, from + 2, NEEDS_PARENT | TO_THE_LINK, &place);
        if (!wrong)
            wrong = place.node ? EADDRINUSE : node_make(&place, SOCKET | (0777 & ~p->process->mask), NULL);
        place_end(&place);
        if (wrong)
            return wrong;
    }
    s->name = memory_take_small(strlen(path) + 1);
    if (!s->name)
        return ENOMEM;
    memcpy(s->name, path, strlen(path) + 1);  // shortcut: others have to write the path in the same way
    return 0;
}

static int64_t accept(struct program *p, struct socket *s, uint64_t name, uint64_t size, int how, int waits) {
    if (s->state != LISTENS)
        return EINVAL;
    while (!s->waiting) {
        if (!waits)
            return EAGAIN;
        if (wait_step(p, FOREVER))
            return EINTR;
    }
    struct socket *other = s->waiting;
    s->waiting = other->waiting;
    other->waiting = NULL;
    struct internet_name from = { .family = other->family };
    put16(from.port, other->their_port);
    put32(from.address, LOCAL);
    const int64_t number = give_number(p, other, how);
    if (number >= 0 && name && sets(p, size, 4)) {
        const uint32_t whole = other->family == INTERNET ? sizeof from : 2, room = *(const uint32_t *)size;
        give(p, name, &from, whole < room ? whole : room);
        *(uint32_t *)size = whole;
    }
    return number;
}

static int64_t tell_side(struct program *p, const struct socket *s, int is_theirs, uint64_t to, uint64_t size) {
    struct internet_name name = { .family = s->family };
    if (is_theirs && s->state != OPEN)
        return ENOTCONN;
    if (!sets(p, size, 4))
        return EFAULT;
    put16(name.port, is_theirs ? s->their_port : s->port);
    put32(name.address, is_theirs ? s->their_address : s->their_address >> 24 == 127 ? LOCAL : s->state == OPEN || s->state == CALLING ? network_address() : 0);
    const uint32_t whole = s->family == INTERNET ? sizeof name : 2, room = *(const uint32_t *)size;
    *(uint32_t *)size = whole;
    return give(p, to, &name, whole < room ? whole : room);
}

static int64_t shut(struct socket *s, int how) {
    if (s->state != OPEN && s->state != CALLING)
        return ENOTCONN;
    s->is_shut |= how != 0;
    if (how != 0 && s->out) {
        handle_drop(s->out);
        s->out = NULL;
    }
    if (how != 0 && s->connection)
        tcp_finish(s->connection);
    job_wake();
    return 0;
}

static int64_t set_option(struct program *p, struct socket *s, const uint64_t *a) {
    enum { THEIR_TIME = 20 };
    if (a[1] == 1 && a[2] == THEIR_TIME) {
        if (a[4] < 16 || !gets(p, a[3], 16))
            return EFAULT;
        const uint64_t *time = (const uint64_t *)a[3];
        s->patience = time[0] * TICKS_PER_SECOND + (time[1] + 9999) / (1000000 / TICKS_PER_SECOND);
    }
    return 0;  // the others are about how it works inside, like whether small pieces should wait for more
}

static int64_t tell_option(struct program *p, struct socket *s, const uint64_t *a) {
    enum { TYPE = 3, ERROR, OUT_ROOM = 7, IN_ROOM, WHO = 17, IS_LISTENING = 30, PROTOCOL = 38, FAMILY };
    if (!sets(p, a[4], 4))
        return EFAULT;
    const uint32_t room = *(const uint32_t *)a[4];
    int answer[3] = { 0 };
    uint32_t size = 4;
    if (a[1] == 1) {
        switch (a[2]) {
        case TYPE: *answer = s->type; break;
        case ERROR:
            look_at_call(s);
            *answer = -s->error;
            s->error = 0;
            break;
        case OUT_ROOM: case IN_ROOM: *answer = AT_ONCE; break;
        case WHO: size = sizeof answer; break;
        case IS_LISTENING: *answer = s->state == LISTENS; break;
        case PROTOCOL: *answer = s->protocol; break;
        case FAMILY: *answer = s->family; break;
        }
    } else if (a[1] == 6 && a[2] == 11) {
        return ENOPROTOOPT;
    } else if (a[1] == 6 && a[2] == 2) {
        *answer = 1460;               // the most in one packet
    }
    size = size < room ? size : room;
    *(uint32_t *)a[4] = size;
    return give(p, a[3], answer, size);
}

struct message {
    uint64_t name;
    uint32_t name_size, unused;
    uint64_t pieces, count, more, more_size;
    int flags, unused_too;
};

// Sends or receives a message that's in several pieces.
// shortcut: programs can't give each other open files that way
static int64_t message(struct program *p, struct socket *s, uint64_t at, int flags, int sends) {
    if (!sets(p, at, sizeof(struct message)))
        return EFAULT;
    struct message *m = (struct message *)at;
    const struct {
        uint64_t at, size;
    } *piece = (const void *)m->pieces;
    const uint64_t count = m->count;
    size_t size = 0;
    if (count > 1024 || (count && !gets(p, m->pieces, count * sizeof *piece)))
        return count > 1024 ? -90 : EFAULT;
    for (uint64_t i = 0; i < count; i++) {
        if (piece[i].size && !(sends ? gets(p, piece[i].at, piece[i].size) : sets(p, piece[i].at, piece[i].size)))
            return EFAULT;
        size += piece[i].size;
    }
    struct internet_name name = { 0 };
    char path[110];
    int64_t problem = sends && m->name && s->family == INTERNET && s->type != STREAM ? read_name(p, s, m->name, m->name_size, &name, path) : 0;
    if (problem)
        return problem;
    size = size < AT_ONCE ? size : AT_ONCE;
    uint8_t *data = memory_take(size + 1);
    if (!data)
        return ENOMEM;
    size_t done = 0;
    for (uint64_t i = 0; sends && i < count && done < size; i++) {
        const size_t some = piece[i].size < size - done ? piece[i].size : size - done;
        memcpy(data + done, (const void *)piece[i].at, some);
        done += some;
    }
    const int64_t answer = sends ? transmit(p, s, data, size, flags, name.family ? &name : NULL) : receive(p, s, data, size, flags, &name);
    done = 0;
    for (uint64_t i = 0; !sends && answer > 0 && i < count && done < (size_t)answer; i++) {
        const size_t some = piece[i].size < answer - done ? piece[i].size : answer - done;
        memcpy((void *)piece[i].at, data + done, some);
        done += some;
    }
    memory_give_back(data);
    if (!sends && answer >= 0) {
        if (m->name && name.family)
            give(p, m->name, &name, sizeof name < m->name_size ? sizeof name : m->name_size);
        m->name_size = name.family ? sizeof name : 0;
        m->more_size = 0;
        m->flags = 0;
    }
    return answer;
}

static int64_t messages(struct program *p, struct socket *s, uint64_t list, uint64_t count, int flags, int sends) {
    enum { SIZE = sizeof(struct message) + 8 };
    for (uint64_t i = 0; i < count; i++) {
        const int64_t answer = message(p, s, list + i * SIZE, i && !sends ? flags | DONT_WAIT : flags, sends);
        if (answer < 0)
            return i ? (int64_t)i : answer;
        const uint32_t size = answer;
        give(p, list + i * SIZE + sizeof(struct message), &size, 4);
    }
    return count;
}

static int64_t receive_from(struct program *p, struct socket *s, const uint64_t *a, int flags) {
    struct internet_name from = { 0 };
    if (!sets(p, a[1], a[2]) || (a[4] && !sets(p, a[5], 4)))
        return EFAULT;
    const int64_t answer = receive(p, s, (void *)a[1], a[2], flags, &from);
    if (answer >= 0 && a[4]) {
        const uint32_t room = *(const uint32_t *)a[5], whole = from.family ? sizeof from : 0;
        give(p, a[4], &from, whole < room ? whole : room);
        *(uint32_t *)a[5] = whole;
    }
    return answer;
}

static int64_t send_to(struct program *p, struct socket *s, const uint64_t *a, int flags) {
    struct internet_name to;
    char path[110];
    const int has_name = a[4] && s->type != STREAM && s->family == INTERNET;
    const int64_t problem = has_name ? read_name(p, s, a[4], a[5], &to, path) : 0;
    if (problem || !gets(p, a[1], a[2]))
        return problem ? problem : EFAULT;
    return transmit(p, s, (const void *)a[1], a[2], flags, has_name ? &to : NULL);
}

static int64_t ask(struct program *p, struct handle *h, uint64_t what, const uint64_t *a) {
    struct socket *s = h->thing;
    const int waits = !(h->flags & O_NO_WAIT);
    look_at_call(s);
    switch (what) {
    case 42: return connect(p, s, a[1], a[2], waits);
    case 43: return accept(p, s, a[1], a[2], 0, waits);
    case 44: return send_to(p, s, a, a[3] | (waits ? 0 : DONT_WAIT));
    case 45: return receive_from(p, s, a, a[3] | (waits ? 0 : DONT_WAIT));
    case 46: case 47: return message(p, s, a[1], a[2] | (waits ? 0 : DONT_WAIT), what == 46);
    case 48: return shut(s, a[1]);
    case 49: return bind(p, s, a[1], a[2]);
    case 50:
        if (s->type == PACKETS || s->type == RAW || (s->state != NEW && s->state != LISTENS))
            return EOPNOTSUPP;
        s->port = s->port ? s->port : new_port();
        s->most_waiting = a[1] < 128 ? a[1] : 128;
        s->state = LISTENS;
        return 0;
    case 51: case 52: return tell_side(p, s, what == 52, a[1], a[2]);
    case 54: return set_option(p, s, a);
    case 55: return tell_option(p, s, a);
    case 288: return accept(p, s, a[1], a[2], a[3], waits);
    case 299: case 307: return messages(p, s, a[1], a[2], a[3] | (waits ? 0 : DONT_WAIT), what == 307);
    }
    return ENOSYS;
}

int64_t sockets_ask(struct program *p, uint64_t what, const uint64_t *a) {
    if (what == 41)
        return make_socket(p, a[0], a[1], a[2]);
    if (what == 53)
        return p->is_linux ? make_two(p, a[0], a[1], a[3]) : EAFNOSUPPORT;
    if (!((what >= 42 && what <= 55) || what == 288 || what == 299 || what == 307))
        return ENOSYS;
    struct handle *h = handle_of(p, a[0]);
    if (!h || h->kind != &socket_kind)
        return h ? ENOTSOCK : EBADF;
    h->users++;                       // another thread may close it in the meantime
    const int64_t answer = ask(p, h, what, a);
    handle_drop(h);
    return answer;
}
