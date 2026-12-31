// What scripts get from the web. All the rules between websites are in here, because a page can change everything that's written
// in JavaScript. They're the same as in other browsers: a page can send to another website what a form could send there, too. It
// only sees the answer if that one allows it, and before it sends anything else, RYGAN asks that one first. The standard calls
// this CORS.
#include "script.h"
#include <stdio.h>
#include <strings.h>

#define MOST_MOVES 20            // an answer can say that it's somewhere else now, but not again and again
#define LONGEST    60000         // so many milliseconds, a script can wait for an answer without doing anything else

enum mode { ONLY_HERE, WITH_PERMISSION, BLINDLY };  // "same-origin", "cors" and "no-cors"
enum cookies { NO_COOKIES, OWN_COOKIES, ALL_COOKIES };  // "omit", "same-origin" and "include"
enum moves { FOLLOWS, FAILS, STAYS };               // "follow", "error" and "manual"

static struct request {
    struct request *next;
    int number;
    enum mode mode;
    enum cookies cookies;
    enum moves moves;
    char address[ADDRESS_ROOM], method[16];
    char *lines;                 // for the start of the question, each with \r\n at its end, and 0 after the last one
    size_t lines_room;
    uint8_t *body;               // or NULL
    size_t size;
    int is_foreign;              // it has been at another website
    int is_nameless;             // and so often that the next one doesn't get to know whose page this is
    int asks_first;              // whether the other website allows it. That's a question of its own
    int is_out;                  // RYGAN is getting the answer
    int moved;                   // how often
    int is_done;
    uint8_t *data;               // all of the answer, with 0 after it, or NULL if there is none
    size_t start, end;           // where its body is
} *requests;                     // the oldest one is the first
static int last_number;

struct words { const char *at; size_t length; };

static int is(struct words p, const char *text) { return p.at && same(p.at, p.length, text); }
static int is_exactly(struct words p, const char *text) { return p.length == strlen(text) && !strncmp(p.at, text, p.length); }

static int is_one_of(struct words p, const char *names) {  // with a blank between them
    for (size_t length; *names; names += length + (names[length] == ' ')) {
        length = strcspn(names, " ");
        if (p.length == length && !strncasecmp(p.at, names, length))
            return 1;
    }
    return 0;
}

static struct words trim(const char *from, const char *end) {
    while (from < end && is_blank(*from))
        from++;
    while (end > from && is_blank(end[-1]))
        end--;
    return (struct words){ from, end - from };
}

// Reads the next line of a header, like "Name: value". Returns 0 after the last one.
static int next_line(const char **at, struct words *name, struct words *value) {
    for (;;) {
        const char *line = *at, *end = line + strcspn(line, "\r\n"), *colon = memchr(line, ':', end - line);
        if (end == line)
            return 0;
        *at = end + (*end == '\r');
        *at += **at == '\n';
        if (!colon)
            continue;
        *name = trim(line, colon);
        *value = trim(colon + 1, end);
        return 1;
    }
}

static const char *header_of(const struct request *r) {  // without the first line
    const char *data = (const char *)r->data, *end = strchr(data, '\n');
    return end ? end + 1 : "";
}

static struct words value_of(const char *header, const char *wanted) {  // nothing if there's none, or more than one
    struct words name, value, found = { NULL, 0 };
    while (next_line(&header, &name, &value))
        if (is(name, wanted)) {
            if (found.at)
                return (struct words){ NULL, 0 };
            found = value;
        }
    return found;
}

static int lists(const char *header, const char *wanted, struct words word) {  // whether a line like "Wanted: one, word, three" has it
    struct words name, value;
    while (next_line(&header, &name, &value))
        for (const char *at = value.at, *end = at + value.length, *comma; is(name, wanted) && at < end; at = comma + 1) {
            comma = memchr(at, ',', end - at);
            comma = comma ? comma : end;
            const struct words one = trim(at, comma);
            if (one.length == word.length && !strncasecmp(one.at, word.at, word.length))
                return 1;
        }
    return 0;
}

// Which website an address belongs to, like https://example.com:8080. Others may know that much about a page.
static size_t website_of(char to[ADDRESS_ROOM], const char *address) {
    const char *from = address, *end = path_in(address), *port = memchr(from + scheme_of(from), ':', end - from - scheme_of(from));
    size_t length = 0;
    if (port && (port + 1 == end || atoi(port + 1) == (scheme_of(address) == 8 ? 443 : 80)))
        end = port;
    if (scheme_of(address))
        for (; from < end && length < ADDRESS_ROOM - 1; from++)
            to[length++] = small(*from);
    to[length] = 0;
    return length;
}

int same_website(const char *a, const char *b) {
    char first[ADDRESS_ROOM], second[ADDRESS_ROOM];
    return website_of(first, a) && website_of(second, b) && !strcmp(first, second);
}

// Browsers and what's between them and a website rely on these lines, so a page can't write them itself.
static int is_ours(struct words name, struct words value) {
    return is_one_of(name, "accept-charset accept-encoding access-control-request-headers access-control-request-method connection content-length cookie "
                           "cookie2 date dnt expect host keep-alive origin referer set-cookie te trailer transfer-encoding upgrade user-agent via")
           || (name.length >= 6 && !strncasecmp(name.at, "proxy-", 6)) || (name.length >= 4 && !strncasecmp(name.at, "sec-", 4))
           || (is_one_of(name, "x-http-method x-http-method-override x-method-override") && is_one_of(value, "connect trace track"));
}

// Whether a page without scripts could send this line to another website, too.
static int is_usual(struct words name, struct words value) {
    if (value.length > 128)
        return 0;
    if (is_one_of(name, "accept-language content-language")) {
        for (size_t i = 0; i < value.length; i++)
            if (!is_letter(value.at[i]) && !is_digit(value.at[i]) && !strchr(" *,-.;=", value.at[i]))
                return 0;
        return 1;
    }
    for (size_t i = 0; i < value.length; i++)
        if (((uint8_t)value.at[i] < ' ' && value.at[i] != '\t') || strchr("\"():<>?@[\\]{}\x7f", value.at[i]))
            return 0;
    const char *end = memchr(value.at, ';', value.length);
    return is(name, "accept") || (is(name, "content-type") && is_one_of(trim(value.at, end ? end : value.at + value.length),
                                                                        "application/x-www-form-urlencoded multipart/form-data text/plain"));
}

static int is_usual_method(const char *method) { return !strcmp(method, "GET") || !strcmp(method, "HEAD") || !strcmp(method, "POST"); }

static int is_usual_request(const struct request *r) {
    const char *at = r->lines;
    struct words name, value;
    size_t length = 0;
    int is_fine = is_usual_method(r->method);
    while (is_fine && next_line(&at, &name, &value))
        is_fine = is_usual(name, value), length += value.length;
    return is_fine && length <= 1024;
}

static void drop_lines(struct request *r, const char *names) {
    const char *at = r->lines;
    char *to = r->lines;
    struct words name, value;
    for (const char *line = at; next_line(&at, &name, &value); line = at)
        if (!is_one_of(name, names)) {
            memmove(to, line, at - line);
            to += at - line;
        }
    *to = 0;
}

static struct request *find(int number) {
    struct request *r = requests;
    while (r && r->number != number)
        r = r->next;
    return r;
}

int net_waits_for(int number) {
    const struct request *r = find(number);
    return r && r->is_out;
}

static void forget(struct request *r) {
    struct request **at = &requests;
    while (*at != r)
        at = &(*at)->next;
    *at = r->next;
    free(r->data);
    heap_give_back(r->lines, r->lines_room);
    heap_give_back(r->body, r->size);
    heap_give_back(r, sizeof *r);
}

void net_forget(void) {
    while (requests)
        forget(requests);
}

static void give_up(struct request *r, const char *why) {
    if (getenv("CONSOLE"))       // that's only there on a developer's computer
        fprintf(stderr, "%s %s: %s\n", r->method, r->address, why);
    free(r->data);
    r->data = NULL;
    r->is_done = 1;
}

// Looks up what the rules are for the place where it goes now. Returns why it can't go there, or NULL.
static const char *look_at_address(struct request *r) {
    if (!scheme_of(r->address))
        return "That isn't the address of a website.";
    if (starts(now.address, "https://") && !starts(r->address, "https://"))
        return "Everyone could read and change that on its way, so a page with https can't have it.";
    r->is_foreign |= !same_website(r->address, now.address);
    if (r->is_foreign && (r->mode == ONLY_HERE || (r->mode == BLINDLY && r->moves != FOLLOWS)))
        return "That's another website.";
    r->asks_first = r->is_foreign && r->mode == WITH_PERMISSION && !is_usual_request(r);
    return NULL;
}

static int has_cookies(const struct request *r) { return r->cookies == ALL_COOKIES || (r->cookies == OWN_COOKIES && !r->is_foreign); }

// Puts the next one that has to go out into an order for RYGAN. Returns its number, or 0 if there is none.
int net_next(struct wanted *w) {
    static char lines[LINES_ROOM];
    struct request *r = requests;
    while (r && (r->is_out || r->is_done))
        r = r->next;
    if (!r)
        return 0;
    char website[ADDRESS_ROOM];
    size_t length = 0;
    const int has_origin = (r->is_foreign && r->mode == WITH_PERMISSION) || (strcmp(r->method, "GET") && strcmp(r->method, "HEAD"));
    website_of(website, now.address);
    if (has_origin)
        length = snprintf(lines, 300, "Origin: %s\r\n", r->is_nameless ? "null" : website);
    if (r->asks_first) {
        length += sprintf(lines + length, "Access-Control-Request-Method: %s\r\n", r->method);
        struct words name, value;
        int count = 0;
        for (const char *at = r->lines; next_line(&at, &name, &value);)
            if (!is_usual(name, value)) {
                length += sprintf(lines + length, "%s", count++ ? "," : "Access-Control-Request-Headers: ");
                for (size_t i = 0; i < name.length; i++)
                    lines[length++] = small(name.at[i]);
            }
        length += sprintf(lines + length, "%s", count ? "\r\n" : "");
    } else {
        length += sprintf(lines + length, "%s", r->lines);
    }
    *w = (struct wanted){ .is_form = !r->asks_first && (r->body || !strcmp(r->method, "POST") || !strcmp(r->method, "PUT")), .body = (uint64_t)r->body,
                          .size = r->size, .lines = (uint64_t)lines, .lines_size = length, .no_cookies = r->asks_first || !has_cookies(r), .one_answer = 1 };
    strcpy(w->address, r->address);
    strcpy(w->from, now.address);
    strcpy(w->method, r->asks_first ? "OPTIONS" : r->method);
    r->is_out = 1;
    return r->number;
}

static int status_of(const struct request *r) { return atoi((const char *)r->data + strcspn((const char *)r->data, " ")); }

// Whether the other website lets this page see its answer.
static int may_see(const struct request *r) {
    const char *header = header_of(r);
    const struct words who = value_of(header, "access-control-allow-origin");
    char website[ADDRESS_ROOM];
    if (r->is_nameless)
        strcpy(website, "null");
    else
        website_of(website, now.address);
    if (!who.at || (r->cookies != ALL_COOKIES && is(who, "*")))
        return who.at != NULL;
    return is_exactly(who, website) && (r->cookies != ALL_COOKIES || is_exactly(value_of(header, "access-control-allow-credentials"), "true"));
}

// Whether it allows the question that comes next.
static int may_send(const struct request *r) {
    const char *header = header_of(r), *at = r->lines;
    const struct words all = { "*", 1 }, method = { r->method, strlen(r->method) };
    if (!is_usual_method(r->method) && !lists(header, "access-control-allow-methods", method)
        && (r->cookies == ALL_COOKIES || !lists(header, "access-control-allow-methods", all)))
        return 0;
    struct words name, value;
    while (next_line(&at, &name, &value))
        if (!is_usual(name, value) && !lists(header, "access-control-allow-headers", name)
            && (r->cookies == ALL_COOKIES || !lists(header, "access-control-allow-headers", all)))
            return 0;
    return 1;
}

static int has_moved(const struct request *r) {
    const int status = status_of(r);
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

// Goes on to where the answer says that it is now. Returns why that's impossible, or NULL.
static const char *move(struct request *r, struct words to) {
    const int status = status_of(r);
    char there[ADDRESS_ROOM], link[ADDRESS_ROOM];
    if (to.length >= sizeof link || ++r->moved > MOST_MOVES)
        return "It moves again and again.";
    memcpy(there, r->address, sizeof there);
    memcpy(link, to.at, to.length);
    link[to.length] = 0;
    if (!follow_link(there, link))
        return "It moved to an address that makes no sense.";
    if ((status < 303 && !strcmp(r->method, "POST")) || (status == 303 && strcmp(r->method, "GET") && strcmp(r->method, "HEAD"))) {
        strcpy(r->method, "GET");
        heap_give_back(r->body, r->size);
        r->body = NULL, r->size = 0;
        drop_lines(r, "content-encoding content-language content-location content-type");
    }
    if (!same_website(there, r->address)) {
        drop_lines(r, "authorization");  // that's only for the first website
        r->is_nameless |= !same_website(r->address, now.address);
    }
    memcpy(r->address, there, sizeof there);
    free(r->data);
    r->data = NULL;
    return look_at_address(r);
}

static const char *look_at_answer(struct request *r) {
    if (r->is_foreign && r->mode == WITH_PERMISSION && !may_see(r))
        return "The other website doesn't let this page see its answer.";
    if (r->asks_first) {
        if (status_of(r) / 100 != 2 || !may_send(r))
            return "The other website doesn't allow that.";
        r->asks_first = 0;
        free(r->data);
        r->data = NULL;
        return NULL;
    }
    const struct words to = value_of(header_of(r), "location");
    if (has_moved(r) && r->moves == FAILS)
        return "It's somewhere else now, and the page doesn't want that.";
    if (has_moved(r) && r->moves == FOLLOWS && to.at)
        return move(r, to);
    r->is_done = 1;
    return NULL;
}

// Takes over what came for a request, or NULL.
void net_take(int number, uint8_t *data, const struct fetched *f) {
    struct request *r = find(number);
    if (!r) {
        free(data);
        return;
    }
    r->is_out = 0;
    r->data = data, r->start = f->body, r->end = f->size;
    const char *problem = !data ? "There isn't enough memory for the answer." : *f->problem ? f->problem : look_at_answer(r);
    if (problem)
        give_up(r, problem);
}

// Pages never get to see cookies that a website wants to hide, and only what another website shows them.
static int can_be_seen(const struct request *r, struct words name) {
    const char *header = header_of(r);
    return !is_one_of(name, "set-cookie set-cookie2")
           && (!r->is_foreign || is_one_of(name, "cache-control content-language content-length content-type expires last-modified pragma")
               || lists(header, "access-control-expose-headers", name)
               || (r->cookies != ALL_COOKIES && lists(header, "access-control-expose-headers", (struct words){ "*", 1 })));
}

// What scripts get to know: [kind, status, its name, the lines of the header, the address, whether it has moved, the bytes], or null.
static JSValue answer_of(JSContext *ctx, const struct request *r) {
    if (!r->data)
        return JS_NULL;
    const int is_away = has_moved(r) && r->moves == STAYS, is_hidden = is_away || (r->is_foreign && r->mode == BLINDLY);
    const char *at = header_of(r), *words = (const char *)r->data + strcspn((const char *)r->data, " ");
    chars lines = { 0 };
    struct words name, value;
    while (!is_hidden && next_line(&at, &name, &value))
        if (can_be_seen(r, name))
            for (size_t i = 0; i < name.length + value.length + 2; i++)
                ADD(&lines) = i < name.length ? name.at[i] : i == name.length ? ':' : i <= name.length + value.length ? value.at[i - name.length - 1] : '\n';
    words += strspn(words, " 0123456789");
    const JSValue parts[] = { JS_NewString(ctx, is_away ? "opaqueredirect" : is_hidden ? "opaque" : r->is_foreign ? "cors" : "basic"),
        JS_NewInt32(ctx, is_hidden ? 0 : status_of(r)), new_text(ctx, words, is_hidden ? 0 : strcspn(words, "\r\n")), new_text(ctx, lines.items, lines.count),
        JS_NewString(ctx, is_hidden && !is_away ? "" : r->address), JS_NewBool(ctx, r->moved && !is_hidden),
        is_hidden ? JS_NULL : bytes_new(ctx, r->data + r->start, r->end - r->start) };
    free(lines.items);
    const JSValue all = JS_NewArray(ctx);
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++)
        JS_DefinePropertyValueUint32(ctx, all, i, parts[i], JS_PROP_C_W_E);
    return all;
}

int net_tell(void) {
    struct request *r = requests;
    while (r && !r->is_done)
        r = r->next;
    if (!r || !scripts)
        return 0;
    JSValue args[] = { JS_NewInt32(scripts, r->number), answer_of(scripts, r) };
    forget(r);
    script_hook(HOOK_answered, 2, args);
    return 1;
}

#define FUNCTION(name) static JSValue name(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv)
#define UNUSED (void)ctx, (void)this, (void)argc, (void)argv

static int number_in(JSContext *ctx, JSValueConst value, int most) {  // from 0 on
    int32_t number = 0;
    return !JS_ToInt32(ctx, &number, value) && number > 0 && number <= most ? number : 0;
}

// Takes over the lines that a page wants to have in the question, but only those that are fine. Returns whether there was room.
static int take_lines(struct request *r, const char *lines, size_t length) {
    r->lines = heap_take(r->lines_room = length + 1);
    char *to = r->lines;
    struct words name, value;
    if (length > LINES_ROOM - 1000)
        return 0;
    for (const char *line = lines; next_line(&lines, &name, &value); line = lines)
        if (!is_ours(name, value) && (r->mode != BLINDLY || is_usual(name, value))) {
            memcpy(to, line, lines - line);
            to += lines - line;
        }
    return 1;
}

// native.request(address, method, lines, bytes or null, mode, cookies, moves, whether it waits for the answer). Returns a number,
// and hooks.answered() gets that with the answer. If it waits, it returns the answer itself.
FUNCTION(request) {
    UNUSED;
    struct request *r = heap_take(sizeof *r), **last = &requests;
    size_t length = 0, size = 0;
    const char *address = JS_ToCString(ctx, argv[0]), *method = JS_ToCString(ctx, argv[1]), *lines = JS_ToCStringLen(ctx, &length, argv[2]);
    const uint8_t *bytes = JS_IsNull(argv[3]) ? NULL : bytes_in(ctx, argv[3], &size);
    *r = (struct request){ .number = ++last_number, .mode = number_in(ctx, argv[4], BLINDLY), .cookies = number_in(ctx, argv[5], ALL_COOKIES),
                           .moves = number_in(ctx, argv[6], STAYS), .size = bytes ? size : 0 };
    if (bytes && size)
        r->body = memcpy(heap_take(size), bytes, size);
    while (*last)
        last = &(*last)->next;
    *last = r;
    const char *problem = "It makes no sense.";
    if (address && method && lines && take_lines(r, lines, length) && strlen(address) < sizeof r->address && *method && strlen(method) < sizeof r->method
        && size <= FORM_ROOM && !is_one_of((struct words){ method, strlen(method) }, "connect trace track")) {
        strcpy(r->address, address);
        strcpy(r->method, method);
        problem = r->mode == BLINDLY && !is_usual_method(method) ? "That needs the permission of the other website." : look_at_address(r);
    }
    if (problem)
        give_up(r, problem);
    JS_FreeCString(ctx, address);
    JS_FreeCString(ctx, method);
    JS_FreeCString(ctx, lines);
    if (!JS_ToBool(ctx, argv[7]))
        return JS_NewInt32(ctx, r->number);
    const double end = clock_now() + LONGEST;
    while (!r->is_done && clock_now() < end)
        window_wait();
    scripts_waited();
    const JSValue answer = answer_of(ctx, r);
    forget(r);
    return answer;
}

FUNCTION(drop_request) {
    UNUSED;
    int32_t number;
    struct request *r = JS_ToInt32(ctx, &number, argv[0]) ? NULL : find(number);
    if (r)
        forget(r);
    return JS_UNDEFINED;
}

FUNCTION(rate_line) {            // of a question: 0 if a page can't write it, 2 if every page can send it everywhere, and otherwise 1
    UNUSED;
    size_t name_length = 0, length = 0;
    const char *name = JS_ToCStringLen(ctx, &name_length, argv[0]), *value = JS_ToCStringLen(ctx, &length, argv[1]);
    const struct words n = { name, name_length }, v = { value, length };
    const JSValue result = JS_NewInt32(ctx, !name || !value || is_ours(n, v) ? 0 : 1 + is_usual(n, v));
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, value);
    return result;
}

const struct functions net_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("request", 8, request), JS_CFUNC_DEF("dropRequest", 1, drop_request), JS_CFUNC_DEF("rateLine", 2, rate_line)),
    { 0 }
};
