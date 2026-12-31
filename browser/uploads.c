// The files that someone has chosen for a field. A page gets to know what they're called and what's in them, but not where they are.
#include "script.h"
#include <strings.h>

static FLEETING LIST(struct upload *) uploads;  // in the order that they were chosen
static FLEETING int last_number;

static void drop(struct upload *u) {
    if (--u->uses)
        return;
    heap_give_back(u->name, strlen(u->name) + 1);
    heap_give_back(u->bytes, u->room);
    heap_give_back(u, sizeof *u);
}

void upload_add(struct node *field, const char *name, uint8_t *bytes, size_t size, size_t room) {
    struct upload *u = heap_take(sizeof *u);
    *u = (struct upload){ .field = field, .number = ++last_number, .name = strcpy(heap_take(strlen(name) + 1), name), .bytes = bytes, .size = size,
                          .room = room, .uses = 1 };
    ADD(&uploads) = u;
    news |= PLACES;              // its name is a part of how the field looks
}

void uploads_drop(const struct node *field) {
    size_t left = 0;
    for (size_t i = 0; i < uploads.count; i++)
        if (uploads.items[i]->field == field)
            drop(uploads.items[i]), news |= PLACES;
        else
            uploads.items[left++] = uploads.items[i];
    uploads.count = left;
}

void uploads_forget(void) { uploads.count = 0; }

const struct upload *upload_of(const struct node *field, int place) {
    for (size_t i = 0; i < uploads.count; i++)
        if (uploads.items[i]->field == field && !place--)
            return uploads.items[i];
    return NULL;
}

const char *upload_type(const char *name) {
    static const char *const types[][2] = {
        { ".txt", "text/plain" }, { ".html", "text/html" }, { ".htm", "text/html" }, { ".css", "text/css" }, { ".csv", "text/csv" }, { ".js", "text/javascript" },
        { ".md", "text/markdown" }, { ".json", "application/json" }, { ".xml", "text/xml" }, { ".pdf", "application/pdf" }, { ".zip", "application/zip" },
        { ".gz", "application/gzip" }, { ".png", "image/png" }, { ".jpg", "image/jpeg" }, { ".jpeg", "image/jpeg" }, { ".gif", "image/gif" },
        { ".webp", "image/webp" }, { ".svg", "image/svg+xml" }, { ".bmp", "image/bmp" }, { ".ico", "image/x-icon" }, { ".mp3", "audio/mpeg" },
        { ".wav", "audio/wav" }, { ".mp4", "video/mp4" }, { ".webm", "video/webm" }, { ".bin", "application/octet-stream" },
    };
    const char *ending = strrchr(name, '.');
    for (size_t i = 0; ending && i < sizeof types / sizeof *types; i++)
        if (!strcasecmp(ending, types[i][0]))
            return types[i][1];
    return "";
}

#define UNUSED (void)ctx, (void)this, (void)argc, (void)argv

FUNCTION(choose_file) {          // for this field
    UNUSED;
    now.wants_file = node_of(argv[0]);
    return JS_UNDEFINED;
}

FUNCTION(upload_number) {        // another one whenever there are other files in this field
    UNUSED;
    const struct node *n = node_of(argv[0]);
    const struct upload *last = NULL;
    for (int i = 0; n && upload_of(n, i); i++)
        last = upload_of(n, i);
    return JS_NewInt32(ctx, last ? last->number : 0);
}

static void is_unused(JSRuntime *runtime, void *upload, void *bytes) {
    (void)runtime, (void)bytes;
    drop(upload);
}

// The files in a field, each with its name, its type and its bytes. Those aren't copied, because files can be big.
FUNCTION(get_uploads) {
    UNUSED;
    const struct node *n = node_of(argv[0]);
    const JSValue all = JS_NewArray(ctx);
    for (int i = 0; n && upload_of(n, i); i++) {
        struct upload *u = (struct upload *)upload_of(n, i);
        const JSValue one = JS_NewArray(ctx), buffer = JS_NewArrayBuffer(ctx, u->bytes, u->size, is_unused, u, 0);
        if (!JS_IsException(buffer))
            u->uses++;
        JS_DefinePropertyValueUint32(ctx, one, 0, JS_NewString(ctx, u->name), JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, one, 1, JS_NewString(ctx, upload_type(u->name)), JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, one, 2, buffer, JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, all, i, one, JS_PROP_C_W_E);
    }
    return all;
}

FUNCTION(set_uploads) {          // the field gets these files instead, as names and bytes in turn
    UNUSED;
    struct node *n = node_of(argv[0]);
    if (n)
        uploads_drop(n);
    for (int i = 1; n && i + 1 < argc; i += 2) {
        size_t size = 0;
        const char *name = JS_ToCString(ctx, argv[i]);
        const uint8_t *bytes = bytes_in(ctx, argv[i + 1], &size);
        if (name)
            upload_add(n, name, memcpy(heap_take(size + 1), bytes ? bytes : (const uint8_t *)"", size), size, size + 1);
        JS_FreeCString(ctx, name);
    }
    return JS_UNDEFINED;
}

const struct functions upload_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("chooseFile", 1, choose_file), JS_CFUNC_DEF("uploadNumber", 1, upload_number), JS_CFUNC_DEF("uploads", 1, get_uploads),
              JS_CFUNC_DEF("setUploads", 1, set_uploads)),
    { 0 }
};
