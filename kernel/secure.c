// Encryption, for https. BearSSL does the hard part. This gives it what it needs: the connection, the date, random numbers
// and the authorities that vouch for websites.
// shortcut: TLS 1.2 only, which nearly every website still speaks, change to another library when that ends
#include "kernel.h"
#include <bearssl.h>
#include "roots.h"

struct secure {
    struct connection *c;
    br_ssl_client_context client;
    br_x509_minimal_context judge;     // decides whether a website is who it says it is
    uint8_t buffer[BR_SSL_BUFSIZE_BIDI];
};

static volatile uint64_t noise[32];
static volatile size_t noises;

void secure_noise(void) {
    size_t i = noises++ % 32;
    noise[i] = (noise[i] << 7 | noise[i] >> 57) ^ cycles();
}

// Nobody may be able to guess the random numbers. They come from the exact times of all interrupts so far, and also from the
// processor's own random numbers if it has them. Many VMs don't.
static void collect(uint64_t seed[48]) {
    while (noises < 5 * TICKS_PER_SECOND)
        job_sleep(1);
    for (int i = 0; i < 32; i++)
        seed[i] = noise[i];
    uint32_t a = 1, b, c = 0, d;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    for (int i = 32; i < 48; i++) {
        seed[i] = cycles();
        if (c & 1 << 30) {
            uint64_t more;
            asm volatile(".byte 0x48, 0x0f, 0xc7, 0xf0" : "=a"(more) : : "cc");  // rdrand %rax
            seed[i] ^= more;
        }
    }
}

uint64_t secure_random(void) {
    uint64_t seed[48], hash[4];
    br_sha256_context sha;
    collect(seed);
    br_sha256_init(&sha);
    br_sha256_update(&sha, seed, sizeof seed);
    br_sha256_out(&sha, hash);
    return hash[0];
}

// Only the strongest ways to encrypt that BearSSL has.
static void set_up(struct secure *s) {
    static const uint16_t ways[] = {
        BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256, BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384, BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
    };
    static const br_hash_class *const hashes[] = { &br_sha256_vtable, &br_sha384_vtable, &br_sha512_vtable };
    br_ssl_engine_context *engine = &s->client.eng;
    br_ssl_client_zero(&s->client);
    br_ssl_engine_set_versions(engine, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_suites(engine, ways, sizeof ways / sizeof *ways);
    br_ssl_engine_set_default_rsavrfy(engine);
    br_ssl_engine_set_default_ecdsa(engine);
    br_ssl_engine_set_prf_sha256(engine, &br_tls12_sha256_prf);
    br_ssl_engine_set_prf_sha384(engine, &br_tls12_sha384_prf);
    br_ssl_engine_set_default_aes_gcm(engine);
    br_ssl_engine_set_default_chapol(engine);

    br_x509_minimal_init(&s->judge, &br_sha256_vtable, roots, sizeof roots / sizeof *roots);
    br_x509_minimal_set_rsa(&s->judge, br_ssl_engine_get_rsavrfy(engine));
    br_x509_minimal_set_ecdsa(&s->judge, br_ssl_engine_get_ec(engine), br_ssl_engine_get_ecdsa(engine));
    for (int i = 0; i < 3; i++) {
        br_ssl_engine_set_hash(engine, br_sha256_ID + i, hashes[i]);
        br_x509_minimal_set_hash(&s->judge, br_sha256_ID + i, hashes[i]);
    }
    // The VM's clock shows local time, which is up to 12 hours behind the time in certificates. A new one mustn't look as if
    // it isn't valid yet, so RYGAN goes by the time in 12 hours.
    uint32_t seconds, days = clock_date(&seconds);
    seconds += 12 * 3600;
    br_x509_minimal_set_time(&s->judge, days + seconds / 86400, seconds % 86400);
    br_ssl_engine_set_x509(engine, &s->judge.vtable);
    br_ssl_engine_set_buffer(engine, s->buffer, sizeof s->buffer, 1);
    uint64_t seed[48];
    collect(seed);
    br_ssl_engine_inject_entropy(engine, seed, sizeof seed);
}

// Passes on what's encrypted, in both directions, until BearSSL is ready for one of the states in `until`.
// Returns 0 if that won't happen any more.
static int pass_on(struct secure *s, unsigned until) {
    br_ssl_engine_context *engine = &s->client.eng;
    for (;;) {
        unsigned state = br_ssl_engine_current_state(engine);
        size_t size, room;
        if (state & BR_SSL_CLOSED || tcp_stopped(s->c))
            return 0;
        if (state & BR_SSL_SENDREC) {
            uint8_t *data = br_ssl_engine_sendrec_buf(engine, &size);
            if (!tcp_write(s->c, data, size))
                return 0;
            br_ssl_engine_sendrec_ack(engine, size);
            continue;
        }
        if (state & until)
            return 1;
        uint8_t *to = br_ssl_engine_recvrec_buf(engine, &room);
        if (!to)
            return 0;
        int more = tcp_read(s->c, to, room, &size);
        if (size)
            br_ssl_engine_recvrec_ack(engine, size);
        else if (more != TCP_GOES_ON)
            return 0;
        else if (until == BR_SSL_RECVAPP)
            return 1;  // secure_read() doesn't wait
        else
            job_sleep(1);
    }
}

int secure_write(struct secure *s, const void *data, size_t length) {
    br_ssl_engine_context *engine = &s->client.eng;
    for (const uint8_t *from = data; length;) {
        size_t room;
        if (!pass_on(s, BR_SSL_SENDAPP))
            return 0;
        uint8_t *to = br_ssl_engine_sendapp_buf(engine, &room);
        room = room < length ? room : length;
        memcpy(to, from, room);
        br_ssl_engine_sendapp_ack(engine, room);
        from += room;
        length -= room;
    }
    br_ssl_engine_flush(engine, 0);
    return pass_on(s, BR_SSL_SENDAPP);  // once there's room for more, all of this is on its way
}

const char *secure_start(struct secure **secure, struct connection *c, const char *host, const char *text, size_t length,
                         char problem[PROBLEM_ROOM]) {
    static const char strange[] = "RYGAN and the website can't agree on how to encrypt. The number of the problem is ";
    struct secure *s = *secure = memory_take(sizeof *s);
    if (!s)
        return "There isn't enough memory for that.\n";
    br_ssl_engine_context *engine = &s->client.eng;
    s->c = c;
    set_up(s);
    br_ssl_client_reset(&s->client, host, 0);
    if (secure_write(s, text, length))
        return NULL;
    if (tcp_stopped(c))
        return "Stopped.\n";
    switch (br_ssl_engine_last_error(engine)) {
    case BR_ERR_OK:
        return "That computer doesn't answer, or it doesn't do https.\n";
    case BR_ERR_X509_NOT_TRUSTED:
        return "Nobody that RYGAN trusts vouches for this website, so RYGAN stopped.\n";
    case BR_ERR_X509_BAD_SERVER_NAME:
        return "This isn't the website that you typed, but another one. RYGAN stopped.\n";
    case BR_ERR_X509_EXPIRED:
        return "The website's certificate isn't valid today. Is the VM's clock right?\n";
    }
    memset(problem, 0, PROBLEM_ROOM);
    memcpy(problem, strange, sizeof strange - 1);
    problem[PROBLEM_ROOM - 3] = '.';
    problem[PROBLEM_ROOM - 2] = '\n';
    char *number = digits(problem + PROBLEM_ROOM - 3, br_ssl_engine_last_error(engine), 10);
    memcpy(problem + sizeof strange - 1, number, strlen(number) + 1);
    return problem;
}

int secure_read(struct secure *s, uint8_t *to, size_t room, size_t *size) {
    br_ssl_engine_context *engine = &s->client.eng;
    *size = 0;
    if (!pass_on(s, BR_SSL_RECVAPP))  // it only counts as the end if the website said so, because anyone could cut the line
        return engine->shutdown_recv && br_ssl_engine_last_error(engine) == BR_ERR_OK ? TCP_ENDED : TCP_FAILED;
    uint8_t *from = br_ssl_engine_recvapp_buf(engine, size);
    if (!from) {
        *size = 0;
        return TCP_GOES_ON;
    }
    *size = *size < room ? *size : room;
    memcpy(to, from, *size);
    br_ssl_engine_recvapp_ack(engine, *size);
    return TCP_GOES_ON;
}

void secure_hash(const void *data, size_t size, char hex[64]) {
    br_sha256_context hash;
    uint8_t bytes[32];
    br_sha256_init(&hash);
    br_sha256_update(&hash, data, size);
    br_sha256_out(&hash, bytes);
    for (int i = 0; i < 64; i++)
        hex[i] = "0123456789abcdef"[i % 2 ? bytes[i / 2] & 15 : bytes[i / 2] >> 4];
}
