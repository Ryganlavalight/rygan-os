// Pictures and style sheets tell scripts when they're here, or that they won't come.
#include "script.h"

struct wait { struct node *node; JSValue object; };  // the object keeps the node, even if it isn't on the page
static LIST(struct wait) waits;

void loads_forget(void) { waits.count = 0; }

static int has_word(const char *list, const char *word) {
    const size_t length = strlen(word);
    for (const char *at = list; at && *at; at += strcspn(at, " \t\n"), at += strspn(at, " \t\n"))
        if (strcspn(at, " \t\n") == length && same(at, length, word))
            return 1;
    return 0;
}

static int is_loaded_by(const struct node *n) {  // whether it has a file that a script can wait for
    const char *rel = node_is(n, W_link) && node_has(n, W_href) ? node_value(n, W_rel) : NULL;
    return node_is(n, W_iframe) || (node_is(n, W_style) && n->first) || (node_is(n, W_img) ? node_has(n, W_src) || node_has(n, W_srcset) : 0) || has_word(rel, "stylesheet") || has_word(rel, "preload") || has_word(rel, "modulepreload");
}

void load_watch(struct node *n) {
    if (!scripts || n->state & LOADS || !is_loaded_by(n))
        return;
    n->state |= LOADS;
    ADD(&waits) = (struct wait){ n, object_of(scripts, n) };
}

void loads_look(struct node *top) {
    for (struct node *n = top; n; n = node_next_whole(n, top))
        if (n->kind == ELEMENT && (n->name == W_img || n->name == W_link || n->name == W_iframe || n->name == W_style))
            load_watch(n);
}

// Pictures on the page are up to the layout, because those that are far away can wait. All others are needed right now.
static struct file *file_of(struct node *n) {
    const int is_on_page = node_top(n) == now.page.root;
    if (node_is(n, W_link))
        return is_on_page ? page_sheet(n) : NULL;
    return n->file || (is_on_page && (news & (STYLES_TOO | LOOKS | PLACES) || n->box)) ? n->file : picture_file(n);
}

static const char *what_happened(struct node *n) {  // NULL if that's still open
    float w, h, ratio;
    const int is_link = node_is(n, W_link);
    if (node_is(n, W_iframe))    // see js/frames.js
        return "load";
    if (node_is(n, W_style))     // with all others that it begins with
        return page_waits() || node_top(n) != now.page.root ? NULL : "load";
    struct file *f = file_of(n);
    if (!f && is_link)           // it's for another screen, or for later. Scripts often only wait for this to use it then
        return node_top(n) == now.page.root ? "load" : NULL;
    if (!f)
        return node_top(n) == now.page.root && news & (STYLES_TOO | LOOKS | PLACES) ? NULL : "error";
    return f->state == MISSING ? "error" : f->state != HERE ? NULL : is_link || picture_size(f, &w, &h, &ratio) ? "load" : "error";
}

int loads_tell(void) {           // one at a time. Returns 0 if there's none
    for (size_t i = 0; scripts && i < waits.count; i++) {
        const struct wait w = waits.items[i];
        const char *event = w.node->state & LOADS ? what_happened(w.node) : "";
        if (!event)
            continue;
        memmove(&waits.items[i], &waits.items[i + 1], (--waits.count - i) * sizeof w);
        if (*event)
            script_hook(HOOK_fire, 2, (JSValue[]){ JS_DupValue(scripts, w.object), JS_NewString(scripts, event) });
        JS_FreeValue(scripts, w.object);
        return 1;
    }
    return 0;
}

static JSValue get_picture(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // whether it's complete, its width and height, and its address
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    struct file *f = n ? file_of(n) : NULL;
    float w = 0, h = 0, ratio;
    const int is_here = f && picture_size(f, &w, &h, &ratio);
    if (is_here)
        picture_fill_in(&w, &h, ratio, 300, 150);
    const JSValue all[] = { JS_NewBool(ctx, !f ? !n || !is_loaded_by(n) : f->state == HERE || f->state == MISSING), JS_NewInt32(ctx, is_here ? w : 0),
                            JS_NewInt32(ctx, is_here ? h : 0), JS_NewString(ctx, f ? f->address : "") }, list = JS_NewArray(ctx);
    for (int i = 0; i < 4; i++)
        JS_DefinePropertyValueUint32(ctx, list, i, all[i], JS_PROP_C_W_E);
    return list;
}

const struct functions load_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("picture", 1, get_picture)),
    { 0 }
};
