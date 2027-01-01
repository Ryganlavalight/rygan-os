// When the scripts of a page run: some of them as soon as the page is read that far, others once all of it is here, and others
// whenever they have been loaded.
#include "script.h"
#include <stdio.h>
#include <strings.h>
#include <time.h>

#define STACK    (4 << 20)       // that scripts can use. The rest is for layout, because that can run inside of them
#define PATIENCE 10000           // so many milliseconds without a break mean that it never ends

JSContext *scripts;
int scripts_are_wanted = 1;
static JSRuntime *runtime;
static JSValue hooks[HOOK_COUNT];
static struct reader *reader;    // the page, as long as something of it is missing
static struct run {              // a script that still has to wait for something
    struct node *node;
    JSValue object;              // keeps the node, even if another script takes it out
    struct file *file;           // NULL if its text is on the page
    struct module *module;       // NULL if it's a usual one
    int in_order;                // it also waits for those in front of it
    int can_write;               // the page waits for it, so what it writes belongs there
} blocker;                       // the page isn't read any further before this one has run
static LIST(struct run) deferred, loose;  // those that wait until all of the page is read, and those that run whenever they're here
static struct node *running;
static int depth;                // how many scripts run inside of others
static int is_off;               // one of them didn't end, so none of them runs any more
static double started, opened;   // when the outermost one did that, and when this page came
static double next_tick;         // when the next timer runs out
static int wants_frame;          // a script waits for the next time that the page is painted
static int wants_look, watches_places;  // one wants to know where something is now, or whenever that changes
static uint32_t looked_at;       // page_moves when it got to know that
static int is_resized;           // and nobody knows that yet
static int can_write;            // whether that's so for the one that's running
static enum { READING, READ, READY, LOADED } state;
struct lost { JSValue promise, reason; };
static LIST(struct lost) lost;   // errors in promises that nobody has looked at yet

double clock_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static int is_too_long(JSRuntime *rt, void *unused) {
    (void)rt, (void)unused;
    is_off |= clock_now() - started > PATIENCE;
    return is_off;
}

static void note_lost(JSContext *ctx, JSValueConst promise, JSValueConst reason, JS_BOOL is_handled, void *unused) {
    (void)unused;
    if (!is_handled) {
        if (engine_promise(ctx, promise) != OF_ENGINE)
            ADD(&lost) = (struct lost){ JS_DupValue(ctx, promise), JS_DupValue(ctx, reason) };
        return;
    }
    for (size_t i = 0; i < lost.count; i++)
        if (JS_VALUE_GET_PTR(lost.items[i].promise) == JS_VALUE_GET_PTR(promise)) {
            JS_FreeValue(ctx, lost.items[i].promise);
            JS_FreeValue(ctx, lost.items[i].reason);
            lost.items[i--] = lost.items[--lost.count];
        }
}

extern const char prelude_js[], prelude_js_end[];

// The browser's own scripts are only read for the first page. The others get what came out of that.
static JSValue run_prelude(JSContext *ctx) {
    static uint8_t *known;
    static size_t known_size;
    JSValue code = known ? JS_ReadObject(ctx, known, known_size, JS_READ_OBJ_BYTECODE)
                         : JS_Eval(ctx, prelude_js, prelude_js_end - prelude_js, "browser", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    uint8_t *made = known || JS_IsException(code) ? NULL : JS_WriteObject(ctx, &known_size, code, JS_WRITE_OBJ_BYTECODE);
    if (made && (known = malloc(known_size)))
        memcpy(known, made, known_size);
    js_free(ctx, made);
    return JS_IsException(code) ? code : JS_EvalFunction(ctx, code);
}

static void install(JSContext *ctx, const char *name, size_t length, JSValueConst object) {
    static const struct functions *const files[] = { script_functions, object_functions, live_functions, value_functions, place_functions, look_functions, window_functions,
                                                  load_functions, event_functions, net_functions, socket_functions, slot_functions, font_functions, upload_functions };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        for (const struct functions *f = files[i]; f->for_what; f++)
            for (const char *at = f->for_what; *at; at += strcspn(at, " "), at += *at == ' ')
                if (strcspn(at, " ") == length && !memcmp(at, name, length))
                    JS_SetPropertyFunctionList(ctx, object, f->items, f->count);
}

static JSValue install_all(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // native.install("Node", Node.prototype)
    (void)this, (void)argc;
    size_t length;
    const char *name = JS_ToCStringLen(ctx, &length, argv[0]);
    install(ctx, name, length, argv[1]);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

JSContext *scripts_start(void) {
    if (scripts)
        return scripts;
    static const char *const names[] = {
#define X(name) #name,
        HOOKS(X)
#undef X
    };
    runtime = engine_new();
    JSContext *ctx = scripts = runtime ? JS_NewContext(runtime) : NULL;
    if (!ctx)
        page_failed("There isn't enough memory for this page's scripts.");
#ifdef __SIZEOF_INT128__  // RYGAN's own compiler has no numbers with 128 bits. Websites bring their own Temporal then
    JS_AddIntrinsicTemporal(ctx);
#endif
    JS_AddIntrinsicIntl(ctx);
    JS_SetMaxStackSize(runtime, STACK);
    JS_SetInterruptHandler(runtime, is_too_long, NULL);
    JS_SetHostPromiseRejectionTracker(runtime, note_lost, NULL);
    objects_start(ctx);
    lists_start(ctx);
    style_prepare();
    started = clock_now();
    JS_SetStripInfo(runtime, JS_STRIP_SOURCE);   // functions of a browser don't show how they're made
    const JSValue make = run_prelude(ctx), native = JS_NewObject(ctx);
    install(ctx, "native", 6, native);
    JS_DefinePropertyValueStr(ctx, native, "install", JS_NewCFunction(ctx, install_all, "install", 2), JS_PROP_C_W_E);
    const JSValue window = JS_GetGlobalObject(ctx);
    const JSValue made = JS_IsException(make) ? JS_EXCEPTION : JS_Call(ctx, make, JS_UNDEFINED, 2, (JSValueConst[]){ native, window });
    if (JS_IsException(made)) {
        const JSValue error = JS_GetException(ctx), stack = JS_GetPropertyStr(ctx, error, "stack");
        static char why[500];
        snprintf(why, sizeof why, "prelude.js: %s %s", JS_ToCString(ctx, error), JS_ToCString(ctx, stack));
        page_failed(why);
    }
    JS_SetStripInfo(runtime, 0);
    for (int i = 0; i < HOOK_COUNT; i++)
        hooks[i] = JS_GetPropertyStr(ctx, made, names[i]);
    JS_FreeValue(ctx, made);
    JS_FreeValue(ctx, make);
    JS_FreeValue(ctx, native);
    JS_FreeValue(ctx, window);
    looks_watch(1);
    return ctx;
}

void scripts_stop(void) {
    looks_watch(0);
    objects_stop();
    modules_stop();
    net_forget();
    loads_forget();
    slots_forget();
    scripts = NULL;
    runtime = NULL;
    reader = NULL;
    running = NULL;
    blocker = (struct run){ 0 };
    deferred.count = loose.count = lost.count = 0;
    depth = is_off = wants_frame = wants_look = watches_places = is_resized = can_write = 0;
    opened = clock_now();
    next_tick = INFINITY;
    state = READING;
}

// What waits for its turn, like what's behind an await, comes when nothing else runs any more.
static void work(void) {
    depth++;                     // nothing in there starts this once more
    do {
        while (!is_off && engine_work(scripts))
            ;
        while (lost.count) {
            const JSValue promise = lost.items[lost.count - 1].promise, reason = lost.items[lost.count - 1].reason;
            lost.count--;
            script_tell(HOOK_error, 3, (JSValue[]){ JS_NewString(scripts, engine_promise(scripts, promise) == OF_MODULE ? "error" : "unhandledrejection"), reason, promise });
        }
    } while (!is_off && engine_work(scripts));
    slots_rest();
    depth--;
}

// Everything that runs has one of these before it, and one after it.
static void begin(void) {
    if (!depth++)
        started = clock_now();
}

static void end(void) {
    if (depth == 1)
        work();
    depth--;
}

// What waits for its turn can come after each function that an event calls, but never in the middle of a script of the page.
static void begin_script(void) { begin(), depth++; }
static void end_script(void) { depth--, end(); }

void script_failed(void) {
    JSValue error = JS_GetException(scripts);
    if (!is_off)
        script_tell(HOOK_error, 2, (JSValue[]){ JS_NewString(scripts, "error"), error });
}

JSValue script_ask(enum hook hook, int count, JSValue *args) {
    const JSValue result = JS_Call(scripts, hooks[hook], JS_UNDEFINED, count, (JSValueConst *)args);
    for (int i = 0; i < count; i++)
        JS_FreeValue(scripts, args[i]);
    if (!JS_IsException(result))
        return result;
    JS_FreeValue(scripts, JS_GetException(scripts));
    return JS_UNDEFINED;
}

void script_tell(enum hook hook, int count, JSValue *args) { JS_FreeValue(scripts, script_ask(hook, count, args)); }

JSValue script_hook(enum hook hook, int count, JSValue *args) {
    begin();
    const JSValue result = is_off ? JS_UNDEFINED : JS_Call(scripts, hooks[hook], JS_UNDEFINED, count, (JSValueConst *)args);
    for (int i = 0; i < count; i++)
        JS_FreeValue(scripts, args[i]);
    if (JS_IsException(result))
        script_failed();
    end();
    return JS_IsException(result) ? JS_UNDEFINED : result;
}

JSValue script_error(JSContext *ctx, const char *name, const char *message) {
    JSValueConst args[] = { JS_NewString(ctx, message), JS_NewString(ctx, name) };
    const JSValue error = JS_Call(ctx, hooks[HOOK_make_error], JS_UNDEFINED, 2, args);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    return JS_Throw(ctx, error);
}

char *script_sheet(struct node *n, int which, size_t *length) {
    const JSValue result = script_ask(HOOK_sheet, 2, (JSValue[]){ object_of(scripts, n), JS_NewInt32(scripts, which) });
    const char *text = JS_IsUndefined(result) ? NULL : JS_ToCStringLen(scripts, length, result);
    char *copy = text ? pool_copy(read_pool(), text, *length) : NULL;
    JS_FreeCString(scripts, text);
    JS_FreeValue(scripts, result);
    return copy;
}

struct node *script_now(void) { return running; }

static void fire(struct node *node, const char *type) {
    script_hook(HOOK_fire, 2, (JSValue[]){ object_of(scripts, node), JS_NewString(scripts, type) });
}

// Pictures and tables never run, and a website can say that about anything that isn't meant to be a script. Otherwise, a page
// could run what someone else has put there.
static int can_run(const struct file *f) {
    const char *type = f->type ? f->type : "";
    return f->state == HERE && (f->is_strict ? *type && is_javascript(type) : strncasecmp(type, "image/", 6) && strncasecmp(type, "audio/", 6)
                                                                              && strncasecmp(type, "video/", 6) && strcasecmp(type, "text/csv"));
}

// Runs a script that has everything it needs.
static void run_text(const struct run *r, const char *text, size_t length, const char *address) {
    struct node *before = running;
    const int could_write = can_write;
    struct input *place = reader ? html_stop(reader, NULL) : NULL;
    running = r->node;
    can_write = r->can_write;
    begin_script();
    const JSValue result = is_off ? JS_UNDEFINED : JS_Eval(scripts, text, length, address, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(result))
        script_failed();
    JS_FreeValue(scripts, result);
    running = before;
    can_write = could_write;
    end_script();
    if (reader)
        html_stop(reader, place);
}

static void run(struct run r) {
    scripts_start();
    if (r.module) {
        begin_script();
        if (!is_off)
            module_run(r.module);
        end_script();
    } else if (r.file && can_run(r.file)) {
        run_text(&r, (const char *)r.file->data, r.file->size, r.file->address);
    } else if (!r.file) {
        const size_t length = node_text_length(r.node);
        char *text = heap_take(length + 1);
        node_text(r.node, text, length + 1);
        run_text(&r, text, length, now.base);
        heap_give_back(text, length + 1);
    }
    const int is_lost = r.module ? module_is_lost(r.module) : r.file && !can_run(r.file);
    if (r.file || is_lost)
        fire(r.node, is_lost ? "error" : "load");
    JS_FreeValue(scripts, r.object);
}

static int is_here(const struct run *r) {
    return r->module ? module_state(r->module) != 0 : !r->file || r->file->state == HERE || r->file->state == MISSING;
}

int is_javascript(const char *type) {
    static const char *const names[] = { "text/javascript", "application/javascript", "application/ecmascript", "application/x-ecmascript",
        "application/x-javascript", "text/ecmascript", "text/javascript1.0", "text/javascript1.1", "text/javascript1.2", "text/javascript1.3",
        "text/javascript1.4", "text/javascript1.5", "text/jscript", "text/livescript", "text/x-ecmascript", "text/x-javascript" };
    char name[40];
    size_t length = strcspn(type += strspn(type, " \t\n\r\f"), " \t\n\r\f");
    if (length >= sizeof name)
        return 0;
    memcpy(name, type, length);
    name[length] = 0;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcasecmp(name, names[i]))
            return 1;
    return !length;
}

void script_found(struct node *n, int by_page) {
    const char *type = node_value(n, W_type), *language = node_value(n, W_language), *src = node_value(n, n->space == SVG ? W_href : W_src);
    char written[60];
    if (!type && language && *language)
        snprintf(written, sizeof written, "text/%s", language), type = written;
    const int is_module = type && !strcasecmp(type, "module"), is_map = type && !strcasecmp(type, "importmap");
    if (!scripts_are_wanted || n->state & HAS_RUN || node_top(n) != now.page.root || (!src && !node_first(n)) || (type && !is_module && !is_map && !is_javascript(type)))
        return;
    n->state |= HAS_RUN;
    if (node_has(n, W_nomodule) && !is_module)
        return;
    scripts_start();
    struct run r = { .node = n };
    if (is_map) {
        const size_t length = node_text_length(n);
        char *text = heap_take(length + 1);
        node_text(n, text, length + 1);
        script_tell(HOOK_resolve, 1, (JSValue[]){ JS_NewStringLen(scripts, text, length) });
        heap_give_back(text, length + 1);
        return;
    }
    if (src) {
        r.file = page_file(src, strlen(src), SCRIPTS);
        if (!r.file) {
            fire(n, "error");
            return;
        }
        r.module = is_module ? module_of(r.file->address) : NULL;
    } else if (is_module) {
        const size_t length = node_text_length(n);
        char *text = heap_take(length + 1);
        node_text(n, text, length + 1);
        r.module = module_inline(text, length);
        heap_give_back(text, length + 1);
    }
    r.object = object_of(scripts, n);
    r.can_write = by_page;
    const int is_async = node_has(n, W_async) || (!by_page && !(n->state & NOT_ASYNC));
    if (!r.file && !is_module && (!by_page || !page_waits()))
        run(r);
    else if (is_async || !by_page)
        r.can_write = 0, r.in_order = !is_async, ADD(&loose) = r;
    else if (is_module || (r.file && node_has(n, W_defer)))
        r.can_write = 0, ADD(&deferred) = r;
    else
        blocker = r;
}

static int run_loose(void) {     // returns whether there was one
    int waits = 0;
    for (size_t i = 0; i < loose.count; i++) {
        const struct run r = loose.items[i];
        if ((r.in_order && waits) || !is_here(&r)) {
            waits |= r.in_order;
            continue;
        }
        memmove(&loose.items[i], &loose.items[i + 1], (--loose.count - i) * sizeof r);
        run(r);
        return 1;
    }
    return 0;
}

void scripts_leave(void) {
    if (scripts)
        script_hook(HOOK_leave, 0, NULL);
}

int scripts_are_reading(void) { return reader != NULL; }

static void look_at_new(void) {  // everything that has been read since the last time
    changes_tell_new();
    change_give_classes(now.page.root);
    loads_look(now.page.root);
    slots_look_everywhere();
}

static struct node *read_more(void) {  // up to the next script
    changes_listen(1);
    struct node *script = html_go_on(reader);
    changes_listen(0);
    return script;
}

// document.write(). What a script writes is there right away. Once the page is complete, that makes a new one.
void script_write(const char *text, size_t length) {
    if (!can_write && (reader || running))
        return;
    if (!reader) {
        change_inside(now.page.root, NULL);
        reader = html_start(now.page.root, pool_copy(&page_pool, "", 0), 0, 1);
        state = READING;
    }
    html_write(reader, text, length);
    while (!blocker.node) {
        struct node *script = read_more();
        now.page = *html_page(reader);
        news |= STYLES_TOO | PLACES | TITLE;
        look_at_new();
        if (!script)
            return;
        script_found(script, 1);
    }
}

void scripts_read(char *text, size_t length) {
    reader = html_start(NULL, text, length, scripts_are_wanted);
    now.page = *html_page(reader);
}

// While the page waits for a script, the files that come after it can already be on their way.
static void look_ahead(void) {
    for (struct node *n; (n = html_look_ahead(reader));) {
        const char *type = node_value(n, W_type), *src = node_value(n, W_src);
        if (node_is(n, W_link))
            page_sheet(n);
        else if (src && !node_has(n, W_nomodule) && (!type || is_javascript(type)))
            page_file(src, strlen(src), SCRIPTS);
        else if (src && type && !strcasecmp(type, "module"))
            page_file(src, strlen(src), SCRIPTS);
    }
}

static int has_handlers(void) {  // things like onclick, which need the engine even if there's no <script>
    for (const struct node *n = now.page.root; n; n = node_next(n, NULL))
        for (int i = 0; i < n->attribute_count; i++)
            if (word_text(n->attributes[i].name)[0] == 'o' && word_text(n->attributes[i].name)[1] == 'n')
                return 1;
    return 0;
}

static void read_on(void) {
    struct node *script = read_more();
    const char *base = now.page.base;
    now.page = *html_page(reader);
    if (now.page.base && now.page.base != base)
        follow_link(now.base, now.page.base);
    news |= STYLES_TOO | PLACES | TITLE;
    page_look_for_sheets();
    if (!script && !scripts && scripts_are_wanted && has_handlers())
        scripts_start();
    if (scripts) {
        begin();
        look_at_new();
        end();
    }
    if (script) {
        script_found(script, 1);
        look_ahead();
    } else {
        reader = NULL;
        state = READ;
    }
}

void scripts_rest(void) {
    if (scripts)
        objects_rest();
    if (!reader && !(news & NOT_SETTLED))  // what's on the page still looks like before
        nodes_clean();
}

// An import() can go on once its module is here.
static void look_at_imports(void) {
    begin_script();
    engine_imports(scripts);
    end_script();
}

int scripts_go_on(void) {
    if (scripts)
        look_at_imports();
    if (run_loose() || loads_tell() || net_tell())
        return 1;
    if (blocker.node) {
        if (!is_here(&blocker) || page_waits())
            return 0;
        const struct run r = blocker;
        blocker = (struct run){ 0 };
        run(r);
        return 1;
    }
    if (reader) {
        read_on();
        return 1;
    }
    if (state == READ && deferred.count) {
        const struct run r = deferred.items[0];
        if (!is_here(&r) || page_waits())
            return 0;
        memmove(deferred.items, deferred.items + 1, --deferred.count * sizeof r);
        run(r);
        return 1;
    }
    if (state == READ) {
        state = READY;
        if (scripts)
            fire(now.page.root, "DOMContentLoaded");
        return 1;
    }
    if (state == READY && !page_is_loading()) {
        state = LOADED;
        if (scripts)
            fire(NULL, "load");
        return 1;
    }
    return 0;
}

int scripts_tick(void) {
    const double now = clock_now() - opened;
    if (!scripts || is_off || now < next_tick)
        return 0;
    next_tick = INFINITY;
    const JSValue next = script_hook(HOOK_tick, 1, (JSValue[]){ JS_NewFloat64(scripts, now) });
    double at;
    if (JS_IsNumber(next) && !JS_ToFloat64(scripts, &at, next))
        next_tick = fmin(next_tick, at);
    return 1;
}

int scripts_frame(void) {
    const int looks = watches_places && (wants_look || looked_at != page_moves);
    if (!scripts || is_off || !(wants_frame || is_resized || scrolled.count || looks))
        return 0;
    const JSValue parts = JS_NewArray(scripts), has_size = JS_NewBool(scripts, is_resized);
    for (size_t i = 0; i < scrolled.count; i++)
        JS_DefinePropertyValueUint32(scripts, parts, i, object_of(scripts, scrolled.items[i]), JS_PROP_C_W_E);
    wants_frame = is_resized = scrolled.count = 0;
    script_hook(HOOK_frame, 3, (JSValue[]){ JS_NewFloat64(scripts, clock_now() - opened), has_size, parts });
    if (looks) {
        wants_look = 0;
        watches_places = JS_ToBool(scripts, script_hook(HOOK_look, 0, NULL));
        looked_at = page_moves;
    }
    return 1;
}

void scripts_resized(void) { is_resized = 1; }

void scripts_waited(double since) { started += clock_now() - since; }
int scripts_are_off(void) { return is_off; }
int scripts_have_plans(void) { return clock_now() - opened + 5 >= next_tick; }

int scripts_are_busy(void) { return scripts && !is_off && clock_now() - opened >= next_tick; }

// What prelude.js needs to know, or can't do itself.
#define UNUSED (void)ctx, (void)this, (void)argc, (void)argv

FUNCTION(say) {
    UNUSED;
    const char *text = getenv("CONSOLE") ? JS_ToCString(ctx, argv[0]) : NULL;  // that's only there on a developer's computer
    if (text)
        fprintf(stderr, "%s\n", text);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

FUNCTION(get_clock) {
    UNUSED;
    return JS_NewFloat64(ctx, clock_now() - opened);
}

FUNCTION(breathe) {
    UNUSED;
    if (depth == 1)
        work();
    return JS_UNDEFINED;
}

FUNCTION(wake) {
    UNUSED;
    double at;
    if (!JS_ToFloat64(ctx, &at, argv[0]))
        next_tick = fmin(next_tick, at);
    return JS_UNDEFINED;
}

FUNCTION(want_frame) {
    UNUSED;
    wants_frame = 1;
    return JS_UNDEFINED;
}

FUNCTION(want_look) {
    UNUSED;
    wants_look = watches_places = 1;
    return JS_UNDEFINED;
}

FUNCTION(set_watched) {          // how many want to know about every change
    UNUSED;
    is_watched = JS_ToBool(ctx, argv[0]);
    return JS_UNDEFINED;
}

FUNCTION(get_no_nodes) {         // an empty NodeList
    UNUSED;
    return list_fixed(ctx, NULL, 0);
}

FUNCTION(list_nodes) {           // a NodeList with these
    UNUSED;
    LIST(struct node *) all = { 0 };
    for (uint32_t i = 0;; i++) {
        const JSValue one = JS_GetPropertyUint32(ctx, argv[0], i);
        struct node *n = node_of(one);
        JS_FreeValue(ctx, one);
        if (!n)
            break;
        ADD(&all) = n;
    }
    const JSValue list = list_fixed(ctx, all.items, all.count);
    free(all.items);
    return list;
}

FUNCTION(get_base) {
    UNUSED;
    return JS_NewString(ctx, now.base);
}

FUNCTION(get_age) {
    UNUSED;
    return JS_NewInt32(ctx, now.page.age);
}

FUNCTION(get_state) {
    UNUSED;
    return JS_NewString(ctx, state == READING ? "loading" : state == LOADED ? "complete" : "interactive");
}

FUNCTION(get_script) {
    UNUSED;
    return object_of(ctx, running);
}

FUNCTION(get_focused) {
    UNUSED;
    return object_of(ctx, now.focused);
}

FUNCTION(get_page) {
    UNUSED;
    return object_of(ctx, now.page.root);
}

FUNCTION(write_page) {           // "" only opens a new one
    UNUSED;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (text)
        script_write(text, length);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

FUNCTION(in_order) {             // of a script: whether it waits for those that came before it. With a value, that changes it
    UNUSED;
    struct node *n = node_of(argv[0]);
    if (n && argc > 1)
        n->state = JS_ToBool(ctx, argv[1]) ? n->state | NOT_ASYNC : n->state & ~NOT_ASYNC;
    return JS_NewBool(ctx, n && n->state & NOT_ASYNC);
}

FUNCTION(whole_address) {        // of a link, going by another address. Nothing if it isn't one
    UNUSED;
    char address[ADDRESS_ROOM];
    const char *link = JS_ToCString(ctx, argv[0]), *base = JS_ToCString(ctx, argv[1]);
    snprintf(address, sizeof address, "%s", base ? base : "");
    const int is_good = link && base && follow_link(address, link);
    JS_FreeCString(ctx, link);
    JS_FreeCString(ctx, base);
    return is_good ? JS_NewString(ctx, address) : JS_UNDEFINED;
}

const struct functions script_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("say", 1, say), JS_CFUNC_DEF("clock", 0, get_clock), JS_CFUNC_DEF("breathe", 0, breathe), JS_CFUNC_DEF("wake", 1, wake),
              JS_CFUNC_DEF("wantsFrame", 0, want_frame), JS_CFUNC_DEF("wantsLook", 0, want_look), JS_CFUNC_DEF("watch", 1, set_watched),
              JS_CFUNC_DEF("noNodes", 0, get_no_nodes), JS_CFUNC_DEF("nodes", 1, list_nodes), JS_CFUNC_DEF("base", 0, get_base), JS_CFUNC_DEF("age", 0, get_age), JS_CFUNC_DEF("state", 0, get_state),
              JS_CFUNC_DEF("script", 0, get_script), JS_CFUNC_DEF("focused", 0, get_focused), JS_CFUNC_DEF("page", 0, get_page),
              JS_CFUNC_DEF("write", 1, write_page), JS_CFUNC_DEF("inOrder", 1, in_order), JS_CFUNC_DEF("whole", 2, whole_address)),
    { 0 }
};
