// Lists that scripts get from the page, like childNodes or classList. Most of them change with the page, so what's in them is
// only worked out when someone looks.
#include "script.h"

struct list {
    int kind;
    JSValue owner;               // the object of the part that it's about
    word *names;                 // of tags or classes, or the attribute for LIST_WORDS
    int name_count;
    uint32_t version;            // of the page when it was filled
    struct node **nodes;
    int count, room;
    JSValue *objects;            // only for a fixed one, so that they stay
};
static JSClassID list_class, data_class;
static JSValue protos[LIST_KINDS];

static struct list *list_of(JSContext *ctx, JSValueConst value) {
    struct list *l = JS_GetOpaque(value, list_class);
    if (!l)
        JS_ThrowTypeError(ctx, "Illegal invocation");
    return l;
}

static int is_named(const struct node *n, const struct list *l) {
    int found = 0;
    for (int i = 0; i < l->name_count; i++)
        for (int c = 0; c < n->class_count; c++)
            if (n->classes[c] == l->names[i]) {
                found++;
                break;
            }
    return found == l->name_count && found;
}

int has_name(const struct node *n, word name) {
    const char *value = node_value(n, W_name);
    return name && (n->id == name || (value && word_known(value, strlen(value)) == name));
}

int is_named_like(const struct node *n, word name, int in_window) {
    const char *value = n->kind == ELEMENT ? node_value(n, W_name) : NULL;
    const int has_id = n->kind == ELEMENT && n->id == name, fits = value && word_known(value, strlen(value)) == name;
    if (has_id && in_window)
        return 1;
    return (node_is(n, W_img) && (fits || (has_id && value && *value))) || (node_is(n, W_object) && (fits || has_id))
           || (fits && (node_is(n, W_form) || node_is(n, W_embed) || node_is(n, W_iframe)));
}

static int belongs(const struct list *l, const struct node *n, const struct node *top) {
    if (l->kind == LIST_NODES)
        return 1;
    if (n->kind != ELEMENT)
        return 0;
    const word name = l->name_count ? l->names[0] : W_NONE;
    const char *value;
    switch (l->kind) {
    case LIST_TAGS:
        return !name || n->name == (n->space == OTHER && l->name_count > 1 ? l->names[1] : name);
    case LIST_SPACED: {          // names: in small letters and as it was written (none for all), the namespace, and if any will do
        const char *colon = n->space == OTHER ? strchr(word_text(n->name), ':') : NULL, *space = space_of(n), *wanted = l->names[2] ? word_text(l->names[2]) : "";
        const word own = colon ? word_known(colon + 1, strlen(colon + 1)) : n->name;
        return (!name || own == l->names[n->space == OTHER]) && (l->names[3] || !strcmp(space ? space : "", wanted));
    }
    case LIST_NAMED:
        return is_named_like(n, name, l->names[1]);
    case LIST_CLASSES:
        return is_named(n, l);
    case LIST_NAMES:
        return n->space == HTML && (value = node_value(n, W_name)) && word_known(value, strlen(value)) == name;
    case LIST_LINKS:
        return (node_is(n, W_a) || node_is(n, W_area)) && node_has(n, W_href);
    case LIST_FIELDS:
        return ((field_is(n) && n->name != W_option && n->name != W_optgroup && field_kind(n) != IMAGE_FIELD) || node_is(n, W_output) || node_is(n, W_object))
               && (node_is(top, W_form) ? form_of(n) == top : n != top && node_contains(top, n));  // or it's a <fieldset>
    case LIST_OPTIONS: case LIST_CHOSEN:
        return node_is(n, W_option) && select_of(n) == top && (l->kind == LIST_OPTIONS || n->state & CHECKED);
    case LIST_BODIES:
        return node_is(n, W_tbody);
    case LIST_CELLS:
        return node_is(n, W_td) || node_is(n, W_th);
    default:
        return 1;                // LIST_PARTS
    }
}

static void add_node(struct list *l, struct node *n) {
    if (l->count == l->room) {
        const int room = l->room ? l->room * 2 : 16;
        struct node **more = heap_take(room * sizeof *more);
        if (l->count)
            memcpy(more, l->nodes, l->count * sizeof *more);
        heap_give_back(l->nodes, l->room * sizeof *more);
        l->nodes = more;
        l->room = room;
    }
    l->nodes[l->count++] = n;
}

// The rows of a table come in the order in which it shows them.
static void add_rows(struct list *l, const struct node *top) {
    static const word order[] = { W_thead, W_tbody, W_tfoot };
    for (int i = 0; i < 3; i++)
        for (struct node *n = top->first; n; n = n->after) {
            if (node_is(n, W_tr) && i == 1)
                add_node(l, n);
            for (struct node *row = node_is(n, order[i]) ? n->first : NULL; row; row = row->after)
                if (node_is(row, W_tr))
                    add_node(l, row);
        }
}

static void fill(struct list *l) {
    if (l->kind == LIST_FIXED || l->kind == LIST_WORDS || (l->version == page_version && l->version && l->kind != LIST_CHOSEN))
        return;
    struct node *owner = node_of(l->owner), *top = l->kind == LIST_FIELDS ? node_root(owner) : owner;
    const int only_children = l->kind == LIST_NODES || l->kind == LIST_PARTS || l->kind == LIST_BODIES || l->kind == LIST_CELLS;
    l->count = 0;
    l->version = page_version;
    if (l->kind == LIST_ROWS)
        add_rows(l, owner);
    for (struct node *n = l->kind == LIST_ROWS ? NULL : node_first(top); n; n = only_children ? n->after : node_next_seen(n, top))
        if (belongs(l, n, owner))
            add_node(l, n);
}

static JSValue make_list(JSContext *ctx, int kind, JSValueConst owner) {
    const JSValue value = JS_NewObjectProtoClass(ctx, protos[kind], list_class);
    if (JS_IsException(value))
        return value;
    struct list *l = heap_take(sizeof *l);
    l->kind = kind;
    l->owner = JS_DupValue(ctx, owner);
    JS_SetOpaque(value, l);
    return value;
}

static void end_list(JSRuntime *rt, JSValue value) {
    struct list *l = JS_GetOpaque(value, list_class);
    if (!l)
        return;
    JS_FreeValueRT(rt, l->owner);
    for (int i = 0; l->objects && i < l->count; i++)
        JS_FreeValueRT(rt, l->objects[i]);
    js_free_rt(rt, l->objects);
    heap_give_back(l->nodes, l->room * sizeof *l->nodes);
    heap_give_back(l->names, l->name_count * sizeof *l->names);
    heap_give_back(l, sizeof *l);
}

static void mark_list(JSRuntime *rt, JSValueConst value, JS_MarkFunc *mark) {
    const struct list *l = JS_GetOpaque(value, list_class);
    if (!l)
        return;
    JS_MarkValue(rt, l->owner, mark);
    for (int i = 0; l->objects && i < l->count; i++)
        JS_MarkValue(rt, l->objects[i], mark);
}

JSValue list_fixed(JSContext *ctx, struct node **nodes, size_t count) {
    const JSValue value = make_list(ctx, LIST_FIXED, JS_UNDEFINED);
    struct list *l = JS_GetOpaque(value, list_class);
    if (!l || !(l->objects = js_mallocz(ctx, (count + 1) * sizeof *l->objects)))
        return value;
    for (size_t i = 0; i < count; i++) {
        l->objects[i] = object_of(ctx, nodes[i]);
        add_node(l, nodes[i]);
    }
    return value;
}

// The same list each time someone asks, so it isn't filled again and again.
static JSValue kept_list(JSContext *ctx, JSValueConst this, int kind, word name) {
    static const word names[] = { W_form, W_img, W_script, W_embed, W_class, W_rel, W_sandbox };
    int which = kind;
    for (size_t i = 0; name && i < sizeof names / sizeof *names; i++)
        which = names[i] == name ? LIST_KINDS + (int)i : which;
    if (!node_this(ctx, this))
        return JS_EXCEPTION;
    const JSValue known = engine_remembered(ctx, this, which), value = JS_IsUndefined(known) ? make_list(ctx, kind, this) : known;
    if (!JS_IsUndefined(known) || JS_IsException(value))
        return value;
    if (name) {
        struct list *l = JS_GetOpaque(value, list_class);
        l->names = heap_take(sizeof *l->names);
        l->names[l->name_count++] = name;
    }
    engine_remember(ctx, this, which, value);
    return value;
}

static JSValue get_list(JSContext *ctx, JSValueConst this, int kind) { return kept_list(ctx, this, kind, W_NONE); }
static JSValue get_tag_list(JSContext *ctx, JSValueConst this, int name) { return kept_list(ctx, this, LIST_TAGS, name); }

static JSValue find_list(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int kind) {  // getElementsByTagName() and so on
    (void)argc;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    const JSValue value = text && node_this(ctx, this) ? make_list(ctx, kind, this) : JS_EXCEPTION;
    struct list *l = JS_IsException(value) ? NULL : JS_GetOpaque(value, list_class);
    if (l && kind != LIST_CLASSES && !(length == 1 && *text == '*')) {
        l->names = heap_take(2 * sizeof *l->names);
        l->names[l->name_count++] = kind == LIST_TAGS ? word_small(text, length) : word_of(text, length);
        l->names[l->name_count++] = word_of(text, length);
    }
    int count = 0;
    for (size_t i = 0; l && kind == LIST_CLASSES && i < length; i++)
        count += !is_blank(text[i]) && (!i || is_blank(text[i - 1]));
    if (count)
        l->names = heap_take(count * sizeof *l->names);
    for (size_t i = 0; l && l->name_count < count; i++) {
        const size_t start = i;
        while (i < length && !is_blank(text[i]))
            i++;
        if (i > start)
            l->names[l->name_count++] = word_of(text + start, i - start);
    }
    JS_FreeCString(ctx, text);
    return value;
}

static JSValue find_spaced(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // getElementsByTagNameNS()
    (void)argc;
    size_t length, space_length = 0;
    const char *space = JS_IsNull(argv[0]) ? NULL : JS_ToCStringLen(ctx, &space_length, argv[0]), *name = JS_ToCStringLen(ctx, &length, argv[1]);
    const JSValue value = name && node_this(ctx, this) ? make_list(ctx, LIST_SPACED, this) : JS_EXCEPTION;
    struct list *l = JS_IsException(value) ? NULL : JS_GetOpaque(value, list_class);
    if (l) {
        const int is_all = length == 1 && *name == '*';
        l->names = heap_take((l->name_count = 4) * sizeof *l->names);
        l->names[0] = is_all ? W_NONE : word_small(name, length);
        l->names[1] = is_all ? W_NONE : word_of(name, length);
        l->names[2] = space_length ? word_of(space, space_length) : W_NONE;
        l->names[3] = space_length == 1 && *space == '*';
    }
    JS_FreeCString(ctx, space);
    JS_FreeCString(ctx, name);
    return value;
}

JSValue list_named(JSContext *ctx, struct node *top, word name, int in_window) {
    const JSValue owner = object_of(ctx, top), value = make_list(ctx, LIST_NAMED, owner);
    struct list *l = JS_IsException(value) ? NULL : JS_GetOpaque(value, list_class);
    if (l) {
        l->names = heap_take((l->name_count = 2) * sizeof *l->names);
        l->names[0] = name;
        l->names[1] = in_window;
    }
    JS_FreeValue(ctx, owner);
    return value;
}

// Words in an attribute: classList and the like.
static int words_in(const struct node *n, word attribute, word *words, int room) {
    const char *value = node_value(n, attribute);
    int count = 0;
    for (const char *at = value; at && *at; at += strcspn(at, " \n\t\r\f")) {
        at += strspn(at, " \n\t\r\f");
        const size_t length = strcspn(at, " \n\t\r\f");
        const word w = length ? word_of(at, length) : W_NONE;
        int is_there = !w || count == room;
        for (int i = 0; i < count && !is_there; i++)
            is_there = words[i] == w;
        if (!is_there)
            words[count++] = w;
    }
    return count;
}

#define MOST_WORDS 500           // shortcut: an attribute with more of them loses the rest when a script changes it
struct words { struct node *node; word attribute; word items[MOST_WORDS]; int count; };

static int get_words(JSContext *ctx, JSValueConst this, struct words *w) {
    const struct list *l = list_of(ctx, this);
    w->node = l ? node_of(l->owner) : NULL;
    if (!w->node)
        return 0;
    w->attribute = l->names[0];
    w->count = words_in(w->node, w->attribute, w->items, MOST_WORDS);
    return 1;
}

static void set_words(const struct words *w) {
    chars text = { 0 };
    for (int i = 0; i < w->count; i++) {
        if (i)
            ADD(&text) = ' ';
        for (const char *c = word_text(w->items[i]); *c; c++)
            ADD(&text) = *c;
    }
    change_attribute(w->node, w->attribute, text.items ? text.items : "", text.count);
    free(text.items);
}

static word read_word_argument(JSContext *ctx, JSValueConst value) {  // W_NONE and an exception if it isn't one word
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, value);
    const int has_blank = text && text[strcspn(text, " \n\t\r\f")];
    const word w = text && !has_blank ? word_of(text, length) : W_NONE;
    if (text && !length)
        script_error(ctx, "SyntaxError", "The token provided must not be empty.");
    else if (has_blank)
        script_error(ctx, "InvalidCharacterError", "The token provided contains HTML space characters, which are not valid in tokens.");
    JS_FreeCString(ctx, text);
    return w;
}

static int is_empty_text(JSContext *ctx, JSValueConst value) {  // and an exception, before anything else is checked
    size_t length = 1;
    JS_FreeCString(ctx, JS_ToCStringLen(ctx, &length, value));
    if (!length)
        script_error(ctx, "SyntaxError", "The token provided must not be empty.");
    return !length;
}

static int place_of_word(const struct words *w, word name) {
    for (int i = 0; i < w->count; i++)
        if (w->items[i] == name)
            return i;
    return -1;
}

static int put_word(struct words *w, word name, int is_wanted) {  // whether that changed something
    const int at = place_of_word(w, name);
    if ((at >= 0) == is_wanted || (is_wanted && w->count == MOST_WORDS))
        return 0;
    if (is_wanted)
        w->items[w->count++] = name;
    else
        memmove(&w->items[at], &w->items[at + 1], (--w->count - at) * sizeof *w->items);
    return 1;
}

static JSValue add_words(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int is_wanted) {
    struct words w;
    if (!get_words(ctx, this, &w))
        return JS_EXCEPTION;
    for (int i = 0; i < argc; i++) {
        const word name = read_word_argument(ctx, argv[i]);
        if (!name)
            return JS_EXCEPTION;
        put_word(&w, name, is_wanted);
    }
    if (w.count || node_has(w.node, w.attribute))  // those who watch the page hear about it even if it's the same as before
        set_words(&w);
    return JS_UNDEFINED;
}

static JSValue toggle_word(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    struct words w;
    const word name = get_words(ctx, this, &w) ? read_word_argument(ctx, argv[0]) : W_NONE;
    if (!name)
        return JS_EXCEPTION;
    const int is_wanted = argc > 1 && !JS_IsUndefined(argv[1]) ? JS_ToBool(ctx, argv[1]) : place_of_word(&w, name) < 0;
    if (put_word(&w, name, is_wanted))
        set_words(&w);
    return JS_NewBool(ctx, is_wanted);
}

static JSValue has_word(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc;
    struct words w;
    size_t length;
    const char *text = get_words(ctx, this, &w) ? JS_ToCStringLen(ctx, &length, argv[0]) : NULL;
    if (!text)
        return JS_EXCEPTION;
    const word name = word_known(text, length);
    JS_FreeCString(ctx, text);
    return JS_NewBool(ctx, name && place_of_word(&w, name) >= 0);
}

static JSValue replace_word(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc;
    struct words w;
    const int is_empty = !get_words(ctx, this, &w) || is_empty_text(ctx, argv[0]) || is_empty_text(ctx, argv[1]);
    const word old = is_empty ? W_NONE : read_word_argument(ctx, argv[0]), new = old ? read_word_argument(ctx, argv[1]) : W_NONE;
    if (!new)
        return JS_EXCEPTION;
    const int at = place_of_word(&w, old), other = place_of_word(&w, new);
    if (at < 0)
        return JS_FALSE;
    w.items[other >= 0 && other < at ? other : at] = new;  // the first of the two places
    if (other >= 0 && other != at) {
        const int last = other > at ? other : at;
        memmove(&w.items[last], &w.items[last + 1], (--w.count - last) * sizeof *w.items);
    }
    set_words(&w);
    return JS_TRUE;
}

static JSValue get_word_text(JSContext *ctx, JSValueConst this) {
    const struct list *l = list_of(ctx, this);
    const char *value = l ? node_value(node_of(l->owner), l->names[0]) : NULL;
    return l ? JS_NewString(ctx, value ? value : "") : JS_EXCEPTION;
}

static JSValue set_word_text(JSContext *ctx, JSValueConst this, JSValueConst value) {
    const struct list *l = list_of(ctx, this);
    size_t length;
    const char *text = l ? JS_ToCStringLen(ctx, &length, value) : NULL;
    if (!text)
        return JS_EXCEPTION;
    change_attribute(node_of(l->owner), l->names[0], text, length);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

static JSValue get_word_list(JSContext *ctx, JSValueConst this, int attribute) { return kept_list(ctx, this, LIST_WORDS, attribute); }

static JSValue set_word_list(JSContext *ctx, JSValueConst this, JSValueConst text, int attribute) {
    const JSValue list = get_word_list(ctx, this, attribute);
    if (JS_IsException(list))
        return list;
    const JSValue result = set_word_text(ctx, list, text);
    JS_FreeValue(ctx, list);
    return result;
}

// What all of them have.
static JSValue item_at(JSContext *ctx, struct list *l, int64_t at) {  // undefined if there's none
    fill(l);
    if (l->kind == LIST_WORDS) {
        word words[MOST_WORDS];
        const int count = words_in(node_of(l->owner), l->names[0], words, MOST_WORDS);
        return at >= 0 && at < count ? JS_NewString(ctx, word_text(words[at])) : JS_UNDEFINED;
    }
    return at >= 0 && at < l->count ? object_of(ctx, l->nodes[at]) : JS_UNDEFINED;
}

static JSValue get_length(JSContext *ctx, JSValueConst this) {
    struct list *l = list_of(ctx, this);
    word words[MOST_WORDS];
    if (!l)
        return JS_EXCEPTION;
    fill(l);
    return JS_NewInt32(ctx, l->kind == LIST_WORDS ? words_in(node_of(l->owner), l->names[0], words, MOST_WORDS) : l->count);
}

static JSValue get_item(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    struct list *l = list_of(ctx, this);
    int64_t at = 0;
    if (!l || (argc && JS_ToInt64(ctx, &at, argv[0])))
        return JS_EXCEPTION;
    const JSValue item = item_at(ctx, l, at);
    return JS_IsUndefined(item) ? JS_NULL : item;
}

static struct node *named_item(struct list *l, word name) {
    fill(l);
    for (int i = 0; name && i < l->count; i++)
        if (has_name(l->nodes[i], name))
            return l->nodes[i];
    return NULL;
}

// Fields with the same name are mostly round ones that belong together, so a form gives you all of them.
static JSValue fields_named(JSContext *ctx, struct list *l, word name) {
    LIST(struct node *) found = { 0 };
    fill(l);
    for (int i = 0; name && i < l->count; i++)
        if (has_name(l->nodes[i], name))
            ADD(&found) = l->nodes[i];
    const JSValue value = !found.count ? JS_UNDEFINED : found.count == 1 ? object_of(ctx, found.items[0]) : list_fixed(ctx, found.items, found.count);
    if (found.count > 1)
        JS_SetPrototype(ctx, value, protos[LIST_RADIOS]);
    free(found.items);
    return value;
}

static JSValue get_named_item(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc;
    struct list *l = list_of(ctx, this);
    size_t length;
    const char *name = l ? JS_ToCStringLen(ctx, &length, argv[0]) : NULL;
    if (!name)
        return JS_EXCEPTION;
    const word wanted = word_known(name, length);
    JS_FreeCString(ctx, name);
    const JSValue all = l->kind == LIST_FIELDS ? fields_named(ctx, l, wanted) : object_of(ctx, named_item(l, wanted));
    return JS_IsUndefined(all) ? JS_NULL : all;
}

int list_fields(JSContext *ctx, JSValueConst owner) {
    const JSValue list = get_list(ctx, owner, node_is(node_of(owner), W_select) ? LIST_OPTIONS : LIST_FIELDS), length = get_length(ctx, list);
    JS_FreeValue(ctx, list);
    return JS_VALUE_GET_INT(length);
}

JSValue list_field(JSContext *ctx, JSValueConst owner, JSAtom name) {
    const JSValue list = get_list(ctx, owner, node_is(node_of(owner), W_select) ? LIST_OPTIONS : LIST_FIELDS);
    struct list *l = JS_IsException(list) ? NULL : JS_GetOpaque(list, list_class);
    const int index = engine_index(name);
    const JSValue value = !l ? JS_UNDEFINED : index >= 0 ? item_at(ctx, l, index) : l->kind == LIST_FIELDS ? fields_named(ctx, l, engine_word(ctx, name)) : JS_UNDEFINED;
    JS_FreeValue(ctx, list);
    return value;
}

// Lets scripts write list[2], or list.login for the part with that name.
static int find_in_list(JSContext *ctx, JSPropertyDescriptor *to, JSValueConst object, JSAtom name) {
    struct list *l = JS_GetOpaque(object, list_class);
    const int index = engine_index(name);
    if (index >= 0)
        return engine_found(ctx, to, item_at(ctx, l, index));
    if (l->kind == LIST_NODES || l->kind == LIST_NAMES || l->kind == LIST_FIXED || l->kind == LIST_WORDS || engine_inherits(ctx, object, name))
        return 0;
    if (l->kind == LIST_FIELDS)
        return engine_found(ctx, to, fields_named(ctx, l, engine_word(ctx, name)));
    struct node *n = named_item(l, engine_word(ctx, name));
    return n ? engine_found(ctx, to, object_of(ctx, n)) : 0;
}

static int list_names(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, JSValueConst object) {
    const JSValue length = get_length(ctx, object);
    return engine_numbers(ctx, names, count, JS_VALUE_GET_INT(length));
}

// select.options[3] = new Option("Three") and select.options.length = 0 change the page.
static JSValue set_length(JSContext *ctx, JSValueConst this, JSValueConst value) {
    struct list *l = list_of(ctx, this);
    int32_t wanted;
    if (!l || JS_ToInt32(ctx, &wanted, value))
        return JS_EXCEPTION;
    fill(l);
    while (l->kind == LIST_OPTIONS && l->count > (wanted > 0 ? wanted : 0)) {
        change_take_out(l->nodes[l->count - 1]);
        fill(l);
    }
    for (int i = l->count; l->kind == LIST_OPTIONS && i < wanted && wanted <= 100000; i++) {
        struct node *option = node_make(ELEMENT);
        option->name = W_option;
        change_put(node_of(l->owner), NULL, option);
    }
    return JS_UNDEFINED;
}

static int set_in_list(JSContext *ctx, JSValueConst object, JSAtom name, JSValueConst value, JSValueConst receiver, int flags) {
    struct list *l = JS_GetOpaque(object, list_class);
    const int index = engine_index(name);
    if (index < 0)
        return engine_set(ctx, object, name, value, receiver, flags);
    if (l->kind != LIST_OPTIONS)
        return 1;
    fill(l);
    if (index > l->count && node_of(value)) {
        JS_FreeValue(ctx, set_length(ctx, object, JS_MKVAL(JS_TAG_INT, index)));
        fill(l);
    }
    struct node *old = index < l->count ? l->nodes[index] : NULL, *new = node_of(value);
    change_wait(old && new && old != new);
    if (new)
        change_put(old ? old->parent : node_of(l->owner), old, new);
    change_wait(-(old && new && old != new));
    if (old && old != new)
        change_take_out(old);
    return 1;
}

// dataset.userName is the attribute data-user-name.
static word data_name(JSContext *ctx, JSAtom atom) {
    const char *name = engine_name(ctx, atom);
    chars text = { 0 };
    for (const char *c = "data-"; name && *c; c++)
        ADD(&text) = *c;
    for (const char *c = name; c && *c; c++) {
        if (*c >= 'A' && *c <= 'Z')
            ADD(&text) = '-';
        ADD(&text) = small(*c);
    }
    const word w = name ? word_of(text.items, text.count) : W_NONE;
    free(text.items);
    JS_FreeCString(ctx, name);
    return w;
}

static struct node *data_owner(JSValueConst object) { return JS_GetOpaque(object, data_class) ? node_of(JS_MKPTR(JS_TAG_OBJECT, JS_GetOpaque(object, data_class))) : NULL; }

static int find_data(JSContext *ctx, JSPropertyDescriptor *to, JSValueConst object, JSAtom name) {
    const word w = data_name(ctx, name);
    const char *value = w ? node_value(data_owner(object), w) : NULL;
    return value ? engine_found(ctx, to, JS_NewString(ctx, value)) : 0;
}

static int set_data(JSContext *ctx, JSValueConst object, JSAtom name, JSValueConst value, JSValueConst receiver, int flags) {
    (void)receiver, (void)flags;
    size_t length;
    const word w = data_name(ctx, name);
    const char *text = w ? JS_ToCStringLen(ctx, &length, value) : NULL;
    if (!text)
        return -1;
    change_attribute(data_owner(object), w, text, length);
    JS_FreeCString(ctx, text);
    return 1;
}

static int delete_data(JSContext *ctx, JSValueConst object, JSAtom name) {
    const word w = data_name(ctx, name);
    if (w)
        change_attribute(data_owner(object), w, NULL, 0);
    return 1;
}

static int data_names(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, JSValueConst object) {
    const struct node *n = data_owner(object);
    JSPropertyEnum *all = *names = js_mallocz(ctx, (n->attribute_count + 1) * sizeof *all);
    *count = 0;
    for (int i = 0; all && i < n->attribute_count; i++) {
        const char *text = word_text(n->attributes[i].name);
        if (strncmp(text, "data-", 5))
            continue;
        chars name = { 0 };
        for (const char *c = text + 5; *c; c++)
            ADD(&name) = *c == '-' && c[1] >= 'a' && c[1] <= 'z' ? *++c - 32 : *c;
        all[(*count)++] = (JSPropertyEnum){ 1, JS_NewAtomLen(ctx, name.items ? name.items : "", name.count) };
        free(name.items);
    }
    return all ? 0 : -1;
}

static JSValue get_data(JSContext *ctx, JSValueConst this) {
    if (!node_this(ctx, this))
        return JS_EXCEPTION;
    const JSValue known = engine_remembered(ctx, this, LIST_DATA);
    if (!JS_IsUndefined(known))
        return known;
    const JSValue value = JS_NewObjectProtoClass(ctx, protos[LIST_DATA], data_class);
    if (JS_IsException(value))
        return value;
    JS_SetOpaque(value, JS_VALUE_GET_PTR(JS_DupValue(ctx, this)));
    engine_remember(ctx, this, LIST_DATA, value);
    return value;
}

static void end_data(JSRuntime *rt, JSValue value) {
    if (JS_GetOpaque(value, data_class))
        JS_FreeValueRT(rt, JS_MKPTR(JS_TAG_OBJECT, JS_GetOpaque(value, data_class)));
}

static void mark_data(JSRuntime *rt, JSValueConst value, JS_MarkFunc *mark) {
    if (JS_GetOpaque(value, data_class))
        JS_MarkValue(rt, JS_MKPTR(JS_TAG_OBJECT, JS_GetOpaque(value, data_class)), mark);
}

static JSValue set_protos(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // one for each kind of list
    (void)this;
    for (int i = 0; i < argc && i < LIST_KINDS; i++)
        protos[i] = JS_DupValue(ctx, argv[i]);
    return JS_UNDEFINED;
}

void lists_start(JSContext *ctx) {
    static JSClassExoticMethods for_lists = { .get_own_property = find_in_list, .get_own_property_names = list_names, .set_property = set_in_list },
                                for_data = { .get_own_property = find_data, .get_own_property_names = data_names, .set_property = set_data, .delete_property = delete_data };
    static const JSClassDef lists = { "NodeList", .finalizer = end_list, .gc_mark = mark_list, .exotic = &for_lists },
                            data = { "DOMStringMap", .finalizer = end_data, .gc_mark = mark_data, .exotic = &for_data };
    JSRuntime *rt = JS_GetRuntime(ctx);
    JS_NewClassID(&list_class);
    JS_NewClassID(&data_class);
    JS_NewClass(rt, list_class, &lists);
    JS_NewClass(rt, data_class, &data);
}

const struct functions live_functions[] = {
    FUNCTIONS("NodeList HTMLCollection", JS_CGETSET_DEF("length", get_length, set_length), JS_CFUNC_DEF("item", 1, get_item)),
    FUNCTIONS("HTMLCollection", JS_CFUNC_DEF("namedItem", 1, get_named_item)),
    FUNCTIONS("DOMTokenList", JS_CGETSET_DEF("length", get_length, NULL), JS_CFUNC_DEF("item", 1, get_item), JS_CFUNC_MAGIC_DEF("add", 0, add_words, 1),
              JS_CFUNC_MAGIC_DEF("remove", 0, add_words, 0), JS_CFUNC_DEF("toggle", 1, toggle_word), JS_CFUNC_DEF("contains", 1, has_word),
              JS_CFUNC_DEF("replace", 2, replace_word), JS_CGETSET_DEF("value", get_word_text, set_word_text)),
    FUNCTIONS("Node", JS_CGETSET_MAGIC_DEF("childNodes", get_list, NULL, LIST_NODES)),
    FUNCTIONS("Element Document DocumentFragment", JS_CGETSET_MAGIC_DEF("children", get_list, NULL, LIST_PARTS)),
    FUNCTIONS("Element Document", JS_CFUNC_DEF("getElementsByTagNameNS", 2, find_spaced), JS_CFUNC_MAGIC_DEF("getElementsByTagName", 1, find_list, LIST_TAGS),
              JS_CFUNC_MAGIC_DEF("getElementsByClassName", 1, find_list, LIST_CLASSES)),
    FUNCTIONS("Element", JS_CGETSET_MAGIC_DEF("classList", get_word_list, set_word_list, W_class), JS_CGETSET_MAGIC_DEF("part", get_word_list, set_word_list, W_part)),
    FUNCTIONS("HTMLElement SVGElement MathMLElement", JS_CGETSET_DEF("dataset", get_data, NULL)),
    FUNCTIONS("HTMLAnchorElement HTMLAreaElement HTMLFormElement HTMLLinkElement", JS_CGETSET_MAGIC_DEF("relList", get_word_list, set_word_list, W_rel)),
    FUNCTIONS("HTMLOutputElement", JS_CGETSET_MAGIC_DEF("htmlFor", get_word_list, set_word_list, W_for)),
    FUNCTIONS("HTMLIFrameElement", JS_CGETSET_MAGIC_DEF("sandbox", get_word_list, set_word_list, W_sandbox)),
    FUNCTIONS("Document", JS_CFUNC_MAGIC_DEF("getElementsByName", 1, find_list, LIST_NAMES), JS_CGETSET_MAGIC_DEF("links", get_list, NULL, LIST_LINKS),
              JS_CGETSET_MAGIC_DEF("forms", get_tag_list, NULL, W_form), JS_CGETSET_MAGIC_DEF("images", get_tag_list, NULL, W_img),
              JS_CGETSET_MAGIC_DEF("scripts", get_tag_list, NULL, W_script), JS_CGETSET_MAGIC_DEF("embeds", get_tag_list, NULL, W_embed)),
    FUNCTIONS("HTMLFormElement", JS_CGETSET_MAGIC_DEF("elements", get_list, NULL, LIST_FIELDS)),
    FUNCTIONS("HTMLFieldSetElement", JS_CGETSET_MAGIC_DEF("elements", get_list, NULL, LIST_FIELDS)),
    FUNCTIONS("HTMLSelectElement", JS_CGETSET_MAGIC_DEF("options", get_list, NULL, LIST_OPTIONS),
              JS_CGETSET_MAGIC_DEF("selectedOptions", get_list, NULL, LIST_CHOSEN)),
    FUNCTIONS("HTMLTableElement HTMLTableSectionElement", JS_CGETSET_MAGIC_DEF("rows", get_list, NULL, LIST_ROWS)),
    FUNCTIONS("HTMLTableElement", JS_CGETSET_MAGIC_DEF("tBodies", get_list, NULL, LIST_BODIES)),
    FUNCTIONS("HTMLTableRowElement", JS_CGETSET_MAGIC_DEF("cells", get_list, NULL, LIST_CELLS)),
    FUNCTIONS("native", JS_CFUNC_DEF("lists", LIST_KINDS, set_protos)),
    { 0 }
};
