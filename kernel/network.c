// The network: gets RYGAN an address, finds others by their name and passes packets on. TCP has a file of its own, tcp.c.
// Anyone can send anything, so nothing in a packet counts before it's checked.
#include "kernel.h"

#define ETHERNET     14           // how long the different headers are
#define IP           20
#define UDP          8

#define TYPE_IP      0x0800
#define TYPE_ARP     0x0806
#define EVERYONE     0xffffffff
#define DHCP_CLIENT  68           // ports
#define DHCP_SERVER  67
#define DHCP_MAGIC   0x63825363
#define NEIGHBOURS   16
#define FORGET       (300 * TICKS_PER_SECOND)
#define QUESTIONS    32           // names that RYGAN asks for or still knows
#define KNOWN        (60 * TICKS_PER_SECOND)  // for so long

char network_lock;
static uint8_t out[PACKET];
uint8_t *const network_out = out + ETHERNET + IP;

static int works;
static uint8_t mac[6];
static uint32_t address, mask, router, name_server;

// Who on this network has which address. Asking for that is called ARP.
static struct neighbour {
    uint32_t address;
    uint8_t mac[6];
    uint64_t seen;
} neighbours[NEIGHBOURS];

static uint64_t next_dhcp;        // when to ask for an address again
static uint32_t dhcp_id;
static uint16_t ping_id;

static struct question {          // about a name, for the name server
    char name[254];
    uint16_t id, port;
    volatile int state;           // 0 while there is no answer, 1 if the name is known, -1 if it doesn't exist
    int users;                    // how many wait for it
    uint32_t address;
    uint64_t next, until;         // when to ask again, and how long the answer counts
} questions[QUESTIONS];

static volatile int ping_answered;

uint16_t get16(const uint8_t *at) {
    return at[0] << 8 | at[1];
}

uint32_t get32(const uint8_t *at) {
    return (uint32_t)get16(at) << 16 | get16(at + 2);
}

void put16(uint8_t *at, uint16_t number) {
    at[0] = number >> 8;
    at[1] = number;
}

void put32(uint8_t *at, uint32_t number) {
    put16(at, number >> 16);
    put16(at + 2, number);
}

// 0 if the data already has the right checksum in it. `sum` is for anything else that counts.
static uint16_t checksum(const uint8_t *data, size_t length, uint32_t sum) {
    for (size_t i = 0; i + 1 < length; i += 2)
        sum += get16(data + i);
    if (length % 2)
        sum += data[length - 1] << 8;
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return ~sum;
}

uint16_t network_checksum(uint32_t other, int kind, const uint8_t *data, size_t length) {
    return checksum(data, length, (address >> 16) + (address & 0xffff) + (other >> 16) + (other & 0xffff) + kind + length);
}

static int send(const uint8_t to[6], int type, size_t length) {
    memcpy(out, to, 6);
    memcpy(out + 6, mac, 6);
    put16(out + 12, type);
    return card_send(out, ETHERNET + length);
}

static void send_arp(int what, const uint8_t to[6], uint32_t their_address) {
    static const uint8_t everyone[6] = { 255, 255, 255, 255, 255, 255 };
    uint8_t *arp = out + ETHERNET;
    put32(arp, 0x00010800);  // which address goes with this one, on a network like this
    put32(arp + 4, 0x06040000 | what);
    memcpy(arp + 8, mac, 6);
    put32(arp + 14, address);
    memcpy(arp + 18, to ? to : (const uint8_t[6]){ 0 }, 6);
    put32(arp + 24, their_address);
    send(to ? to : everyone, TYPE_ARP, 28);
}

int network_send(uint32_t to, int kind, size_t length) {
    static uint16_t id;
    static uint8_t next_mac[6];
    uint32_t next = (to ^ address) & mask ? router : to;  // others are behind the router
    memset(next_mac, 255, 6);
    if (to != EVERYONE) {
        struct neighbour *known = neighbours;
        while (known < neighbours + NEIGHBOURS && (known->address != next || ticks > known->seen + FORGET))
            known++;
        if (!next || !address)
            return 0;
        if (known == neighbours + NEIGHBOURS) {
            send_arp(1, NULL, next);  // in place of what the caller wrote, so they have to write it again
            return 0;
        }
        memcpy(next_mac, known->mac, 6);
    }
    uint8_t *ip = out + ETHERNET;
    put16(ip, 0x4500);
    put16(ip + 2, IP + length);
    put16(ip + 4, id++);
    put16(ip + 6, 0);
    ip[8] = 64;  // it may go through this many routers
    ip[9] = kind;
    put16(ip + 10, 0);
    put32(ip + 12, address);
    put32(ip + 16, to);
    put16(ip + 10, checksum(ip, IP, 0));
    return send(next_mac, TYPE_IP, IP + length);
}

static int send_udp(uint32_t to, uint16_t from_port, uint16_t to_port, size_t length) {
    put16(network_out, from_port);
    put16(network_out + 2, to_port);
    put16(network_out + 4, UDP + length);
    put16(network_out + 6, 0);  // that means it has no checksum
    return network_send(to, UDP_PACKET, UDP + length);
}

void network_shout(uint16_t port, const void *data, size_t length) {
    memcpy(network_out + UDP, data, length);
    send_udp(EVERYONE, port, port, length);
}

uint32_t network_number(void) {
    return get16(mac + 4);
}

uint32_t network_address(void) {
    return address;
}

uint32_t network_name_server(void) {
    return name_server;
}

int network_tell(uint32_t to, int kind, uint16_t from_port, uint16_t to_port, const void *data, size_t length) {
    HOLD(network_lock);
    to = to == LOCAL && to_port == NAME_PORT ? name_server : to;
    memcpy(network_out + (kind == UDP_PACKET ? UDP : 0), data, length);
    return kind == UDP_PACKET ? send_udp(to, from_port, to_port, length) : network_send(to, kind, length);
}

int network_is_near(uint32_t other) {
    return address && other != address && !((other ^ address) & mask);
}

static void receive_arp(const uint8_t *arp, size_t length) {
    if (length < 28 || get32(arp) != 0x00010800 || get16(arp + 4) != 0x0604 || !address || get32(arp + 24) != address)
        return;
    uint32_t from = get32(arp + 14);
    struct neighbour *place = neighbours;  // theirs, or else the oldest one
    for (int i = 0; i < NEIGHBOURS; i++) {
        if (neighbours[i].address == from) {
            place = &neighbours[i];
            break;
        }
        if (neighbours[i].seen < place->seen)
            place = &neighbours[i];
    }
    place->address = from;
    place->seen = ticks;
    memcpy(place->mac, arp + 8, 6);
    if (get16(arp + 6) == 1)
        send_arp(2, place->mac, from);
}

// An address is only lent to RYGAN. The server first offers one (kind 1 asks for that), and then RYGAN takes it (kind 3).
static void send_dhcp(int kind, uint32_t offer, uint32_t server) {
    uint8_t *dhcp = network_out + UDP, *option = dhcp + 240;
    memset(dhcp, 0, 300);
    put32(dhcp, 0x01010600);
    put32(dhcp + 4, dhcp_id);
    put16(dhcp + 10, 0x8000);  // RYGAN has no address yet, so the answer has to go to everyone
    memcpy(dhcp + 28, mac, 6);
    put32(dhcp + 236, DHCP_MAGIC);
    memcpy(option, (const uint8_t[]){ 53, 1, kind, 55, 3, 1, 3, 6 }, 8);  // it also needs the mask, router and name server
    option += 8;
    if (kind == 3) {
        put16(option, 50 << 8 | 4);
        put32(option + 2, offer);
        put16(option + 6, 54 << 8 | 4);
        put32(option + 8, server);
        option += 12;
    }
    memcpy(option, "\x0c\x05rygan\xff", 8);
    send_udp(EVERYONE, DHCP_CLIENT, DHCP_SERVER, 300);
}

static void receive_dhcp(const uint8_t *dhcp, size_t length) {
    if (length < 240 || dhcp[0] != 2 || get32(dhcp + 4) != dhcp_id || get32(dhcp + 236) != DHCP_MAGIC)
        return;
    for (int i = 0; i < 6; i++)
        if (dhcp[28 + i] != mac[i])
            return;
    uint32_t offer = get32(dhcp + 16), values[256] = { 0 };
    int kind = 0;
    for (size_t at = 240; at + 1 < length && dhcp[at] != 255;) {
        if (!dhcp[at]) {
            at++;
            continue;
        }
        size_t size = dhcp[at + 1];
        if (at + 2 + size > length)
            return;
        if (dhcp[at] == 53 && size)
            kind = dhcp[at + 2];
        if (size >= 4)
            values[dhcp[at]] = get32(dhcp + at + 2);
        at += 2 + size;
    }
    if (kind == 2 && offer)
        send_dhcp(3, offer, values[54]);
    if (kind == 5 && offer) {
        address = offer;
        mask = values[1];
        router = values[3];
        name_server = values[6];
        // Half the time it's lent for, and a minute at least.
        next_dhcp = ticks + (uint64_t)(values[51] < 120 ? 120 : values[51]) * TICKS_PER_SECOND / 2;
        dhcp_id = 0;  // that was it, until the next time
    }
}

// Goes past a name and returns where the next thing starts. That's `length` if the packet is too short.
static size_t skip_name(const uint8_t *dns, size_t length, size_t at) {
    while (at < length && dns[at] && dns[at] < 64)
        at += 1 + dns[at];
    at += at < length && dns[at] ? 2 : 1;  // the rest of a name can be a pointer to another name
    return at < length ? at : length;
}

static void receive_dns(struct question *q, const uint8_t *dns, size_t length) {
    if (q->state || length < 12 || get16(dns) != q->id || !(dns[2] & 0x80))
        return;
    size_t at = 12;
    for (int left = get16(dns + 4); left && at < length; left--)
        at = skip_name(dns, length, at) + 4;
    for (int left = get16(dns + 6); left && at < length; left--) {
        at = skip_name(dns, length, at);
        if (at + 10 > length)
            break;
        size_t size = get16(dns + at + 8);
        if (get32(dns + at) == 0x00010001 && size == 4 && at + 14 <= length) {  // an address, on the internet
            q->address = get32(dns + at + 10);
            q->until = ticks + KNOWN;
            q->state = q->address ? 1 : -1;  // 0.0.0.0 is how name servers say that a name is blocked
            return;
        }
        at += 10 + size;
    }
    q->state = -1;
}

static void receive_udp(uint32_t from, const uint8_t *udp, size_t length) {
    if (length < UDP || get16(udp + 4) < UDP || get16(udp + 4) > length)
        return;
    length = get16(udp + 4);
    if (get16(udp + 6) && address && get16(udp + 2) != DHCP_CLIENT && network_checksum(from, UDP_PACKET, udp, length))
        return;
    if (get16(udp) == DHCP_SERVER && get16(udp + 2) == DHCP_CLIENT)
        receive_dhcp(udp + UDP, length - UDP);
    for (struct question *q = questions; q < questions + QUESTIONS; q++)
        if (from == name_server && get16(udp) == NAME_PORT && q->port && get16(udp + 2) == q->port)
            receive_dns(q, udp + UDP, length - UDP);
    if (get16(udp + 2) == FRIENDS_PORT)
        friends_receive(from, udp + UDP, length - UDP);
    if (from == name_server && get16(udp) == NAME_PORT)
        sockets_receive(UDP_PACKET, LOCAL, NAME_PORT, get16(udp + 2), udp + UDP, length - UDP);
    sockets_receive(UDP_PACKET, from, get16(udp), get16(udp + 2), udp + UDP, length - UDP);
}

static void receive_icmp(uint32_t from, const uint8_t *icmp, size_t length) {
    if (length < 8 || checksum(icmp, length, 0))
        return;
    if (icmp[0] == 8) {  // someone wants to know whether RYGAN is there
        memcpy(network_out, icmp, length);
        put32(network_out, 0);
        put16(network_out + 2, checksum(network_out, length, 0));
        network_send(from, PING_PACKET, length);
    }
    if (icmp[0] == 0 && get16(icmp + 4) == ping_id)
        ping_answered = 1;
}

// shortcut: ignores packets that arrive in parts, put them together if RYGAN ever talks to someone who needs that
static void receive_ip(const uint8_t *ip, size_t length) {
    if (length < IP || ip[0] >> 4 != 4)
        return;
    size_t header = (ip[0] & 15) * 4, all = get16(ip + 2);
    if (header < IP || all < header || all > length || checksum(ip, header, 0) || get16(ip + 6) & 0x3fff)
        return;
    uint32_t from = get32(ip + 12), to = get32(ip + 16);
    if (ip[9] == UDP_PACKET && (to == address || to == EVERYONE || dhcp_id))
        receive_udp(from, ip + header, all - header);
    if (!address || to != address)
        return;
    if (ip[9] == PING_PACKET)
        receive_icmp(from, ip + header, all - header);
    if (ip[9] == PING_PACKET)
        sockets_receive(PING_PACKET, from, 0, 0, ip, all);
    if (ip[9] == TCP_PACKET)
        tcp_receive(from, ip + header, all - header);
}

static void work(void) {
    static uint8_t packet[PACKET];
    for (;; job_sleep(1)) {
        HOLD(network_lock);
        for (size_t length; (length = card_receive(packet)); job_wake()) {
            if (length < ETHERNET)
                continue;
            if (get16(packet + 12) == TYPE_ARP)
                receive_arp(packet + ETHERNET, length - ETHERNET);
            if (get16(packet + 12) == TYPE_IP)
                receive_ip(packet + ETHERNET, length - ETHERNET);
        }
        if (ticks >= next_dhcp) {
            dhcp_id = cycles() | 1;
            next_dhcp = ticks + 3 * TICKS_PER_SECOND;
            send_dhcp(1, 0, 0);
        }
        tcp_tick();
        friends_tick();
    }
}

void network_start(void) {
    works = card_start(mac);
    print(works ? "Network: on. Type network to see RYGAN's address.\n"
                : "Network: none. RYGAN needs an Intel E1000 network card.\n");
    friends_start();
    if (!works)
        return;
    job_start(work, NULL);
    website_start();
}

void network_print_address(uint32_t number) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        print_number(number >> shift & 255);
        if (shift)
            print(".");
    }
}

const char *network_problem(void) {
    return !works ? "RYGAN has no network card. In Proxmox, add one with the model Intel E1000, then stop and start the VM.\n"
        : !address ? "RYGAN has no address yet. Your router should give it one within a few seconds.\n" : NULL;
}

void network_print_website(void) {
    print("http://");
    network_print_address(address);
}

void network_print(void) {
    const char *problem = network_problem();
    if (problem) {
        print(problem);
        return;
    }
    print("Address:     ");
    network_print_address(address);
    print("\nRouter:      ");
    network_print_address(router);
    print("\nName server: ");
    network_print_address(name_server);
    print("\nWebsite:     ");
    network_print_website();
    print(" (type that in a browser on your PC)\n");
    friends_print();
}

// Reads an address like 192.168.1.10. Returns 0 if it's something else.
static uint32_t read_address(const char *text) {
    uint32_t number = 0;
    for (int part = 0; part < 4; part++) {
        uint32_t value = 0, count = 0;
        for (; *text >= '0' && *text <= '9' && count < 3; count++)
            value = value * 10 + *text++ - '0';
        if (!count || value > 255 || *text++ != (part < 3 ? '.' : 0))
            return 0;
        number = number << 8 | value;
    }
    return number;
}

// Returns why nobody can ask that, or NULL.
static const char *send_question(const struct question *q) {
    uint8_t *dns = network_out + UDP, *part = dns + 12, *at = part + 1;
    memset(dns, 0, 12);
    put16(dns, q->id);
    dns[2] = 1;  // the server should ask other servers if it has to
    dns[5] = 1;  // that's how many questions there are
    for (const char *c = q->name;; c++) {  // each part of the name comes after its length
        if (*c && *c != '.') {
            *at++ = *c;
            continue;
        }
        *part = at - part - 1;
        if (!*part || *part > 63)
            return "That isn't the name of a computer.\n";
        part = at++;
        if (!*c)
            break;
    }
    *part = 0;
    put32(at, 0x00010001);
    send_udp(name_server, q->port, NAME_PORT, at + 4 - dns);
    return NULL;
}

// The question about this name that someone asks already or that has an answer, or else a new one. NULL if there are too many.
static struct question *question_about(const char *name) {
    struct question *free = NULL;
    for (struct question *q = questions; q < questions + QUESTIONS; q++) {
        if (same(q->name, name) && (q->state ? q->state == 1 && ticks < q->until : q->users))
            return q;
        if (!q->users && (!free || q->until < free->until))
            free = q;
    }
    if (free) {
        *free = (struct question){ .id = cycles(), .port = 49152 + cycles() / 64 % 16384 };
        memcpy(free->name, name, strlen(name) + 1);
    }
    return free;
}

const char *network_find(const char *name, uint32_t *found, const volatile int *stop) {
    const char *problem = network_problem();
    if (problem || (*found = read_address(name)))
        return problem;
    if (strlen(name) >= sizeof questions->name)
        return "That name is too long.\n";
    struct question *q;
    {
        HOLD(network_lock);
        if (!(q = question_about(name)))
            return "RYGAN looks for too many names at once.\n";
        q->users++;
    }
    for (const uint64_t start = ticks; !problem && !q->state && !*stop && ticks < start + 5 * TICKS_PER_SECOND; job_sleep(1)) {
        HOLD(network_lock);
        if (ticks >= q->next) {  // the first one can get lost while RYGAN looks for the way
            q->next = ticks + (q->next ? TICKS_PER_SECOND : 10);
            problem = send_question(q);
        }
    }
    HOLD(network_lock);
    q->users--;
    *found = q->address;
    return problem ? problem : q->state == 1 ? NULL : *stop ? "Stopped.\n" : q->state ? "There is no computer with that name.\n"
        : "The name server doesn't answer, so RYGAN can't look up names.\n";
}

void network_ping(const char *name) {
    keyboard_escape = 0;
    uint32_t to;
    const char *problem = *name ? network_find(name, &to, &keyboard_escape) : "Type ping and a name or an address, like: ping example.com\n";
    if (problem) {
        print(problem);
        return;
    }
    ping_answered = 0;
    ping_id = cycles();
    uint64_t start = 0;
    for (int tries = 0; tries < 5 && !ping_answered && !keyboard_escape; tries++) {
        {
            HOLD(network_lock);
            put32(network_out, 0x08000000);
            put16(network_out + 4, ping_id);
            put16(network_out + 6, tries);
            put16(network_out + 2, checksum(network_out, 8, 0));
            start = ticks;
            if (!network_send(to, PING_PACKET, 8))
                start = 0;
        }
        for (uint64_t end = ticks + (start ? TICKS_PER_SECOND : 10); ticks < end && !ping_answered && !keyboard_escape;)
            job_sleep(1);
    }
    uint64_t took = ticks - start;
    network_print_address(to);
    if (ping_answered) {
        print(" answered in about ");
        print_number(took * 1000 / TICKS_PER_SECOND);
        print(" ms.\n");
    } else {
        print(" doesn't answer.\n");
    }
}
