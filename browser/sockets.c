// Lines between a page and a server that stay open in both directions. Websites call them WebSockets. Everything on them is in
// frames, and each of those starts with what's in it and how long it is. The standard is RFC 6455.
#include "script.h"
#include <sys/random.h>

#define MOST_MESSAGE (32 << 20)  // bytes
#define PATIENCE     60000       // so many milliseconds, a page waits for the other side to say goodbye, too, and then for the end of the connection

enum { GOES_ON, TEXT_FRAME, BYTES_FRAME, GOODBYE = 8, PING, PONG };  // what can be in a frame
enum { LAST = 0x80, UNKNOWN = 0x70, MASKED = 0x80 };                 // bits of its first two bytes
enum { NO_CODE = 1005, LOST = 1006 };                                // what a page hears if the other side gave no reason

struct socket {
    struct bytes in, out, message;
    size_t read, sent;           // so much of the first two is done
    size_t waiting;              // how many bytes from scripts are still in `out`
    int kind;                    // of the message whose last part isn't here yet, or 0
    int is_told;                 // scripts know that it's open
    int says_goodbye, heard_goodbye;
    int code;                    // that's why it ends
    char reason[126];
    int is_broken;               // someone broke the rules
    double ends_at;              // from then on, nobody waits any more. 0 is never
};

struct socket *socket_new(void) { return heap_take(sizeof(struct socket)); }

void socket_forget(struct socket *s) {
    if (!s)
        return;
    free(s->in.items);
    free(s->out.items);
    free(s->message.items);
    heap_give_back(s, sizeof *s);
}

void socket_read(struct socket *s, const uint8_t *data, size_t size) {
    if (s->read)
        memmove(s->in.items, s->in.items + s->read, s->in.count -= s->read);
    s->read = 0;
    bytes_add(&s->in, data, size);
}

const uint8_t *socket_out(const struct socket *s, size_t *size) {
    *size = s->out.count - s->sent;
    return *size ? s->out.items + s->sent : NULL;
}

void socket_sent(struct socket *s, size_t size) {
    s->sent += size;
    s->waiting = s->waiting < s->out.count - s->sent ? s->waiting : s->out.count - s->sent;
    if (s->sent == s->out.count)
        s->sent = s->out.count = 0;
}

// Everything that goes to a server is mixed with random numbers, so that a page can't choose what it looks like on its way.
static void say(struct socket *s, int kind, const uint8_t *data, size_t size) {
    uint8_t start[14] = { LAST | kind, MASKED | (size < 126 ? size : size < 65536 ? 126 : 127) }, *mask;
    const int more = size < 126 ? 0 : size < 65536 ? 2 : 8;
    for (int i = 0; i < more; i++)
        start[2 + i] = (uint64_t)size >> 8 * (more - 1 - i);
    if (getrandom(mask = start + 2 + more, 4, 0) != 4)
        page_failed("There are no random numbers.");
    bytes_add(&s->out, start, 6 + more);
    const size_t at = s->out.count;
    bytes_add(&s->out, data, size);
    for (size_t i = 0; i < size; i++)
        s->out.items[at + i] ^= mask[i % 4];
}

static void say_goodbye(struct socket *s, int code, const char *reason) {
    uint8_t text[125] = { code >> 8, code };
    const size_t length = code == NO_CODE ? 0 : 2 + strlen(strncpy((char *)text + 2, reason, sizeof text - 3));
    say(s, GOODBYE, text, length);
    s->says_goodbye = 1;
    s->ends_at = clock_now() + PATIENCE;
}

// How long the next frame is, with its start. 0 if some of it isn't here yet, and -1 if that can't be right.
static int64_t next_frame(const struct socket *s, size_t *start) {
    const uint8_t *b = s->in.items + s->read;
    const size_t size = s->in.count - s->read;
    if (size < 2)
        return 0;
    const int kind = b[0] & 15, more = (b[1] & 127) == 126 ? 2 : (b[1] & 127) == 127 ? 8 : 0;
    uint64_t length = more ? 0 : b[1] & 127;
    if (b[0] & UNKNOWN || b[1] & MASKED || (kind > BYTES_FRAME && kind < GOODBYE) || kind > PONG || (kind >= GOODBYE && (more || !(b[0] & LAST))))
        return -1;
    if (size < 2u + more)
        return 0;
    for (int i = 0; i < more; i++)
        length = length << 8 | b[2 + i];
    *start = 2 + more;
    return length + s->message.count > MOST_MESSAGE ? -1 : size < *start + length ? 0 : (int64_t)(*start + length);
}

int socket_has_news(const struct socket *s) {
    size_t start;
    return next_frame(s, &start) != 0;
}

static void tell(int number, const char *what, JSValue a, JSValue b, JSValue c, JSValue d) {
    script_hook(HOOK_socket, 6, (JSValue[]){ JS_NewInt32(scripts, number), JS_NewString(scripts, what), a, b, c, d });
}

// Whether a frame can come now: the next part of a message only after its first one, and a goodbye with both halves of its code.
static int fits(const struct socket *s, int kind, const uint8_t *data, size_t size) {
    if (kind == GOODBYE)
        return size != 1 && is_utf8(data + 2, size > 2 ? size - 2 : 0);
    return kind > GOODBYE || (kind == GOES_ON) == (s->kind != 0);
}

// Reads the frame that's next. Returns whether that's news for scripts.
static int read_frame(struct socket *s, int number) {
    size_t start = 0;
    const int64_t length = next_frame(s, &start);
    const uint8_t *frame = s->in.items + s->read, *data = frame + start;
    const int kind = length > 0 ? frame[0] & 15 : -1, is_last = length > 0 && frame[0] & LAST;
    const size_t size = length - start;
    if (length <= 0 || !fits(s, kind, data, size)) {
        s->is_broken = 1;
        return 0;
    }
    s->read += length;
    if (kind == PING && !s->says_goodbye)
        say(s, PONG, data, size);
    if (kind == GOODBYE) {
        s->code = size ? data[0] << 8 | data[1] : NO_CODE;
        memcpy(s->reason, data + 2, size > 2 ? size - 2 : 0);
        s->heard_goodbye = 1;
        if (!s->says_goodbye)
            say_goodbye(s, s->code, "");
        tell(number, "closing", JS_UNDEFINED, JS_UNDEFINED, JS_UNDEFINED, JS_UNDEFINED);
        return 1;
    }
    if (kind >= GOODBYE)
        return 0;
    s->kind = kind ? kind : s->kind;
    bytes_add(&s->message, data, size);
    if (!is_last)
        return 0;
    const int is_bytes = s->kind == BYTES_FRAME;
    s->kind = 0;
    if (!is_bytes && !is_utf8(s->message.items, s->message.count)) {
        s->is_broken = 1;
        return 0;
    }
    const JSValue message = is_bytes ? bytes_new(scripts, s->message.items, s->message.count)
                                     : JS_NewStringLen(scripts, (const char *)s->message.items, s->message.count);
    s->message.count = 0;
    tell(number, "message", message, JS_UNDEFINED, JS_UNDEFINED, JS_UNDEFINED);
    return 1;
}

int socket_tell(struct socket *s, int number, const char *protocol, int is_gone) {
    if (protocol && !s->is_told) {
        s->is_told = 1;
        tell(number, "open", JS_NewString(scripts, protocol), JS_UNDEFINED, JS_UNDEFINED, JS_UNDEFINED);
        return 1;
    }
    while (protocol && !s->heard_goodbye && !s->is_broken && socket_has_news(s))
        if (read_frame(s, number))
            return 1;
    if (!is_gone && !s->is_broken && !(s->ends_at && clock_now() > s->ends_at))
        return 0;
    const int is_clean = s->heard_goodbye && !s->is_broken;
    const JSValue reason = JS_NewString(scripts, is_clean ? s->reason : ""), code = JS_NewInt32(scripts, is_clean ? s->code : LOST);
    const JSValue has_failed = JS_NewBool(scripts, s->is_broken || !protocol);
    tell(number, "close", code, reason, JS_NewBool(scripts, is_clean), has_failed);
    return -1;
}

#define UNUSED (void)ctx, (void)this, (void)argc, (void)argv

static struct socket *socket_for(JSContext *ctx, JSValueConst value) {
    int32_t number = 0;
    return JS_ToInt32(ctx, &number, value) ? NULL : net_socket(number);
}

FUNCTION(send_socket) {            // bytes, and whether they're a text
    UNUSED;
    struct socket *s = socket_for(ctx, argv[0]);
    size_t size = 0;
    const uint8_t *bytes = bytes_in(ctx, argv[1], &size);
    if (!s || (!bytes && size) || s->says_goodbye)
        return JS_UNDEFINED;
    say(s, JS_ToBool(ctx, argv[2]) ? TEXT_FRAME : BYTES_FRAME, bytes, size);
    s->waiting += size;
    return JS_UNDEFINED;
}

FUNCTION(rest_of_socket) {         // how many bytes RYGAN hasn't sent yet
    UNUSED;
    const struct socket *s = socket_for(ctx, argv[0]);
    return JS_NewInt64(ctx, s ? s->waiting : 0);
}

FUNCTION(close_socket) {           // with a code and a reason. Without a code, nobody waits for the other side
    UNUSED;
    struct socket *s = socket_for(ctx, argv[0]);
    int32_t code = 0;
    const char *reason = JS_ToCString(ctx, argv[2]);
    if (s && reason && !JS_ToInt32(ctx, &code, argv[1]) && !s->says_goodbye) {
        if (code)
            say_goodbye(s, code, reason);
        else
            s->is_broken = 1;
    }
    JS_FreeCString(ctx, reason);
    return JS_UNDEFINED;
}

const struct functions socket_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("sendSocket", 3, send_socket), JS_CFUNC_DEF("restOfSocket", 1, rest_of_socket), JS_CFUNC_DEF("closeSocket", 3, close_socket)),
    { 0 }
};
