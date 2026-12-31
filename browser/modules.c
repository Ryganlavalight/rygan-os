// Scripts that say which others they need: import and export. All of them have to be here before the first one runs.
#include "script.h"

struct module {
    struct module *next;
    const char *address;
    struct file *file;           // where its text comes from, or NULL if it's written on the page
    JSModuleDef *read;           // once it's here
    JSValue error, attributes;
    int is_broken, is_connected;
    uint32_t seen;               // by the last walk through all that belong together. They can need each other in circles
    struct module **needs;
    int need_count, need_room;
};
static struct module *modules, *reading;
static uint32_t walk;

static struct module *new_module(const char *address) {
    struct module *m = pool_take(&page_pool, sizeof *m);
    m->address = pool_copy(&page_pool, address, strlen(address));
    m->error = m->attributes = JS_UNDEFINED;
    m->next = modules;
    return modules = m;
}

struct module *module_of(const char *address) {
    for (struct module *m = modules; m; m = m->next)
        if (m->file && !strcmp(m->address, address))
            return m;
    struct module *m = new_module(address);
    m->file = page_file(address, strlen(address), SCRIPTS);
    m->is_broken = !m->file;
    return m;
}

static void add_need(struct module *m, struct module *need) {
    if (m->need_count == m->need_room) {
        struct module **more = pool_take(&page_pool, (m->need_room * 2 + 8) * sizeof *more);
        if (m->need_count)
            memcpy(more, m->needs, m->need_count * sizeof *more);
        m->needs = more;
        m->need_room = m->need_room * 2 + 8;
    }
    m->needs[m->need_count++] = need;
}

static void read_module(struct module *m, const char *text, size_t length) {
    struct module *before = reading;
    reading = m;
    m->read = engine_module(scripts, text, length, m->address);
    reading = before;
    int i = 0;
    for (JSModuleDef *need; m->read && (need = engine_need(m->read, i++));)  // module_needs() doesn't hear of those that have been read already
        for (struct module *one = modules; one; one = one->next)
            if (one->read == need)
                add_need(m, one);
    if (m->read)
        engine_set_kind(scripts, m->read, m->attributes);
    else
        m->error = JS_GetException(scripts);
    m->is_broken = !m->read;
}

struct module *module_inline(const char *text, size_t length) {
    struct module *m = new_module(now.base);
    read_module(m, text, length);
    return m;
}

// Called by the engine, while it reads a module.
void module_needs(const char *address, JSValueConst attributes) {
    struct module *m = module_of(address);
    if (!m->read && JS_IsUndefined(m->attributes))
        m->attributes = JS_DupValue(scripts, attributes);
    add_need(reading, m);
}

static void look_at_file(struct module *m) {
    if (m->read || m->is_broken || !m->file)
        return;
    if (m->file->state == MISSING) {
        JS_ThrowTypeError(scripts, "Failed to fetch dynamically imported module: %s", m->address);
        m->error = JS_GetException(scripts);
        m->is_broken = 1;
    }
    if (m->file->state != HERE)
        return;
    chars text = { 0 };
    const JSValue type = JS_IsObject(m->attributes) ? JS_GetPropertyStr(scripts, m->attributes, "type") : JS_UNDEFINED;
    const char *name = JS_IsString(type) ? JS_ToCString(scripts, type) : NULL;
    for (const char *c = "export default "; name && !strcmp(name, "json") && *c; c++)
        ADD(&text) = *c;
    JS_FreeCString(scripts, name);
    JS_FreeValue(scripts, type);
    if (!text.count) {
        read_module(m, (const char *)m->file->data, m->file->size);
        return;
    }
    for (size_t i = 0; i <= m->file->size; i++)
        ADD(&text) = i < m->file->size ? m->file->data[i] : 0;
    read_module(m, text.items, text.count - 1);
    free(text.items);
}

static int look_through(struct module *m, int connects) {  // the state of this one with all that it needs
    int state = 1;
    if (m->seen == walk)
        return 1;
    m->seen = walk;
    look_at_file(m);
    if (m->is_broken)
        return -1;
    if (!m->read)
        return 0;
    for (int i = 0; i < m->need_count && state >= 0; i++) {
        const int one = look_through(m->needs[i], connects);
        state = one < state ? one : state;
        if (one < 0 && !m->is_broken) {
            m->is_broken = 1;
            m->error = JS_DupValue(scripts, m->needs[i]->error);
        }
    }
    if (connects && !m->is_connected && !(m->is_connected = engine_connect(scripts, m->read))) {
        JS_ThrowTypeError(scripts, "%s can't be put together with what it needs", m->address);
        m->error = JS_GetException(scripts);
        m->is_broken = 1;
        return -1;
    }
    return state;
}

int module_state(struct module *m) {
    walk++;
    const int state = look_through(m, 0);
    if (state <= 0 || m->is_connected)
        return state;
    walk++;
    return look_through(m, 1);
}

void module_run(struct module *m) {
    if (m->is_broken || !m->read) {
        JS_Throw(scripts, JS_DupValue(scripts, m->error));
        script_failed();
        return;
    }
    const JSValue result = engine_run(scripts, m->read);  // a promise. If nobody looks at it, script.c does
    if (JS_IsException(result))
        script_failed();
    JS_FreeValue(scripts, result);
}

// Called by the engine for names like "./tools.js", or "vue" if the page has a list of such names.
char *module_address(JSContext *ctx, const char *from, const char *name) {
    const JSValue address = script_ask(HOOK_resolve, 2, (JSValue[]){ JS_NewString(ctx, scheme_of(from) ? from : now.base), JS_NewString(ctx, name) });
    const char *text = JS_IsString(address) ? JS_ToCString(ctx, address) : NULL;
    char *copy = text && *text ? js_strdup(ctx, text) : NULL;
    if (!copy)
        JS_ThrowTypeError(ctx, "Failed to resolve module specifier '%s'", name);
    JS_FreeCString(ctx, text);
    JS_FreeValue(ctx, address);
    return copy;
}

int module_import(JSContext *ctx, const char *from, const char *name, JSValueConst attributes) {
    char *address = module_address(ctx, from, name);
    if (!address)
        return -1;
    struct module *m = module_of(address);
    js_free(ctx, address);
    if (!m->read && JS_IsUndefined(m->attributes))
        m->attributes = JS_DupValue(ctx, attributes);
    const int state = module_state(m);
    if (state < 0)
        JS_Throw(ctx, JS_DupValue(ctx, m->error));
    return state;
}

void modules_stop(void) { modules = reading = NULL; }
