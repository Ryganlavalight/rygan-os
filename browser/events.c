// Scripts get to know what someone does with the mouse and the keys, and can do the same things themselves. See js/input.js.
#include "script.h"
#include <bearssl.h>
#include <stdio.h>
#include <sys/random.h>

static int wants_usual(int count, JSValue *args) {
    const JSValue result = script_hook(HOOK_input, count, args);
    const int is_wanted = !JS_IsBool(result) || JS_ToBool(scripts, result);
    JS_FreeValue(scripts, result);
    return is_wanted;
}

int scripts_hear(const char *what, struct node *n, float a, float b, float c) {
    return !scripts || !n || wants_usual(5, (JSValue[]){ JS_NewString(scripts, what), object_of(scripts, n), JS_NewFloat64(scripts, a), JS_NewFloat64(scripts, b), JS_NewFloat64(scripts, c) });
}

int scripts_hear_both(const char *what, struct node *n, struct node *other) {
    return !scripts || !n || wants_usual(3, (JSValue[]){ JS_NewString(scripts, what), object_of(scripts, n), object_of(scripts, other) });
}

int scripts_hear_text(const char *what, struct node *n, const char *kind, const char *text, size_t length) {
    return !scripts || !n || wants_usual(4, (JSValue[]){ JS_NewString(scripts, what), object_of(scripts, n), JS_NewString(scripts, kind), new_text(scripts, text, length) });
}

#define UNUSED (void)ctx, (void)this, (void)argc, (void)argv

FUNCTION(give_focus) {           // to a part or null, and whether there's a line around it. Returns whether it has that now
    UNUSED;
    struct node *n = node_of(argv[0]);
    n = n && page_first_field(n) ? page_first_field(n) : n;
    if (n && !page_can_focus(n))
        return JS_FALSE;
    news |= page_focus(n, JS_ToBool(ctx, argv[1])) & (PAINT | FIELD | PLACES);
    return JS_NewBool(ctx, now.focused == n);
}

FUNCTION(first_field_in) {       // a dialog: what wants to be the first, or whatever Tab gets to first
    UNUSED;
    struct node *n = node_of(argv[0]);
    return object_of(ctx, n ? page_first_in(n, JS_ToBool(ctx, argv[1])) : NULL);
}

FUNCTION(follow_link_of) {
    UNUSED;
    const struct node *n = node_of(argv[0]);
    now.link = n ? node_value(n, W_href) : NULL;
    now.save_as = n ? node_value(n, W_download) : NULL;
    now.form = NULL;
    if (now.link)
        window_leave(LEAVES);
    return JS_UNDEFINED;
}

FUNCTION(is_above_page) {        // like a dialog. With a value, that changes it
    UNUSED;
    struct node *n = node_of(argv[0]);
    if (n && argc > 1)
        page_raise(n, JS_ToBool(ctx, argv[1]));
    return JS_NewBool(ctx, n && n->state & IS_ABOVE);
}

FUNCTION(measure_text) {         // how wide a text is in a font like "bold 12px Arial"
    UNUSED;
    size_t length;
    const char *font = JS_ToCString(ctx, argv[0]), *text = JS_ToCStringLen(ctx, &length, argv[1]);
    const float wide = font && text ? look_width(font, text, length) : 0;
    JS_FreeCString(ctx, font);
    JS_FreeCString(ctx, text);
    return JS_NewFloat64(ctx, wide);
}

FUNCTION(get_random) {           // so many bytes that nobody can guess
    UNUSED;
    uint32_t count;
    uint8_t *bytes = JS_ToUint32(ctx, &count, argv[0]) || count > 65536 ? NULL : heap_take(count + 1);
    size_t done = 0;
    for (ssize_t got; bytes && done < count && (got = getrandom(bytes + done, count - done, 0)) > 0;)
        done += got;
    const JSValue result = bytes && done == count ? bytes_new(ctx, bytes, count) : script_error(ctx, "OperationError", "There are no random numbers.");
    heap_give_back(bytes, count + 1);
    return result;
}

FUNCTION(get_digest) {           // of these bytes, like "SHA-256" makes it. Nothing if it doesn't know that way
    static const struct { const char *name; const br_hash_class *way; } ways[] = { { "SHA-1", &br_sha1_vtable }, { "SHA-256", &br_sha256_vtable },
                                                                                    { "SHA-384", &br_sha384_vtable }, { "SHA-512", &br_sha512_vtable } };
    (void)this, (void)argc;
    size_t length;
    const char *name = JS_ToCString(ctx, argv[0]);
    const uint8_t *bytes = bytes_in(ctx, argv[1], &length);
    JSValue result = JS_UNDEFINED;
    for (size_t i = 0; name && bytes && i < sizeof ways / sizeof *ways; i++)
        if (!strcasecmp(name, ways[i].name)) {
            br_hash_compat_context c;
            uint8_t digest[64];
            ways[i].way->init(&c.vtable);
            ways[i].way->update(&c.vtable, bytes, length);
            ways[i].way->out(&c.vtable, digest);
            result = JS_NewArrayBufferCopy(ctx, digest, ways[i].way->desc >> BR_HASHDESC_OUT_OFF & BR_HASHDESC_OUT_MASK);
        }
    JS_FreeCString(ctx, name);
    return result;
}

const struct functions event_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("focus", 2, give_focus), JS_CFUNC_DEF("firstField", 2, first_field_in), JS_CFUNC_DEF("follow", 1, follow_link_of), JS_CFUNC_DEF("isAbove", 1, is_above_page),
              JS_CFUNC_DEF("measure", 2, measure_text), JS_CFUNC_DEF("random", 1, get_random), JS_CFUNC_DEF("digest", 2, get_digest)),
    { 0 }
};
