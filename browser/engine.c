// The JavaScript engine: QuickJS, by Fabrice Bellard and Charlie Gordon. It's in one file with what only works from inside of it.
#define _GNU_SOURCE
#define CONFIG_TEMPORAL_INTL
#define localtime_r local_time   // in zones.c, which also knows when your clocks change
#include "quickjs.c"
#define is_digit is_a_digit      // QuickJS has another one with this name
#include "engine.h"

static void *take_memory(JSMallocState *s, size_t size) {
    void *memory = large_take(size);
    if (memory)
        s->malloc_count++, s->malloc_size += size;
    return memory;
}

static void give_memory_back(JSMallocState *s, void *memory) {
    if (!memory)
        return;
    s->malloc_count--, s->malloc_size -= large_size(memory);
    large_give_back(memory);
}

static void *change_memory(JSMallocState *s, void *memory, size_t size) {
    if (!memory)
        return size ? take_memory(s, size) : NULL;
    if (!size) {
        give_memory_back(s, memory);
        return NULL;
    }
    const size_t before = large_size(memory);
    void *more = large_change(memory, size);
    if (more)
        s->malloc_size += size - before;
    return more;
}

static JSModuleDef *nothing;     // takes the place of modules that aren't here yet
static struct list_head waiting; // all import() that wait for their module

static char *find_address(JSContext *ctx, const char *from, const char *name, void *unused) {
    (void)unused;
    return module_address(ctx, from, name);
}

// QuickJS wants to have every module right away. It gets this one, and engine_connect() takes care of the rest.
static JSModuleDef *load(JSContext *ctx, const char *address, void *unused, JSValueConst attributes) {
    (void)unused;
    module_needs(address, attributes);
    if (!nothing && (nothing = JS_NewCModule(ctx, "", NULL)))
        nothing->resolved = TRUE;
    if (nothing) {
        JS_FreeValue(ctx, nothing->attributes);
        nothing->attributes = JS_UNDEFINED;
    }
    return nothing;
}

static JSAtom hidden[HIDDEN];    // names that pages can't see, like those of private fields

JSRuntime *engine_new(void) {
    static const JSMallocFunctions memory = { take_memory, give_memory_back, change_memory, large_size };
    JSRuntime *rt = JS_NewRuntime2(&memory, NULL);
    nothing = NULL;
    memset(hidden, 0, sizeof hidden);
    init_list_head(&waiting);
    zones_start();
    if (rt)
        JS_SetModuleLoaderFunc2(rt, find_address, load, NULL, NULL);
    return rt;
}

JSModuleDef *engine_module(JSContext *ctx, const char *text, size_t length, const char *address) {
    const JSValue value = JS_Eval(ctx, text, length, address, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(value))
        return NULL;
    JSModuleDef *m = JS_VALUE_GET_PTR(value);
    JS_FreeValue(ctx, value);    // the list of all modules still has it
    const JSValue meta = JS_GetImportMeta(ctx, m);
    JS_DefinePropertyValueStr(ctx, meta, "url", JS_NewString(ctx, address), JS_PROP_C_W_E);
    JS_FreeValue(ctx, meta);
    return m;
}

JSModuleDef *engine_need(JSModuleDef *m, int i) {
    return i < m->req_module_entries_count ? m->req_module_entries[i].module : NULL;
}

int engine_connect(JSContext *ctx, JSModuleDef *m) {
    for (int i = 0; i < m->req_module_entries_count; i++) {
        JSReqModuleEntry *need = &m->req_module_entries[i];
        if (need->module == nothing)
            need->module = js_host_resolve_imported_module_atom(ctx, m->module_name, need->module_name, need->attributes);
        if (!need->module || need->module == nothing)
            return 0;
    }
    return 1;
}

static int is_evaluating;

JSValue engine_run(JSContext *ctx, JSModuleDef *m) {
    is_evaluating++;
    const JSValue result = JS_EvalFunction(ctx, JS_NewModuleValue(ctx, m));
    is_evaluating--;
    return result;
}

int engine_promise(JSContext *ctx, JSValueConst promise) {
    struct list_head *at;
    list_for_each(at, &ctx->loaded_modules) {
        const JSModuleDef *m = list_entry(at, JSModuleDef, link);
        if (JS_IsObject(m->promise) && JS_VALUE_GET_PTR(m->promise) == JS_VALUE_GET_PTR(promise))
            return OF_MODULE;
    }
    return is_evaluating && !ctx->rt->current_stack_frame ? OF_ENGINE : NO_MODULE;  // all others come from functions that are running
}

void engine_set_kind(JSContext *ctx, JSModuleDef *m, JSValueConst attributes) {
    JS_FreeValue(ctx, m->attributes);
    m->attributes = JS_DupValue(ctx, attributes);
}

static void run_job(JSJobEntry *job) {
    JSContext *ctx = job->realm;
    list_del(&job->link);
    JS_FreeValue(ctx, job->job_func(ctx, job->argc, (JSValueConst *)job->argv));  // shortcut: jobs of QuickJS never fail, look at this if one does
    for (int i = 0; i < job->argc; i++)
        JS_FreeValue(ctx, job->argv[i]);
    js_free(ctx, job);
    JS_FreeContext(ctx);
}

static JSValue do_nothing(JSContext *ctx, int argc, JSValueConst *argv) {
    (void)ctx, (void)argc, (void)argv;
    return JS_UNDEFINED;
}

// An import() has: what to call when it worked, what to call if not, the script it's in, the name of the module, and attributes.
static int can_import(JSContext *ctx, JSJobEntry *job) {
    if (!JS_IsString(job->argv[2])) {  // code from a text, like that of eval(), goes by the address of the page
        JS_FreeValue(ctx, job->argv[2]);
        job->argv[2] = JS_NewString(ctx, "");
    }
    const char *from = JS_ToCString(ctx, job->argv[2]), *name = JS_ToCString(ctx, job->argv[3]);
    const int state = from && name ? module_import(ctx, from, name, job->argv[4]) : -1;
    JS_FreeCString(ctx, from);
    JS_FreeCString(ctx, name);
    if (state >= 0)
        return state;
    const JSValue error = JS_GetException(ctx);
    JS_FreeValue(ctx, JS_Call(ctx, job->argv[1], JS_UNDEFINED, 1, (JSValueConst *)&error));
    JS_FreeValue(ctx, error);
    return state;
}

static void import(JSContext *ctx, JSJobEntry *job) {
    const int state = can_import(ctx, job);
    if (state > 0) {
        is_evaluating++;
        run_job(job);
        is_evaluating--;
    } else if (!state) {
        list_del(&job->link);
        list_add_tail(&job->link, &waiting);
    } else {
        job->job_func = do_nothing;
        run_job(job);
    }
}

int engine_work(JSContext *ctx) {
    JSRuntime *rt = ctx->rt;
    if (list_empty(&rt->job_list))
        return 0;
    JSJobEntry *job = list_entry(rt->job_list.next, JSJobEntry, link);
    if (job->job_func == js_dynamic_import_job)
        import(ctx, job);
    else
        run_job(job);
    return 1;
}

int engine_imports(JSContext *ctx) {
    struct list_head all, *at, *next;
    int count = 0;
    if (list_empty(&waiting))
        return 0;
    all = waiting;                   // those that still have to wait go into the empty list again
    all.next->prev = all.prev->next = &all;
    init_list_head(&waiting);
    list_for_each_safe(at, next, &all)
        import(ctx, list_entry(at, JSJobEntry, link));
    list_for_each(at, &waiting)
        count++;
    return count;
}

const char *engine_script(JSContext *ctx) {
    const JSAtom name = JS_GetScriptOrModuleName(ctx, 0);
    const char *text = name == JS_ATOM_NULL ? NULL : JS_AtomToCString(ctx, name);
    JS_FreeAtom(ctx, name);
    return text;
}

JSValue engine_remembered(JSContext *ctx, JSValueConst object, int which) {
    JSProperty *place;
    return hidden[which] && find_own_property(&place, JS_VALUE_GET_OBJ(object), hidden[which]) ? JS_DupValue(ctx, place->u.value) : JS_UNDEFINED;
}

void engine_remember(JSContext *ctx, JSValueConst object, int which, JSValueConst value) {
    if (!hidden[which])
        hidden[which] = js_symbol_to_atom(ctx, JS_NewSymbolFromAtom(ctx, JS_ATOM_empty_string, JS_ATOM_TYPE_PRIVATE));
    JSProperty *place;
    if (find_own_property(&place, JS_VALUE_GET_OBJ(object), hidden[which]))
        JS_FreeValue(ctx, place->u.value);
    else
        place = add_property(ctx, JS_VALUE_GET_OBJ(object), hidden[which], JS_PROP_C_W_E);
    if (place)
        place->u.value = JS_DupValue(ctx, value);
}

int engine_index(JSAtom name) { return __JS_AtomIsTaggedInt(name) ? (int)__JS_AtomToUInt32(name) : -1; }

const char *engine_name(JSContext *ctx, JSAtom name) {
    return JS_AtomGetKind(ctx, name) == JS_ATOM_KIND_STRING ? JS_AtomToCString(ctx, name) : NULL;
}

word engine_word(JSContext *ctx, JSAtom name) {
    const char *text = engine_name(ctx, name);
    const word w = text ? word_known(text, strlen(text)) : W_NONE;
    JS_FreeCString(ctx, text);
    return w;
}

int engine_inherits(JSContext *ctx, JSValueConst object, JSAtom name) {
    const JSValue proto = JS_GetPrototype(ctx, object);
    const int is_there = JS_IsObject(proto) && JS_HasProperty(ctx, proto, name) != 0;
    JS_FreeValue(ctx, proto);
    return is_there;
}

int engine_set(JSContext *ctx, JSValueConst object, JSAtom name, JSValueConst value, JSValueConst receiver, int flags) {
    if (!engine_inherits(ctx, object, name))
        return JS_DefinePropertyValue(ctx, receiver, name, JS_DupValue(ctx, value), JS_PROP_C_W_E);
    const JSValue proto = JS_GetPrototype(ctx, object);
    const int result = JS_SetPropertyInternal(ctx, proto, name, JS_DupValue(ctx, value), receiver, flags);
    JS_FreeValue(ctx, proto);
    return result;
}

int engine_found(JSContext *ctx, JSPropertyDescriptor *to, JSValue value) {
    if (JS_IsUndefined(value))
        return 0;
    if (to)
        *to = (JSPropertyDescriptor){ JS_PROP_C_W_E, value, JS_UNDEFINED, JS_UNDEFINED };
    else
        JS_FreeValue(ctx, value);
    return 1;
}

static JSValue read_pattern(JSContext *ctx, const char *pattern) {
    const JSValue source = JS_NewString(ctx, pattern), flags = JS_NewString(ctx, "v"), code = js_compile_regexp(ctx, source, flags);
    JS_FreeValue(ctx, flags);
    if (!JS_IsException(code))
        return JS_NewRegexp(ctx, source, code);
    JS_FreeValue(ctx, source);
    JS_FreeValue(ctx, JS_GetException(ctx));
    return JS_UNDEFINED;
}

int engine_fits(JSContext *ctx, const char *pattern, const char *text) {
    const size_t room = strlen(pattern) + 8;
    char *whole = js_malloc(ctx, room);
    snprintf(whole, room, "^(?:%s)$", pattern);
    const JSValue alone = read_pattern(ctx, pattern), exact = JS_IsUndefined(alone) ? JS_UNDEFINED : read_pattern(ctx, whole);  // "a)(b" is only right with more around it
    const JSValue string = JS_NewString(ctx, text), found = JS_IsUndefined(exact) ? JS_UNDEFINED : js_regexp_exec(ctx, exact, 1, (JSValueConst *)&string);
    const int fits = !JS_IsNull(found);
    if (JS_IsException(found))
        JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, found);
    JS_FreeValue(ctx, string);
    JS_FreeValue(ctx, exact);
    JS_FreeValue(ctx, alone);
    js_free(ctx, whole);
    return fits;
}

int engine_numbers(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, uint32_t wanted) {
    JSPropertyEnum *all = *names = js_mallocz(ctx, (wanted + 1) * sizeof *all);
    for (uint32_t i = 0; all && i < wanted; i++)
        all[i] = (JSPropertyEnum){ 1, __JS_AtomFromUInt32(i) };
    *count = wanted;
    return all ? 0 : -1;
}
