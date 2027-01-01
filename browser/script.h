// Scripts: when they run, what they see of the page, and what happens when they change it.
#pragma once
#include "paint.h"
#include "engine.h"

// script.c: when scripts run
extern JSContext *scripts;       // the engine of this page, or NULL as long as it doesn't need one
extern int scripts_are_wanted;   // tests turn that off, to look at a page alone
JSContext *scripts_start(void);  // starts it if there's none yet
void scripts_stop(void);         // forgets it. All its memory has to go right after that
void scripts_read(char *text, size_t length);  // a new page, whose scripts run as soon as it's their turn. The text has to stay
int scripts_go_on(void);         // reads that page on and runs what can run now. Returns 0 if there was nothing to do
int scripts_are_reading(void);   // whether something of the page is still missing
int scripts_tick(void);          // runs what has waited long enough
int scripts_frame(void);         // and what wants to run before the page is painted again
void scripts_resized(void);      // the window has another size
int scripts_are_busy(void);      // whether something has to run right now
int scripts_have_plans(void);    // whether that will be so in a moment, because a script has put off some of its work
int scripts_are_off(void);       // one of them never ended, so none of them runs any more
double clock_now(void);          // in milliseconds
void scripts_waited(double since);  // for someone who had to answer something, so that time doesn't count
void script_found(struct node *script, int by_page);  // it's on the page now, so it has to run some time
struct node *script_now(void);   // the one that's running, or NULL
void scripts_rest(void);         // nothing runs now, so what nobody needs any more can go
void script_write(const char *text, size_t length);  // document.write()
int is_javascript(const char *type);  // the names that others gave it, too, and an empty one
void scripts_leave(void);        // another page comes now, so this one's scripts can still save something

// Functions in js/end.js that the browser calls.
#define HOOKS(X) X(error) X(make_error) X(fire) X(tick) X(frame) X(look) X(resolve) X(changed) X(custom) X(moved) X(sheet) X(input) X(details) \
                 X(answered) X(socket) X(leave) X(motion) X(slots)
enum hook {
#define X(name) HOOK_##name,
    HOOKS(X)
#undef X
    HOOK_COUNT
};
JSValue script_hook(enum hook hook, int count, JSValue *args);  // calls one, and then everything that waits for its turn. Frees the arguments
JSValue script_ask(enum hook hook, int count, JSValue *args);   // the same without the rest: nothing of the page runs in there
void script_tell(enum hook hook, int count, JSValue *args);
JSValue script_error(JSContext *ctx, const char *name, const char *message);  // throws a DOMException
void looks_watch(int is_on);      // tells scripts when parts look different
char *script_sheet(struct node *n, int which, size_t *length);  // the rules that scripts have made of it. A document and an inside can have several, and after the last one comes NULL
void script_failed(void);        // nobody caught the error that just happened, so the page gets to know

// main.c: what scripts want from the window. Tests have their own. All addresses can have a part of the page behind a #.
void window_go(const char *address, int stays);  // loads a page. If it stays, that takes the place of this one. NULL loads this one again
void window_visit(const char *address, const char *state, int is_new);  // it's still the same page, but at another address
void window_back(int by);        // or forward, once no script is running
void window_show(const char *address);  // the part of the page that's behind the #
void window_restores(int wants);  // whether the window goes back to where it was scrolled to when someone comes back
void window_scrolled(void);      // a script says where it is, so it doesn't go anywhere by itself any more
void window_copy(const char *text, size_t length);  // to the clipboard
void window_leave(int result);   // what form_send() says
const char *window_address(void);
const char *window_state(void);  // what a script wanted to remember for this visit, or NULL
const char *window_from(void);   // the page that led here, or nothing
int window_visits(void);         // how many there were
int window_ask(int kind, const char *text, struct edit *answer);  // SAY, ASK_YES or ASK_TEXT. Returns whether someone agrees
enum { SAY, ASK_YES, ASK_TEXT };
size_t window_remember(int what, char *text, size_t length);  // ASK_COOKIES, ASK_COOKIE, ASK_KEPT or ASK_KEEP for this page, see calls.h
void window_wait(void);          // a moment, while the answers for scripts come in

// net.c: what scripts get from the web
size_t website_of(char to[ADDRESS_ROOM], const char *address);  // like https://example.com:8080. Returns how long it is
int same_website(const char *a, const char *b);  // with the same way there, the same name and the same port. The standard says "same origin"
int net_may_read(const char *address, const char *answer);  // whether this page may read such an answer from there, and not only run it
int net_next(struct wanted *w);  // the next question that has to go out. Returns its number, or 0 if there's none
int net_waits_for(int number);   // whether someone still wants the answer
void net_take(int number, uint8_t *data, const struct fetched *f);  // takes over the start of it, or NULL
int net_is_open(int number);     // whether that's here, so that the rest can come
int net_reads(int number);       // not as long as scripts have to look at what's there first
void net_more(int number, const uint8_t *data, size_t size);
void net_end(int number, int is_lost);  // that was all of it, or some of it will never come
const uint8_t *net_out(int number, size_t *size);  // what goes back through a socket, or NULL
void net_sent(int number, size_t size);  // so much of that is on its way
int net_tell(void);              // tells scripts what's new. Returns 0 if nothing is
void net_forget(void);
struct socket *net_socket(int number);  // NULL if it isn't one

// sockets.c: lines between a page and a server that stay open in both directions
struct bytes { uint8_t *items; size_t count, room; };
void bytes_add(struct bytes *to, const uint8_t *bytes, size_t size);
struct socket *socket_new(void);
void socket_forget(struct socket *s);  // NULL is fine, too
void socket_read(struct socket *s, const uint8_t *data, size_t size);  // that just came
int socket_has_news(const struct socket *s);
const uint8_t *socket_out(const struct socket *s, size_t *size);
void socket_sent(struct socket *s, size_t size);
int socket_tell(struct socket *s, int number, const char *protocol, int is_gone);  // tells scripts about the next thing. The protocol is NULL as
                                 // long as the server hasn't agreed. Returns 0 if nothing is new, and -1 if that was the end of it

// modules.c: scripts that need others
struct module;
struct module *module_of(const char *address);  // the one that's there. It gets loaded
struct module *module_inline(const char *text, size_t length);
int module_state(struct module *m);  // 1 if it's here with all that it needs, 0 if not yet, or -1 if something is missing or broken
int module_is_lost(const struct module *m);  // whether a file is missing
void module_run(struct module *m);
void modules_stop(void);

// events.c: scripts get to know what someone does. Returns 0 if one of them doesn't want the browser to do what it usually does then.
int scripts_hear(const char *what, struct node *n, float a, float b, float c);
int scripts_hear_both(const char *what, struct node *n, struct node *other);
int scripts_hear_text(const char *what, struct node *n, const char *kind, const char *text, size_t length);
float look_width(const char *font, const char *text, size_t length);  // looks.c: with a font like "bold 12px Arial"
JSValue bytes_new(JSContext *ctx, const uint8_t *bytes, size_t size);  // window.c: as a Uint8Array
const uint8_t *bytes_in(JSContext *ctx, JSValueConst value, size_t *size);  // of an ArrayBuffer, or anything that looks into one

// loads.c: scripts get to know when a picture or a style sheet is here, or missing
void load_watch(struct node *n);  // if it's one of these
void loads_look(struct node *top);  // and all that are in this one
int loads_tell(void);            // returns 0 if there's nothing new
void loads_forget(void);

// Reads something for a moment. Its memory goes right after that.
#define FOR_A_MOMENT(text, length, ...) do { \
        struct chunk *moment = chunk_new((length) * 4 + 200), *before_that = read_into(moment); \
        const int links_stayed = css_links_stay; \
        css_links_stay = 1; \
        const char *now_read = pool_copy(&moment->pool, text, length); \
        __VA_ARGS__ \
        css_links_stay = links_stayed; \
        read_into(before_that); \
        chunk_drop(moment); \
    } while (0)

// looks.c: values the way browsers write them
void write_tokens(struct tokens t, word property, chars *to);  // W_NONE stays the way it is

// slots.c: scripts get to know when a slot shows something else
void slots_look_at(struct node *parent);  // something in there has changed
void slots_look_everywhere(void);
void slot_filled(struct node *slot);  // its own content is another one, which it shows as long as it has nothing else
void slot_left(struct node *slot);  // it isn't in its inside any more
void slots_settle_page(void);    // finds out what each slot of the page shows
void slots_rest(void);           // nothing runs any more
void slots_forget(void);

// Functions in C that objects of a certain kind have. The name says which: the ones that websites know, like "Node Element".
struct functions { const char *for_what; const JSCFunctionListEntry *items; int count; };
#define FUNCTIONS(for_what, ...) { for_what, (const JSCFunctionListEntry[]){ __VA_ARGS__ }, \
                                   sizeof (const JSCFunctionListEntry[]){ __VA_ARGS__ } / sizeof(JSCFunctionListEntry) }
#define FUNCTION(name) static JSValue name(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv)
extern const struct functions script_functions[], object_functions[], live_functions[], value_functions[], place_functions[], look_functions[], window_functions[],
                              load_functions[], event_functions[], net_functions[], socket_functions[], slot_functions[], font_functions[], upload_functions[];  // the last one in each is empty

// objects.c: an object for each part of the page
void objects_start(JSContext *ctx);
void objects_stop(void);
void objects_rest(void);         // no script is running now, so objects that were only kept for one can go
JSValue object_of(JSContext *ctx, struct node *node);        // null for NULL
struct node *node_of(JSValueConst value);                    // NULL if it isn't an object like that
struct node *node_this(JSContext *ctx, JSValueConst value);  // the same with an exception
JSValue new_text(JSContext *ctx, const char *text, size_t length);

// live.c: lists that change with the page
enum { LIST_NODES, LIST_PARTS, LIST_TAGS, LIST_CLASSES, LIST_NAMES, LIST_FIELDS, LIST_OPTIONS, LIST_CHOSEN, LIST_ROWS, LIST_CELLS, LIST_BODIES,
       LIST_LINKS, LIST_FIXED, LIST_WORDS, LIST_DATA, LIST_RADIOS, LIST_SPACED, LIST_NAMED, LIST_KINDS };
void lists_start(JSContext *ctx);
JSValue list_fixed(JSContext *ctx, struct node **nodes, size_t count);  // one that never changes
int list_fields(JSContext *ctx, JSValueConst owner);  // how many a form or a <select> has
JSValue list_field(JSContext *ctx, JSValueConst owner, JSAtom name);  // of a form or a <select>, by its number or its name. undefined if there's none
const char *space_of(const struct node *n);  // its namespace, or NULL
int is_named_like(const struct node *n, word name, int in_window);  // whether window.login or document.login can be this part
JSValue list_named(JSContext *ctx, struct node *top, word name, int in_window);  // all of those
int has_name(const struct node *n, word name);               // or its id is that

// changes.c: everything that scripts do to a page goes through here
extern int is_watched;           // someone wants to know about every change
void changes_listen(int is_reading);  // while the page is read, for those who watch
void changes_tell_new(void);         // and now tells them what came
void change_looks(struct node *node, int stale);  // it needs a new style: ITS_STYLE, or ALL_STYLES for everything in it, too
void change_name(struct node *node, int uses);   // something that rules ask for has come or gone. Then that's who looks different now, from css_uses()
void change_put(struct node *parent, struct node *before, struct node *node);  // a FRAGMENT puts everything that's in it there
void change_take_out(struct node *node);
void change_wait(int more);      // 1 before several moves that belong together and -1 before the last one: until then, no script runs
void change_place(struct node *old, struct node *new);       // puts one where the other one is, and takes that out
void change_inside(struct node *node, struct node *inside);  // everything in it goes, and this comes. NULL is nothing
void change_attribute(struct node *node, word name, const char *value, size_t length);  // NULL takes it away
void change_text(struct node *node, const char *text, size_t length);
void change_rules(struct node *top);  // the style sheets of a document or an inside are other ones now
void change_define(word name);    // from now on, the page has a class of its own for parts with this name
void change_give_classes(struct node *top);  // everything in it that should have one of those gets it
void changes_forget(void);       // the page is gone
