// What scripts can do with the window, and texts as bytes.
#include "script.h"
#include <stdio.h>

#define COOKIES 65536            // so long all of a page's cookies together can be

#define UNUSED (void)ctx, (void)this, (void)argc, (void)argv

static JSValue text_or_null(JSContext *ctx, const char *text) { return text ? JS_NewString(ctx, text) : JS_NULL; }

FUNCTION(get_address) {
    UNUSED;
    return JS_NewString(ctx, window_address());
}

FUNCTION(get_from) {
    UNUSED;
    return JS_NewString(ctx, window_from());
}

FUNCTION(go_to) {                // an address, or null for the same one again, and whether it takes the place of this page
    UNUSED;
    const char *address = JS_IsNull(argv[0]) ? NULL : JS_ToCString(ctx, argv[0]);
    window_go(address, JS_ToBool(ctx, argv[1]));
    JS_FreeCString(ctx, address);
    return JS_UNDEFINED;
}

FUNCTION(open_window) {          // with this address
    UNUSED;
    const char *address = JS_ToCString(ctx, argv[0]);
    snprintf(now.opens, sizeof now.opens, "%s", address ? address : "");
    JS_FreeCString(ctx, address);
    return JS_UNDEFINED;
}

FUNCTION(go_back) {
    UNUSED;
    int32_t by;
    if (!JS_ToInt32(ctx, &by, argv[0]))
        window_back(by);
    return JS_UNDEFINED;
}

FUNCTION(set_visit) {            // an address, history.state as a text or null, and whether it's another visit
    UNUSED;
    const char *address = JS_ToCString(ctx, argv[0]), *state = JS_IsNull(argv[1]) ? NULL : JS_ToCString(ctx, argv[1]);
    if (address && same_website(address, now.address))
        window_visit(address, state, JS_ToBool(ctx, argv[2]));
    JS_FreeCString(ctx, address);
    JS_FreeCString(ctx, state);
    return JS_UNDEFINED;
}

FUNCTION(count_visits) {
    UNUSED;
    return JS_NewInt32(ctx, window_visits());
}

FUNCTION(get_visit_state) {
    UNUSED;
    return text_or_null(ctx, window_state());
}

FUNCTION(show_anchor) {          // an address with a # in it
    UNUSED;
    const char *address = JS_ToCString(ctx, argv[0]);
    if (address)
        window_show(address);
    JS_FreeCString(ctx, address);
    return JS_UNDEFINED;
}

FUNCTION(set_restores) {
    UNUSED;
    window_restores(JS_ToBool(ctx, argv[0]));
    return JS_UNDEFINED;
}

FUNCTION(send_form) {            // a form, and the button that did that, or null
    UNUSED;
    struct node *form = node_of(argv[0]);
    if (form)
        window_leave(form_send(form, node_of(argv[1]), 0, 0));
    return JS_UNDEFINED;
}

FUNCTION(ask_someone) {          // the kind, a text, and the answer that's there already. Returns the answer, or false
    UNUSED;
    int32_t kind;
    size_t length = 0;
    const char *text = JS_ToCString(ctx, argv[1]), *usual = JS_ToCStringLen(ctx, &length, argv[2]);
    struct edit answer = { .text = heap_take(1000), .room = 1000 };
    int is_yes = 0;
    if (text && usual && !JS_ToInt32(ctx, &kind, argv[0])) {
        edit_put(&answer, usual, length);
        answer.mark = 0;
        const double start = clock_now();
        is_yes = window_ask(kind, text, &answer);
        scripts_waited(start);
    }
    const JSValue result = is_yes ? kind == ASK_TEXT ? new_text(ctx, answer.text, answer.length) : JS_TRUE : JS_FALSE;
    heap_give_back(answer.text, answer.room);
    JS_FreeCString(ctx, text);
    JS_FreeCString(ctx, usual);
    return result;
}

FUNCTION(get_selected) {         // what someone has marked with the mouse
    UNUSED;
    const size_t room = 1 << 20;
    char *text = heap_take(room);
    const JSValue result = new_text(ctx, text, select_copy(text, room));
    heap_give_back(text, room);
    return result;
}

FUNCTION(copy_text) {
    UNUSED;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (text)
        window_copy(text, length);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

// Texts as bytes. Half a character, like the first part of an emoji alone, is a \ufffd there.
JSValue bytes_new(JSContext *ctx, const uint8_t *bytes, size_t size) {
    const JSValue buffer = JS_NewArrayBufferCopy(ctx, bytes ? bytes : (const uint8_t *)"", size);
    const JSValue array = JS_IsException(buffer) ? JS_EXCEPTION : JS_NewTypedArray(ctx, 3, (JSValueConst[]){ buffer, JS_UNDEFINED, JS_UNDEFINED }, JS_TYPED_ARRAY_UINT8);
    JS_FreeValue(ctx, buffer);
    return array;
}

FUNCTION(get_bytes) {
    UNUSED;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!text)
        return JS_EXCEPTION;
    char *copy = NULL;
    for (size_t i = 0; i + 2 < length; i++)
        if ((uint8_t)text[i] == 0xed && (uint8_t)text[i + 1] >= 0xa0) {
            if (!copy)
                copy = memcpy(heap_take(length), text, length);
            memcpy(copy + i, "\xef\xbf\xbd", 3);
        }
    const JSValue bytes = bytes_new(ctx, (const uint8_t *)(copy ? copy : text), length);
    heap_give_back(copy, length);
    JS_FreeCString(ctx, text);
    return bytes;
}

const uint8_t *bytes_in(JSContext *ctx, JSValueConst value, size_t *size) {
    size_t offset = 0, length = 0, whole = 0;
    if (JS_IsArrayBuffer(value))
        return JS_GetArrayBuffer(ctx, size, value);
    const JSValue buffer = JS_GetTypedArrayBuffer(ctx, value, &offset, &length, NULL);
    if (JS_IsException(buffer))
        return NULL;
    const uint8_t *bytes = JS_GetArrayBuffer(ctx, &whole, buffer);
    JS_FreeValue(ctx, buffer);
    *size = length;
    return bytes ? bytes + offset : NULL;
}

static JSValue text_of(JSContext *ctx, const uint8_t *bytes, size_t size, int is_strict, size_t *left) {  // left: at the end, if that isn't a whole letter
    chars text = { 0 };
    size_t wrong = 0, length;
    if (left)
        *left = 0;
    for (size_t i = 0; i < size; i += length) {
        if (bytes[i] < 0x80) {
            length = 1;
            if (wrong)
                ADD(&text) = bytes[i];
            continue;
        }
        const int is_good = is_whole_letter(bytes + i, size - i, &length);
        if (is_good < 0 && left) {
            *left = size - i;
            size = i;
            break;
        }
        if (is_good <= 0 && !wrong++)    // until now, all of it could have stayed where it is
            for (size_t k = 0; k < i; k++)
                ADD(&text) = bytes[k];
        for (size_t k = 0; wrong && k < (is_good > 0 ? length : 3); k++)
            ADD(&text) = is_good > 0 ? bytes[i + k] : (uint8_t)"\xef\xbf\xbd"[k];
    }
    const JSValue result = wrong && is_strict ? JS_UNDEFINED : wrong ? new_text(ctx, text.items, text.count) : new_text(ctx, (const char *)bytes, size);
    free(text.items);
    return result;
}

FUNCTION(keep_file) {            // an address like blob:https://example.com/1234, and the bytes that are there from now on. Without them, it's gone
    UNUSED;
    size_t size = 0;
    const char *address = JS_ToCString(ctx, argv[0]);
    const uint8_t *bytes = argc > 1 ? bytes_in(ctx, argv[1], &size) : NULL;
    if (address)
        page_keep(address, bytes, size, argc > 1);
    JS_FreeCString(ctx, address);
    return JS_UNDEFINED;
}

FUNCTION(read_bytes) {           // UTF-8, whether mistakes matter, and whether more is coming. Returns the text and how many bytes of the end are missing
    UNUSED;
    size_t size = 0, left = 0;
    const uint8_t *bytes = bytes_in(ctx, argv[0], &size);
    if (!bytes && size)
        return JS_EXCEPTION;
    const JSValue text = text_of(ctx, bytes, size, JS_ToBool(ctx, argv[1]), JS_ToBool(ctx, argv[2]) ? &left : NULL), both = JS_NewArray(ctx);
    JS_DefinePropertyValueUint32(ctx, both, 0, text, JS_PROP_C_W_E);
    JS_DefinePropertyValueUint32(ctx, both, 1, JS_NewInt64(ctx, left), JS_PROP_C_W_E);
    return both;
}

// Names of encodings: the official one for any other. Without a name, that's how the page is written.
FUNCTION(name_encoding) {
    UNUSED;
    size_t length;
    const char *name = JS_IsUndefined(argv[0]) ? NULL : JS_ToCStringLen(ctx, &length, argv[0]);
    const int found = name ? encoding_named(name, length) : JS_IsUndefined(argv[0]) ? now.encoding : -1;
    JS_FreeCString(ctx, name);
    return found < 0 ? JS_UNDEFINED : JS_NewString(ctx, encoding_name(found));
}

FUNCTION(decode) {               // bytes, and the name of their encoding
    UNUSED;
    size_t size = 0, length;
    const uint8_t *bytes = bytes_in(ctx, argv[0], &size);
    const char *name = JS_ToCStringLen(ctx, &length, argv[1]);
    const int encoding = name ? encoding_named(name, length) : -1;
    char *text = encoding >= 0 ? text_read(bytes ? bytes : (const uint8_t *)"", size, encoding, &length) : NULL;
    JS_FreeCString(ctx, name);
    const JSValue result = text ? new_text(ctx, text, length) : JS_ThrowOutOfMemory(ctx);
    free(text);
    return result;
}

FUNCTION(encode) {               // one letter, as a number in the page's encoding. Less than 0 if it has no such letter
    UNUSED;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]), *at = text;
    const int byte = text ? encoding_byte(now.encoding, read_utf8(&at, text + length)) : -1;
    JS_FreeCString(ctx, text);
    return JS_NewInt32(ctx, byte);
}

FUNCTION(read_percent) {         // %41 is an A. Returns a text, or bytes if someone wants that
    UNUSED;
    size_t length, size = 0;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!text)
        return JS_EXCEPTION;
    uint8_t *bytes = heap_take(length + 1);
    for (size_t i = 0; i < length; i++) {
        unsigned code;
        const int is_code = text[i] == '%' && i + 2 < length && strspn(text + i + 1, "0123456789abcdefABCDEF") >= 2;
        if (is_code && sscanf(text + i + 1, "%2x", &code) == 1)
            bytes[size++] = code, i += 2;
        else
            bytes[size++] = text[i];
    }
    const JSValue result = argc > 1 && JS_ToBool(ctx, argv[1]) ? bytes_new(ctx, bytes, size) : text_of(ctx, bytes, size, 0, NULL);
    heap_give_back(bytes, length + 1);
    JS_FreeCString(ctx, text);
    return result;
}

FUNCTION(get_cookies) {
    UNUSED;
    char *text = heap_take(COOKIES);
    const JSValue result = new_text(ctx, text, window_remember(ASK_COOKIES, text, COOKIES));
    heap_give_back(text, COOKIES);
    return result;
}

FUNCTION(set_cookie) {
    UNUSED;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (text && length < COOKIES)
        window_remember(ASK_COOKIE, (char *)text, length);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

// What websites keep as long as this window is open. For the others, RYGAN has a file.
static struct kept { struct kept *next; char *website, *text; } *all_kept;

static struct kept *kept_for(const char *address) {
    struct kept *k = all_kept;
    while (k && !same_website(k->website, address))
        k = k->next;
    return k;
}

static void drop_kept(struct kept *k) { free(k->website), free(k->text), free(k); }

static void keep_in_window(const char *text) {
    struct kept *new = calloc(1, sizeof *new);
    if (!new)
        return;
    *new = (struct kept){ all_kept, strdup(now.address), strdup(text) };
    if (!new->website || !new->text) {
        drop_kept(new);
        return;
    }
    size_t size = strlen(text);
    for (struct kept **at = &new->next, *old; (old = *at);) {  // what was there before goes, and the oldest ones if it's too much
        size += strlen(old->text);
        if (same_website(old->website, now.address) || size > 3 * KEPT_ROOM)
            *at = old->next, drop_kept(old);
        else
            at = &old->next;
    }
    all_kept = new;
}

FUNCTION(get_kept) {             // of this website: what stays, or, with true, what's only for this window
    UNUSED;
    if (JS_ToBool(ctx, argv[0])) {
        const struct kept *k = kept_for(now.address);
        return JS_NewString(ctx, k ? k->text : "");
    }
    const size_t size = window_remember(ASK_KEPT, NULL, 0);
    char *text = heap_take(size + 1);
    window_remember(ASK_KEPT, text, size);
    const JSValue result = new_text(ctx, text, size);
    heap_give_back(text, size + 1);
    return result;
}

FUNCTION(keep) {                 // a text, and the same again
    UNUSED;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (text && length <= KEPT_ROOM && JS_ToBool(ctx, argv[1]))
        keep_in_window(text);
    else if (text && length <= KEPT_ROOM)
        window_remember(ASK_KEEP, (char *)text, length);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

const struct functions window_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("address", 0, get_address), JS_CFUNC_DEF("from", 0, get_from), JS_CFUNC_DEF("go", 2, go_to), JS_CFUNC_DEF("openWindow", 1, open_window),
        JS_CFUNC_DEF("back", 1, go_back),
              JS_CFUNC_DEF("visit", 3, set_visit), JS_CFUNC_DEF("visits", 0, count_visits), JS_CFUNC_DEF("visitState", 0, get_visit_state),
              JS_CFUNC_DEF("showAnchor", 1, show_anchor), JS_CFUNC_DEF("restores", 1, set_restores), JS_CFUNC_DEF("send", 2, send_form),
              JS_CFUNC_DEF("ask", 3, ask_someone), JS_CFUNC_DEF("bytes", 1, get_bytes), JS_CFUNC_DEF("fromBytes", 3, read_bytes), JS_CFUNC_DEF("encoding", 1, name_encoding), JS_CFUNC_DEF("decode", 2, decode), JS_CFUNC_DEF("encode", 1, encode),
              JS_CFUNC_DEF("unescape", 2, read_percent), JS_CFUNC_DEF("selected", 0, get_selected), JS_CFUNC_DEF("copy", 1, copy_text),
              JS_CFUNC_DEF("keepFile", 1, keep_file), JS_CFUNC_DEF("cookies", 0, get_cookies), JS_CFUNC_DEF("setCookie", 1, set_cookie),
              JS_CFUNC_DEF("kept", 1, get_kept), JS_CFUNC_DEF("keep", 2, keep)),
    { 0 }
};
