// What scripts see of a page: an object for each part that they have looked at. The object of a part and the one of the part
// around it hold on to each other. So everything on the page stays, because the document does. And a tree that was taken out stays
// until no script has any part of it any more. QuickJS finds out when that is.
#include "script.h"

static JSClassID node_class, named_class;
static JSValue protos[OTHER + 1][WORD_COUNT], usual_protos[OTHER + 1], kind_protos[FRAGMENT + 1], custom_proto, shadow_proto;
static LIST(JSValue) leaving;    // objects of parts that were just taken out

static JSValue value_of(void *object) { return JS_MKPTR(JS_TAG_OBJECT, object); }

static JSValue proto_of(const struct node *n) {
    if (n->state & IS_SHADOW)
        return shadow_proto;
    if (n->kind != ELEMENT)
        return kind_protos[n->kind];
    if (n->name < WORD_COUNT && JS_IsObject(protos[n->space][n->name]))
        return protos[n->space][n->name];
    return n->space == HTML && strchr(word_text(n->name), '-') ? custom_proto : usual_protos[n->space];
}

static void make_object(JSContext *ctx, struct node *n) {
    const int has_names = n->kind == DOCUMENT || node_is(n, W_form) || node_is(n, W_select);
    const JSValue value = JS_NewObjectProtoClass(ctx, proto_of(n), has_names ? named_class : node_class);
    if (JS_IsException(value))
        page_failed("This page is too big for RYGAN.");
    JS_SetOpaque(value, n);
    n->object = JS_VALUE_GET_PTR(value);
}

JSValue object_of(JSContext *ctx, struct node *node) {
    if (!node)
        return JS_NULL;
    if (node->object)
        return JS_DupValue(ctx, value_of(node->object));
    make_object(ctx, node);
    for (struct node *n = node, *p; (p = n->parent); n = p) {  // everything around it needs one, too
        const int is_new = !p->object;
        if (is_new)
            make_object(ctx, p);
        else
            JS_DupValue(ctx, value_of(p->object));
        JS_DupValue(ctx, value_of(n->object));
        if (!is_new)
            break;
    }
    return value_of(node->object);
}

void object_joins(struct node *n) {
    object_of(scripts, n->parent);
    JS_DupValue(scripts, value_of(n->object));
}

void object_left(struct node *n, struct node *parent) {
    ADD(&leaving) = value_of(n->object);
    JS_FreeValue(scripts, value_of(parent->object));
}

void objects_rest(void) {
    while (leaving.count)
        JS_FreeValue(scripts, leaving.items[--leaving.count]);
}

struct node *node_of(JSValueConst value) {
    const JSClassID class = JS_IsObject(value) ? JS_GetClassID(value) : JS_INVALID_CLASS_ID;
    return class != JS_INVALID_CLASS_ID && (class == node_class || class == named_class) ? JS_GetOpaque(value, class) : NULL;
}

struct node *node_this(JSContext *ctx, JSValueConst value) {
    struct node *n = node_of(value);
    if (!n)
        JS_ThrowTypeError(ctx, "Illegal invocation");
    return n;
}

static void mark_node(JSRuntime *rt, JSValueConst value, JS_MarkFunc *mark) {
    const struct node *n = node_of(value);
    if (n && n->parent && n->parent->object)
        JS_MarkValue(rt, value_of(n->parent->object), mark);
    for (const struct node *c = n ? n->first : NULL; c; c = c->after)
        if (c->object)
            JS_MarkValue(rt, value_of(c->object), mark);
}

static void end_node(JSRuntime *rt, JSValue value) {
    struct node *n = node_of(value);
    if (!n)
        return;
    n->object = NULL;
    if (n->parent && n->parent->object)
        JS_FreeValueRT(rt, value_of(n->parent->object));
    for (struct node *c = n->first; c; c = c->after)
        if (c->object)
            JS_FreeValueRT(rt, value_of(c->object));
    if (!n->parent)
        node_drop(n);
}

JSValue new_text(JSContext *ctx, const char *text, size_t length) { return JS_NewStringLen(ctx, text, length); }

#define THIS struct node *n = node_this(ctx, this); if (!n) return JS_EXCEPTION

// Going from one part to the next.
enum { PARENT, PARENT_ELEMENT, FIRST, LAST, BEFORE, AFTER, FIRST_ELEMENT, LAST_ELEMENT, BEFORE_ELEMENT, AFTER_ELEMENT, OWNER, CONTENT };

static struct node *seen_before(const struct node *n) {
    struct node *before = n ? n->before : NULL;
    return before && before->kind != FRAGMENT && !(before->state & IS_COPY) ? before : NULL;
}

static struct node *seen_last(const struct node *n) {
    struct node *last = n->last;
    return last && last->kind != FRAGMENT && !(last->state & IS_COPY) ? last : NULL;
}

static struct node *element_from(struct node *n, int back) {
    while (n && n->kind != ELEMENT)
        n = back ? seen_before(n) : n->after;
    return n;
}

static struct node *seen_parent(const struct node *n) { return n->kind == FRAGMENT ? NULL : n->parent; }

static JSValue get_relative(JSContext *ctx, JSValueConst this, int which) {
    THIS;
    struct node *to = NULL;
    switch (which) {
    case PARENT: case PARENT_ELEMENT:
        to = seen_parent(n);
        to = to && which == PARENT_ELEMENT && to->kind != ELEMENT ? NULL : to;
        break;
    case FIRST: case FIRST_ELEMENT:
        to = which == FIRST ? node_first(n) : element_from(node_first(n), 0);
        break;
    case LAST: case LAST_ELEMENT:
        to = which == LAST ? seen_last(n) : element_from(seen_last(n), 1);
        break;
    case BEFORE: case BEFORE_ELEMENT:
        to = which == BEFORE ? seen_before(n) : element_from(seen_before(n), 1);
        break;
    case AFTER: case AFTER_ELEMENT:
        to = n->kind == FRAGMENT ? NULL : which == AFTER ? n->after : element_from(n->after, 0);
        break;
    case OWNER:
        for (to = n->kind == DOCUMENT ? NULL : n; to && to->parent;)
            to = to->parent;
        if (to && to->kind != DOCUMENT) {
            const JSValue made_by = to->object ? engine_remembered(ctx, value_of(to->object), LIST_KINDS + OWNER) : JS_UNDEFINED;
            if (!JS_IsUndefined(made_by))
                return made_by;
            to = now.page.root;
        }
        break;
    case CONTENT:
        to = n->first && n->first->kind == FRAGMENT ? n->first : NULL;
    }
    return object_of(ctx, to);
}

static JSValue get_kind(JSContext *ctx, JSValueConst this) {
    static const uint8_t numbers[] = { [DOCUMENT] = 9, [ELEMENT] = 1, [TEXT] = 3, [REMARK] = 8, [DOCTYPE] = 10, [FRAGMENT] = 11 };
    THIS;
    return JS_NewInt32(ctx, numbers[n->kind]);
}

static JSValue get_name(JSContext *ctx, JSValueConst this, int is_local) {
    static const char *const names[] = { [DOCUMENT] = "#document", [TEXT] = "#text", [REMARK] = "#comment", [FRAGMENT] = "#document-fragment" };
    THIS;
    if (n->kind != ELEMENT)
        return n->kind == DOCTYPE ? JS_NewString(ctx, word_text(n->name)) : JS_NewString(ctx, names[n->kind]);
    const char *name = node_proper_name(n, n->name), *colon = strchr(name, ':');
    if (n->space != HTML || is_local)
        return JS_NewString(ctx, is_local && colon ? colon + 1 : name);
    char big[100];
    size_t length = 0;
    for (; name[length] && length < sizeof big; length++)
        big[length] = name[length] >= 'a' && name[length] <= 'z' ? name[length] - 32 : name[length];
    return JS_NewStringLen(ctx, big, length);
}

const char *space_of(const struct node *n) {
    static const char *const names[] = { [HTML] = "http://www.w3.org/1999/xhtml", [SVG] = "http://www.w3.org/2000/svg",
                                         [MATH] = "http://www.w3.org/1998/Math/MathML" };
    return n->kind != ELEMENT ? NULL : n->space == OTHER ? node_value(n, W_SPACE) : names[n->space];
}

static JSValue get_space(JSContext *ctx, JSValueConst this) {
    THIS;
    const char *name = space_of(n);
    return name ? JS_NewString(ctx, name) : JS_NULL;
}

static JSValue is_connected(JSContext *ctx, JSValueConst this) {
    THIS;
    return JS_NewBool(ctx, node_top(n) == now.page.root);
}

static JSValue has_children(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc, (void)argv;
    THIS;
    return JS_NewBool(ctx, node_first(n) != NULL);
}

static JSValue contains(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc;
    THIS;
    const struct node *other = node_of(argv[0]);
    return JS_NewBool(ctx, other && node_root(n) == node_root(other) && node_contains(n, other));
}

static JSValue compare(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    enum { APART = 1, IN_FRONT = 2, BEHIND = 4, AROUND = 8, INSIDE = 16, NO_ORDER = 32 };
    (void)argc;
    THIS;
    const struct node *other = node_this(ctx, argv[0]);
    if (!other)
        return JS_EXCEPTION;
    if (n == other)
        return JS_NewInt32(ctx, 0);
    if (node_root(n) != node_root(other))
        return JS_NewInt32(ctx, APART | NO_ORDER | (n < other ? BEHIND : IN_FRONT));
    if (node_contains(other, n))
        return JS_NewInt32(ctx, AROUND | IN_FRONT);
    if (node_contains(n, other))
        return JS_NewInt32(ctx, INSIDE | BEHIND);
    // Up to the two that are next to each other, one of them around each part.
    int depth = 0;
    for (const struct node *a = n; a; a = a->parent)
        depth++;
    for (const struct node *a = other; a; a = a->parent)
        depth--;
    const struct node *a = n, *b = other;
    for (; depth > 0; depth--)
        a = a->parent;
    for (; depth < 0; depth++)
        b = b->parent;
    for (; a->parent != b->parent; a = a->parent, b = b->parent)
        ;
    while (a && a != b)
        a = a->after;
    return JS_NewInt32(ctx, a ? BEHIND : IN_FRONT);
}

// Texts.
static JSValue text_in(JSContext *ctx, const struct node *top) {
    chars text = { 0 };
    for (const struct node *n = top; (n = node_next_seen(n, top));)
        for (size_t i = 0; n->kind == TEXT && i < n->length; i++)
            ADD(&text) = n->text[i];
    const JSValue result = new_text(ctx, text.items ? text.items : "", text.count);
    free(text.items);
    return result;
}

static int is_text(const struct node *n) { return n->kind == TEXT || n->kind == REMARK; }

static JSValue get_text(JSContext *ctx, JSValueConst this, int only_own) {
    THIS;
    if (is_text(n))
        return new_text(ctx, n->text ? n->text : "", n->length);
    return only_own || n->kind == DOCUMENT || n->kind == DOCTYPE ? JS_NULL : text_in(ctx, n);
}

static JSValue set_text(JSContext *ctx, JSValueConst this, JSValueConst value, int only_own) {
    THIS;
    if ((!is_text(n) && only_own) || n->kind == DOCUMENT || n->kind == DOCTYPE)
        return JS_UNDEFINED;
    size_t length = 0;
    const char *text = JS_IsNull(value) ? NULL : JS_ToCStringLen(ctx, &length, value);
    if (!text && !JS_IsNull(value))
        return JS_EXCEPTION;
    if (is_text(n)) {
        change_text(n, text ? text : "", length);
    } else {
        struct node *new = length ? node_make(TEXT) : NULL;
        if (new)
            node_write(new, text, length);
        change_inside(n, new);
    }
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

static int elements_in(const struct node *parent, const struct node *without) {
    int count = 0;
    for (const struct node *n = parent->first; n; n = n->after)
        count += n->kind == ELEMENT && n != without;
    return count;
}

// Putting parts somewhere else. `old` is the one that goes for it, if there's one.
static int can_put(JSContext *ctx, const struct node *parent, const struct node *node, const struct node *before, const struct node *old) {
    const char *problem = NULL;
    if (is_text(parent) || parent->kind == DOCTYPE)
        problem = "This node type does not support this method.";
    else if (node_contains(node, parent))
        problem = "The new child element contains the parent.";
    if (!problem && before && before->parent != parent) {
        script_error(ctx, "NotFoundError", "The node before which the new node is to be inserted is not a child of this node.");
        return 0;
    }
    if (!problem && (node->kind == DOCUMENT || (parent->kind == DOCUMENT ? node->kind == TEXT : node->kind == DOCTYPE)))
        problem = "Nodes of this type may not be inserted here.";
    const int count = node->kind == FRAGMENT ? elements_in(node, NULL) : node->kind == ELEMENT;
    if (!problem && parent->kind == DOCUMENT && count && count + elements_in(parent, old) > 1)
        problem = "Only one element on document allowed.";
    if (problem)
        script_error(ctx, "HierarchyRequestError", problem);
    return !problem;
}

static struct node *node_argument(JSContext *ctx, int argc, JSValueConst *argv, int which) {
    struct node *n = argc > which ? node_of(argv[which]) : NULL;
    if (!n)
        JS_ThrowTypeError(ctx, "parameter %d is not of type 'Node'.", which + 1);
    return n;
}

static JSValue append_child(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    THIS;
    struct node *node = node_argument(ctx, argc, argv, 0);
    if (!node || !can_put(ctx, n, node, NULL, NULL))
        return JS_EXCEPTION;
    change_put(n, NULL, node);
    return JS_DupValue(ctx, argv[0]);
}

static JSValue insert_before(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    THIS;
    if (argc < 2)
        return JS_ThrowTypeError(ctx, "Failed to execute 'insertBefore' on 'Node': 2 arguments required, but only %d present.", argc);
    struct node *node = node_argument(ctx, argc, argv, 0), *before = node_of(argv[1]);
    if (!node || (!before && !JS_IsNull(argv[1]) && !JS_IsUndefined(argv[1]) && !node_argument(ctx, argc, argv, 1)))
        return JS_EXCEPTION;
    if (!can_put(ctx, n, node, before, NULL))
        return JS_EXCEPTION;
    change_put(n, before == node ? node->after : before, node);
    return JS_DupValue(ctx, argv[0]);
}

static JSValue remove_child(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    THIS;
    struct node *node = node_argument(ctx, argc, argv, 0);
    if (!node)
        return JS_EXCEPTION;
    if (node->parent != n || node->kind == FRAGMENT)
        return script_error(ctx, "NotFoundError", "The node to be removed is not a child of this node.");
    change_take_out(node);
    return JS_DupValue(ctx, argv[0]);
}

static JSValue replace_child(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    THIS;
    struct node *new = node_argument(ctx, argc, argv, 0), *old = new ? node_argument(ctx, argc, argv, 1) : NULL;
    if (!old || !can_put(ctx, n, new, old, old))
        return JS_EXCEPTION;
    if (new != old)
        change_place(old, new);
    return JS_DupValue(ctx, argv[1]);
}

// These take any number of parts and texts. More than one goes into a FRAGMENT first.
static struct node *part_or_text(JSContext *ctx, JSValueConst value) {
    struct node *n = node_of(value);
    if (n)
        return n;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, value);
    if (!text)
        return NULL;
    n = node_make(TEXT);
    node_write(n, text, length);
    JS_FreeCString(ctx, text);
    return n;
}

static struct node *gather(JSContext *ctx, const struct node *parent, const struct node *old, int argc, JSValueConst *argv) {
    struct node *all = argc == 1 ? part_or_text(ctx, argv[0]) : node_make(FRAGMENT);
    change_wait(1);
    for (int i = 0; argc != 1 && i < argc; i++) {
        struct node *n = part_or_text(ctx, argv[i]);
        if (!n || !can_put(ctx, parent, n, NULL, old)) {
            node_drop(all);
            change_wait(-1);
            return NULL;
        }
        change_put(all, NULL, n);
    }
    change_wait(-1);
    return all && can_put(ctx, parent, all, NULL, old) ? all : NULL;
}

enum { APPEND, PREPEND, REPLACE_ALL };
static JSValue put_inside(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int how) {
    THIS;
    struct node *all = gather(ctx, n, NULL, argc, argv);
    if (!all)
        return JS_EXCEPTION;
    if (how == REPLACE_ALL)
        change_inside(n, all);
    else
        change_put(n, how == PREPEND ? node_first(n) : NULL, all);
    return JS_UNDEFINED;
}

static int is_argument(const struct node *n, int argc, JSValueConst *argv) {
    for (int i = 0; i < argc; i++)
        if (node_of(argv[i]) == n)
            return 1;
    return 0;
}

enum { PUT_BEFORE, PUT_AFTER, REPLACE, REMOVE };
static JSValue put_beside(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int how) {
    THIS;
    struct node *parent = seen_parent(n), *before = how == PUT_BEFORE ? n : n->after;
    if (!parent)
        return JS_UNDEFINED;
    if (how == REMOVE) {
        change_take_out(n);
        return JS_UNDEFINED;
    }
    while (before && is_argument(before, argc, argv))  // that one won't be there any more
        before = before->after;
    struct node *all = gather(ctx, parent, how == REPLACE ? n : NULL, argc, argv);
    if (!all)
        return JS_EXCEPTION;
    change_wait(1);
    if (how == REPLACE && n->parent == parent && !is_argument(n, argc, argv))
        change_take_out(n);
    change_wait(-1);
    change_put(parent, before && before->parent == parent ? before : NULL, all);
    return JS_UNDEFINED;
}

static int is_in_template(const struct node *n) {
    while (n && !(n->kind == FRAGMENT && n->parent && !(n->state & IS_SHADOW)))
        n = n->parent;
    return n != NULL;
}

// Parts that another document made belong to it, even before they're in it.
static JSValue made_by(JSContext *ctx, JSValueConst document, JSValue made) {
    const struct node *n = node_of(document);
    if (n && n != now.page.root && !JS_IsException(made))
        engine_remember(ctx, made, LIST_KINDS + OWNER, document);
    return made;
}

static JSValue clone(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    THIS;
    if (n->state & IS_SHADOW)
        return script_error(ctx, "NotSupportedError", "Failed to execute 'cloneNode' on 'Node': ShadowRoot nodes are not clonable.");
    struct node *copy = node_copy(n, argc > 0 && JS_ToBool(ctx, argv[0]));
    const JSValue owner = get_relative(ctx, this, OWNER), value = made_by(ctx, owner, object_of(ctx, copy));
    JS_FreeValue(ctx, owner);
    if (!is_in_template(n))      // those only come alive once they're on the page
        change_give_classes(copy);
    return value;
}

// Attributes. In HTML, their names are always small.
static word name_argument(JSContext *ctx, JSValueConst value) {
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, value);
    const word name = text ? word_small(text, length) : W_NONE;
    JS_FreeCString(ctx, text);
    return name;
}

// Attributes with a namespace have a prefix, like "xlink:href". So that's how to find them.
static word name_in_space(JSContext *ctx, const struct node *n, JSValueConst space, JSValueConst value) {
    static const char *const spaces[][2] = { { "http://www.w3.org/1999/xlink", "xlink" }, { "http://www.w3.org/XML/1998/namespace", "xml" }, { "http://www.w3.org/2000/xmlns/", "xmlns" } };
    const char *from = JS_IsNull(space) || JS_IsUndefined(space) ? NULL : JS_ToCString(ctx, space), *name = JS_ToCString(ctx, value);
    word found = W_NONE;
    for (int i = 0; name && from && *from && i < n->attribute_count && !found; i++) {
        const char *text = word_text(n->attributes[i].name), *colon = strchr(text, ':');
        int is_known = 0, fits = 0;
        for (int s = 0; colon && s < 3; s++) {
            const int is_prefix = !strncmp(text, spaces[s][1], colon - text) && !spaces[s][1][colon - text];
            is_known |= is_prefix;
            fits |= is_prefix && !strcmp(from, spaces[s][0]);
        }
        if (colon && (fits || !is_known) && !strcasecmp(colon + 1, name))
            found = n->attributes[i].name;
    }
    found = !found && name ? word_small(name, strlen(name)) : found;
    JS_FreeCString(ctx, from);
    JS_FreeCString(ctx, name);
    return found;
}

static JSValue get_attribute(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int which) {
    THIS;
    const struct attribute *a = argc > which ? node_attribute(n, which ? name_in_space(ctx, n, argv[0], argv[1]) : name_argument(ctx, argv[0])) : NULL;
    return a ? new_text(ctx, a->value, a->length) : JS_NULL;
}

static JSValue has_attribute(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int which) {
    THIS;
    return JS_NewBool(ctx, argc > which && node_attribute(n, which ? name_in_space(ctx, n, argv[0], argv[1]) : name_argument(ctx, argv[0])));
}

static int is_good_name(const char *name, size_t length) {
    for (size_t i = 0; i < length; i++)
        if (is_blank(name[i]) || strchr("/>=", name[i]))
            return 0;
    return length > 0;
}

static JSValue set_attribute(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int which) {
    THIS;
    if (argc < which + 2)
        return JS_ThrowTypeError(ctx, "%d arguments required, but only %d present.", which + 2, argc);
    size_t length, name_length;
    const char *name = JS_ToCStringLen(ctx, &name_length, argv[which]), *value = name ? JS_ToCStringLen(ctx, &length, argv[which + 1]) : NULL;
    const int is_good = value && is_good_name(name, name_length);
    if (is_good)
        change_attribute(n, word_small(name, name_length), value, length);
    else if (value)
        script_error(ctx, "InvalidCharacterError", "This is not a valid attribute name.");
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, value);
    return is_good ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue remove_attribute(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int which) {
    THIS;
    if (argc > which)
        change_attribute(n, which ? name_in_space(ctx, n, argv[0], argv[1]) : name_argument(ctx, argv[0]), NULL, 0);
    return JS_UNDEFINED;
}

static JSValue toggle_attribute(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    THIS;
    const word name = argc ? name_argument(ctx, argv[0]) : W_NONE;
    const int has = node_attribute(n, name) != NULL, wants = argc > 1 && !JS_IsUndefined(argv[1]) ? JS_ToBool(ctx, argv[1]) : !has;
    if (!name)
        return script_error(ctx, "InvalidCharacterError", "This is not a valid attribute name.");
    if (has != wants)
        change_attribute(n, name, wants ? "" : NULL, 0);
    return JS_NewBool(ctx, wants);
}

FUNCTION(attribute_at) {         // the name of one attribute of a part. For -1, how many it has
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    int64_t at, count = 0;
    if (!n || JS_ToInt64(ctx, &at, argv[1]))
        return JS_UNDEFINED;
    for (int i = 0; i < n->attribute_count; i++)
        if (!is_hidden_attribute(n->attributes[i].name) && count++ == at)
            return JS_NewString(ctx, node_proper_name(n, n->attributes[i].name));
    return at < 0 ? JS_NewInt64(ctx, count) : JS_UNDEFINED;
}

static JSValue attribute_names(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc, (void)argv;
    THIS;
    const JSValue list = JS_NewArray(ctx);
    for (int i = 0, count = 0; i < n->attribute_count; i++)
        if (!is_hidden_attribute(n->attributes[i].name))
            JS_DefinePropertyValueUint32(ctx, list, count++, JS_NewString(ctx, node_proper_name(n, n->attributes[i].name)), JS_PROP_C_W_E);
    return list;
}

// Properties that are just another way to write an attribute, like a.title. native.reflect() makes them.
static JSValue get_string(JSContext *ctx, JSValueConst this, int name) {
    THIS;
    const struct attribute *a = node_attribute(n, name);
    return a ? new_text(ctx, a->value, a->length) : new_text(ctx, "", 0);
}

static JSValue set_string(JSContext *ctx, JSValueConst this, JSValueConst value, int name) {
    THIS;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, value);
    if (!text)
        return JS_EXCEPTION;
    change_attribute(n, name, text, length);
    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

static JSValue set_color(JSContext *ctx, JSValueConst this, JSValueConst value, int name) {  // null is nothing at all, not the word
    const JSValue nothing = JS_NewString(ctx, ""), result = set_string(ctx, this, JS_IsNull(value) ? nothing : value, name);
    JS_FreeValue(ctx, nothing);
    return result;
}

static JSValue get_switch(JSContext *ctx, JSValueConst this, int name) {
    THIS;
    return JS_NewBool(ctx, node_attribute(n, name) != NULL);
}

static JSValue set_switch(JSContext *ctx, JSValueConst this, JSValueConst value, int name) {
    THIS;
    change_attribute(n, name, JS_ToBool(ctx, value) ? "" : NULL, 0);
    return JS_UNDEFINED;
}

static JSValue get_number(JSContext *ctx, JSValueConst this, int name) {
    THIS;
    const struct attribute *a = node_attribute(n, name);
    const double number = a ? strtod(a->value, NULL) : 0;
    return JS_NewInt32(ctx, number >= -2147483648.0 && number <= 2147483647.0 ? (int)number : 0);
}

static JSValue set_number(JSContext *ctx, JSValueConst this, JSValueConst value, int name) {
    int32_t number;
    THIS;
    if (JS_ToInt32(ctx, &number, value))
        return JS_EXCEPTION;
    const JSValue text = JS_NewInt32(ctx, number), result = set_string(ctx, this, text, name);
    return result;
}

static JSValue get_link(JSContext *ctx, JSValueConst this, int name) {
    THIS;
    const struct attribute *a = node_attribute(n, name);
    size_t length = a ? a->length : 0;
    char address[ADDRESS_ROOM];
    if (!a || length >= sizeof address)
        return new_text(ctx, a ? a->value : "", length);
    memcpy(address, now.base, sizeof address);
    const char *from = a->value + strspn(a->value, " \n\t\r\f");
    if (!*from)
        return new_text(ctx, now.base, strlen(now.base));
    const char *anchor = strchr(from, '#');
    if (!follow_link(address, from))
        return new_text(ctx, a->value, length);
    length = strlen(address);
    if (anchor && length + strlen(anchor) < sizeof address)
        strcpy(address + length, anchor);
    return new_text(ctx, address, strlen(address));
}

static JSValue reflect(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // where, how, and "names of the properties"
    static const struct { const char *how; JSValue (*get)(JSContext *, JSValueConst, int); JSValue (*set)(JSContext *, JSValueConst, JSValueConst, int); } ways[] = {
        { "string", get_string, set_string }, { "switch", get_switch, set_switch }, { "number", get_number, set_number }, { "color", get_string, set_color }, { "link", get_link, set_string } };
    (void)this, (void)argc;
    const char *how = JS_ToCString(ctx, argv[1]), *names = JS_ToCString(ctx, argv[2]);
    size_t way = 0;
    while (way < sizeof ways / sizeof *ways - 1 && strcmp(ways[way].how, how))
        way++;
    for (const char *at = names; *at; at += strspn(at, " ")) {  // "httpEquiv=http-equiv" has another name as an attribute
        const size_t length = strcspn(at, " "), name = strcspn(at, "= ");
        const word attribute = name < length ? word_of(at + name + 1, length - name - 1) : word_small(at, length);
        const JSAtom property = JS_NewAtomLen(ctx, at, name);
        const JSCFunctionType get = { .getter_magic = ways[way].get }, set = { .setter_magic = ways[way].set };
        JS_DefinePropertyGetSet(ctx, argv[0], property, JS_NewCFunction2(ctx, get.generic, "get", 0, JS_CFUNC_getter_magic, attribute),
                                JS_NewCFunction2(ctx, set.generic, "set", 1, JS_CFUNC_setter_magic, attribute), JS_PROP_C_W_E);
        JS_FreeAtom(ctx, property);
        at += length;
    }
    JS_FreeCString(ctx, how);
    JS_FreeCString(ctx, names);
    return JS_UNDEFINED;
}

// Making new parts.
FUNCTION(set_owner) {            // native.own(part, document)
    (void)this, (void)argc;
    engine_remember(ctx, argv[0], LIST_KINDS + OWNER, argv[1]);
    return JS_UNDEFINED;
}

static int is_tag_name(const char *name, size_t length) {  // after a letter, hardly anything is wrong
    const int is_free = length && is_letter(*name);
    if (!is_free && !(length && (*name == ':' || *name == '_' || *name < 0)))
        return 0;
    for (size_t i = 0; i < length; i++)
        if (is_free ? is_blank(name[i]) || !name[i] || name[i] == '/' || name[i] == '>' : name[i] >= 0 && !is_letter(name[i]) && !is_digit(name[i]) && !strchr("-.:_", name[i]))
            return 0;
    return 1;
}

static int fits_space(const char *name, const char *colon, const char *space) {  // whether a name can have that namespace
    const int is_plain = !strcmp(name, "xmlns") || !strncmp(name, "xmlns:", 6), is_theirs = space && !strcmp(space, "http://www.w3.org/2000/xmlns/");
    return (!colon || (space && *space)) && is_plain == is_theirs && (strncmp(name, "xml:", 4) || !strcmp(space, "http://www.w3.org/XML/1998/namespace"));
}

static JSValue create_element(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int has_space) {
    static const char *const spaces[] = { [SVG] = "http://www.w3.org/2000/svg", [MATH] = "http://www.w3.org/1998/Math/MathML" };
    if (argc <= has_space)
        return JS_ThrowTypeError(ctx, "%d arguments required, but only %d present.", has_space + 1, argc);
    size_t length;
    const char *name = JS_ToCStringLen(ctx, &length, argv[has_space]), *space = has_space && !JS_IsNull(argv[0]) && !JS_IsUndefined(argv[0]) ? JS_ToCString(ctx, argv[0]) : NULL;
    const char *colon = name && has_space ? memchr(name, ':', length) : NULL;  // like "svg:path"
    struct node *n = NULL;
    int language = !has_space || (space && !strcmp(space, "http://www.w3.org/1999/xhtml")) ? HTML : OTHER;
    for (int i = SVG; space && i <= MATH; i++)
        language = strcmp(space, spaces[i]) ? language : i;
    const char *start = colon && language != OTHER ? colon + 1 : name;
    if (name && has_space && is_tag_name(name, length) && !fits_space(name, colon, space)) {
        script_error(ctx, "NamespaceError", "This name can't have that namespace.");
    } else if (name && is_tag_name(name, length) && is_tag_name(start, length - (start - name))) {
        n = node_make(ELEMENT);
        n->name = word_small(start, length - (start - name));
        n->space = language;
        if (language == OTHER && space && *space)
            node_set(n, W_SPACE, space, strlen(space));
        if (node_is(n, W_template))
            node_put(n, NULL, node_make(FRAGMENT));
        const JSValue is = argc > has_space + 1 && JS_IsObject(argv[has_space + 1]) ? JS_GetPropertyStr(ctx, argv[has_space + 1], "is") : JS_UNDEFINED;
        const char *own_name = JS_IsString(is) ? JS_ToCString(ctx, is) : NULL;  // like <button is="my-button">
        if (own_name)
            node_set(n, W_is, own_name, strlen(own_name));
        JS_FreeCString(ctx, own_name);
        JS_FreeValue(ctx, is);
    } else if (name) {
        script_error(ctx, "InvalidCharacterError", "The tag name provided is not a valid name.");
    }
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, space);
    if (!n)
        return JS_EXCEPTION;
    const JSValue value = made_by(ctx, this, object_of(ctx, n));
    change_give_classes(n);
    return value;
}

static JSValue create_text(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int kind) {
    size_t length = 0;
    const char *text = argc ? JS_ToCStringLen(ctx, &length, argv[0]) : "";
    if (!text)
        return JS_EXCEPTION;
    struct node *n = node_make(kind);
    node_write(n, text, length);
    if (argc)
        JS_FreeCString(ctx, text);
    return made_by(ctx, this, object_of(ctx, n));
}

static JSValue create_fragment(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc, (void)argv;
    return made_by(ctx, this, object_of(ctx, node_make(FRAGMENT)));
}

FUNCTION(create_doctype) {       // native.doctype(name, publicId)
    (void)this, (void)argc;
    size_t length, public_length;
    const char *name = JS_ToCStringLen(ctx, &length, argv[0]), *public = JS_ToCStringLen(ctx, &public_length, argv[1]);
    struct node *n = node_make(DOCTYPE);
    n->name = name && length ? word_of(name, length) : W_NONE;
    if (public)
        node_write(n, public, public_length);
    JS_FreeCString(ctx, name);
    JS_FreeCString(ctx, public);
    return object_of(ctx, n);
}

static JSValue get_public(JSContext *ctx, JSValueConst this) {
    THIS;
    return JS_NewString(ctx, n->kind == DOCTYPE && n->text ? n->text : "");
}

static JSValue create_document(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // from a text, without running its scripts
    (void)this, (void)argc;
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!text)
        return JS_EXCEPTION;
    struct node *root = html_read_whole(text, length);
    JS_FreeCString(ctx, text);
    return object_of(ctx, root);
}

// HTML as a text.
static struct node *content_of(struct node *n) { return node_is(n, W_template) && n->first && n->first->kind == FRAGMENT ? n->first : n; }

static JSValue get_html(JSContext *ctx, JSValueConst this, int with_itself) {
    THIS;
    chars text = { 0 };
    const struct node *inside = content_of(n);
    if (n->kind != TEXT || with_itself)
        node_html(with_itself ? n : inside, !with_itself, &text);
    const JSValue result = new_text(ctx, text.items ? text.items : "", text.count);
    free(text.items);
    return result;
}

static struct node *read_html(JSContext *ctx, struct node *around, JSValueConst value, int insides) {  // as if it were in that part. NULL and an exception, or a FRAGMENT
    static const JSValue none = JS_MKVAL(JS_TAG_NULL, 0);
    size_t length = 0;
    const char *text = JS_VALUE_GET_TAG(value) == JS_VALUE_GET_TAG(none) ? "" : JS_ToCStringLen(ctx, &length, value);
    struct node context = { .kind = ELEMENT, .name = W_body }, *result = NULL;
    if (text)
        result = html_read_part(around && around->kind == ELEMENT && !node_is(around, W_html) ? around : &context, text, length, insides, now.page.age);
    if (text && length)
        JS_FreeCString(ctx, text);
    return result;
}

static JSValue set_whole(JSContext *ctx, JSValueConst this, JSValueConst value);
static JSValue set_html(JSContext *ctx, JSValueConst this, JSValueConst value, int with_itself) {
    THIS;
    if (with_itself)
        return set_whole(ctx, this, value);
    struct node *inside = read_html(ctx, n->state & IS_SHADOW ? n->parent : n, value, 0);
    if (!inside)
        return JS_EXCEPTION;
    change_inside(content_of(n), inside);
    return JS_UNDEFINED;
}

static JSValue set_whole(JSContext *ctx, JSValueConst this, JSValueConst value) {
    THIS;
    struct node *parent = seen_parent(n), *inside = parent ? read_html(ctx, parent, value, 0) : NULL;
    if (!parent)
        return JS_UNDEFINED;
    if (!inside)
        return JS_EXCEPTION;
    change_place(n, inside);
    return JS_UNDEFINED;
}

static JSValue insert_html(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    static const char *const places[] = { "beforebegin", "afterbegin", "beforeend", "afterend" };
    THIS;
    const char *place = argc > 1 ? JS_ToCString(ctx, argv[0]) : NULL;
    int at = 0;
    while (place && at < 4 && !same(place, strlen(place), places[at]))
        at++;
    JS_FreeCString(ctx, place);
    if (!place)
        return JS_ThrowTypeError(ctx, "2 arguments required, but only %d present.", argc);
    struct node *parent = at == 1 || at == 2 ? n : n->parent;
    if (at == 4)
        return script_error(ctx, "SyntaxError", "The value provided is not one of 'beforeBegin', 'afterBegin', 'beforeEnd', or 'afterEnd'.");
    if (!parent || parent->kind == DOCUMENT)
        return script_error(ctx, "NoModificationAllowedError", "The element has no parent.");
    struct node *inside = read_html(ctx, parent, argv[1], 0);
    if (!inside)
        return JS_EXCEPTION;
    change_put(parent, at == 0 ? n : at == 1 ? node_first(n) : at == 2 ? NULL : n->after, inside);
    return JS_UNDEFINED;
}

static JSValue make_fragment(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // native.fragment(around, html, with insides)
    (void)this;
    struct node *inside = read_html(ctx, node_of(argv[0]), argv[1], argc > 2 && JS_ToBool(ctx, argv[2]));
    return inside ? object_of(ctx, inside) : JS_EXCEPTION;
}

// Looking for parts with a selector, like "nav a". Scripts use the same ones again and again.
static struct known { struct chunk *chunk; const char *text; size_t length; struct selector **list; int count; } selectors[64];

static const struct known *read_selector(JSContext *ctx, JSValueConst value) {
    size_t length;
    const char *text = JS_ToCStringLen(ctx, &length, value);
    uint32_t place = 0;
    if (!text)
        return NULL;
    for (size_t i = 0; i < length; i++)
        place = place * 31 + (uint8_t)text[i];
    struct known *k = &selectors[place % 64];
    if (!k->chunk || k->length != length || memcmp(k->text, text, length)) {
        chunk_leave(k->chunk);
        k->chunk = chunk_new(length * 16);
        struct chunk *before = read_into(k->chunk);
        k->text = pool_copy(read_pool(), text, length);
        k->length = length;
        k->list = css_selectors(css_tokens(k->text, length), &k->count);
        read_into(before);
    }
    JS_FreeCString(ctx, text);
    if (!k->list || !k->count)
        script_error(ctx, "SyntaxError", "This is not a valid selector.");
    return k->list && k->count ? k : NULL;
}

static int fits(const struct known *k, struct node *n) {
    for (int i = 0; i < k->count; i++)
        if (!k->list[i]->pseudo && css_matches(k->list[i], n))
            return 1;
    return 0;
}

static struct node *look_from(struct node *n) {  // returns css_scope as it was before
    struct node *before = css_scope, *root = node_root(n);
    css_scope = n;
    css_host = root->state & IS_SHADOW ? root->parent : NULL;
    return before;
}

static JSValue query(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int wants_all) {
    THIS;
    const struct known *k = argc ? read_selector(ctx, argv[0]) : NULL;
    if (!k)
        return argc ? JS_EXCEPTION : JS_ThrowTypeError(ctx, "1 argument required, but only 0 present.");
    struct node *before = look_from(n);
    LIST(struct node *) found = { 0 };
    css_scope = n->kind == ELEMENT ? n : NULL;
    for (struct node *p = n; (p = node_next_seen(p, n));) {
        page_steps(1);
        if (p->kind != ELEMENT || !fits(k, p))
            continue;
        ADD(&found) = p;
        if (!wants_all)
            break;
    }
    css_scope = before, css_host = NULL;
    const JSValue result = wants_all ? list_fixed(ctx, found.items, found.count) : object_of(ctx, found.count ? found.items[0] : NULL);
    free(found.items);
    return result;
}

static JSValue matches(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv, int looks_around) {  // matches() and closest()
    (void)argc;
    THIS;
    const struct known *k = read_selector(ctx, argv[0]);
    if (!k)
        return JS_EXCEPTION;
    struct node *before = look_from(n), *found = n;
    while (found && !(found->kind == ELEMENT && fits(k, found)))
        found = looks_around && found->kind != FRAGMENT ? found->parent : NULL;
    css_scope = before, css_host = NULL;
    return looks_around ? object_of(ctx, found) : JS_NewBool(ctx, found != NULL);
}

static JSValue get_by_id(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {
    (void)argc;
    THIS;
    size_t length;
    const char *id = JS_ToCStringLen(ctx, &length, argv[0]);
    if (!id)
        return JS_EXCEPTION;
    const JSValue result = object_of(ctx, word_known(id, length) ? node_by_id(n, id, length) : NULL);
    JS_FreeCString(ctx, id);
    return result;
}

static JSValue get_part(JSContext *ctx, JSValueConst this, int name) {  // of a document: documentElement, body, head or doctype
    THIS;
    struct page page = { .root = n };
    page_find_parts(&page);
    struct node *found = name == W_html ? page.html ? page.html : element_from(node_first(n), 0) : name == W_body ? page.body : NULL;
    for (struct node *c = name == W_head && page.html ? page.html->first : NULL; c && !found; c = c->after)
        found = node_is(c, W_head) ? c : NULL;
    for (struct node *c = name == W_NONE ? n->first : NULL; c && !found; c = c->after)
        found = c->kind == DOCTYPE ? c : NULL;
    return object_of(ctx, found);
}

// What document.login and window.login are: a part, or all with that name if there's more than one.
static JSValue find_part_named(JSContext *ctx, struct node *top, word name, int in_window) {
    struct node *found = NULL;
    for (struct node *n = top; n; n = node_next_seen(n, top)) {
        if (!is_named_like(n, name, in_window))
            continue;
        if (found)
            return list_named(ctx, top, name, in_window);
        found = n;
    }
    const JSValue value = found ? object_of(ctx, found) : JS_UNDEFINED, window = found && node_is(found, W_iframe) ? JS_GetPropertyStr(ctx, value, "contentWindow") : JS_UNDEFINED;
    if (!JS_IsObject(window) || !found || (in_window && found->id == name)) {
        JS_FreeValue(ctx, window);
        return value;
    }
    JS_FreeValue(ctx, value);
    return window;
}

// form.login, select[2] and document.login get you the part with that name.
static int find_named(JSContext *ctx, JSPropertyDescriptor *to, JSValueConst object, JSAtom name) {
    struct node *n = node_of(object);
    const word w = engine_index(name) < 0 ? engine_word(ctx, name) : W_NONE;
    if (!n || (!w && (engine_index(name) < 0 || n->kind == DOCUMENT)) || (w && !node_is(n, W_form) && engine_inherits(ctx, object, name)))
        return 0;
    if (n->kind != DOCUMENT)     // a field with the name "action" comes before the action of the form
        return engine_found(ctx, to, list_field(ctx, object, name));
    return engine_found(ctx, to, find_part_named(ctx, n, w, 0));
}

static int names_of(JSContext *ctx, JSPropertyEnum **names, uint32_t *count, JSValueConst object) {
    const struct node *n = node_of(object);
    return engine_numbers(ctx, names, count, n && n->kind == ELEMENT ? list_fields(ctx, object) : 0);
}

static int set_named(JSContext *ctx, JSValueConst object, JSAtom name, JSValueConst value, JSValueConst receiver, int flags) {
    const struct node *n = node_of(object);
    if (n && node_is(n, W_form)) {  // its fields can't be changed like this
        const JSValue field = list_field(ctx, object, name);
        const int is_field = !JS_IsUndefined(field);
        JS_FreeValue(ctx, field);
        if (is_field)
            return 1;
    }
    if (engine_index(name) < 0 || !n || !node_is(n, W_select))
        return engine_set(ctx, object, name, value, receiver, flags);
    const JSValue options = JS_GetPropertyStr(ctx, object, "options");  // select[0] is select.options[0]
    const int result = JS_IsException(options) ? -1 : JS_SetPropertyUint32(ctx, options, engine_index(name), JS_DupValue(ctx, value));
    JS_FreeValue(ctx, options);
    return result;
}

// window.menu is the part with the id "menu", if nothing else has that name.
static JSClassID window_class;

static int find_in_window(JSContext *ctx, JSPropertyDescriptor *to, JSValueConst object, JSAtom name) {
    (void)object;
    const int64_t index = engine_index(name);
    int64_t at = 0;
    for (struct node *n = index >= 0 ? now.page.root : NULL; n; n = node_next_seen(n, NULL))  // window[0] is the first frame
        if (node_is(n, W_iframe) && at++ == index) {
            const JSValue frame = object_of(ctx, n), window = JS_GetPropertyStr(ctx, frame, "contentWindow");
            JS_FreeValue(ctx, frame);
            return engine_found(ctx, to, window);
        }
    const word w = index < 0 ? engine_word(ctx, name) : W_NONE;
    return w ? engine_found(ctx, to, find_part_named(ctx, now.page.root, w, 1)) : 0;
}

static JSValue set_body(JSContext *ctx, JSValueConst this, JSValueConst value, int unused) {
    (void)unused;
    THIS;
    struct page page = { .root = n };
    struct node *new = node_of(value);
    page_find_parts(&page);
    if (!new || !page.html)
        return script_error(ctx, "HierarchyRequestError", "The new body element is not a body.");
    if (page.body && page.body != new)
        change_place(page.body, new);
    else if (!page.body)
        change_put(page.html, NULL, new);
    return JS_UNDEFINED;
}

static JSValue get_kind_of(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // native.kind(). 0 if it isn't a part of a page
    (void)this, (void)argc;
    return node_of(argv[0]) ? get_kind(ctx, argv[0]) : JS_NewInt32(ctx, 0);
}

// Elements that belong to a class of the page, see js/watch.js.
static JSValue define(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // native.define("my-menu")
    (void)this, (void)argc;
    change_define(name_argument(ctx, argv[0]));
    change_give_classes(now.page.root);
    return JS_UNDEFINED;
}

static JSValue make_custom(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // a new one with that name, or one that's there already
    (void)this;
    struct node *n = node_of(argv[0]);
    if (!n) {
        n = node_make(ELEMENT);
        n->name = name_argument(ctx, argv[0]);
    }
    n->state |= IS_CUSTOM | (argc > 1 && JS_ToBool(ctx, argv[1]) ? IS_FIELD : 0);
    change_name(n, css_uses(STATE, W_defined));
    return object_of(ctx, n);
}

static JSValue make_names(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // native.names(): pages find their parts in there
    (void)this, (void)argc, (void)argv;
    return JS_NewObjectClass(ctx, window_class);
}

static JSValue set_proto(JSContext *ctx, JSValueConst this, int argc, JSValueConst *argv) {  // native.looks("html", "a", what all links have). "" is for all others, "-" for names with one
    static const struct { const char *name; int space, kind; } kinds[] = { { "html", HTML, ELEMENT }, { "svg", SVG, ELEMENT }, { "math", MATH, ELEMENT }, { "other", OTHER, ELEMENT },
        { "document", 0, DOCUMENT }, { "text", 0, TEXT }, { "comment", 0, REMARK }, { "doctype", 0, DOCTYPE }, { "fragment", 0, FRAGMENT } };
    (void)this, (void)argc;
    const char *kind = JS_ToCString(ctx, argv[0]), *name = JS_ToCString(ctx, argv[1]);
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++)
        if (!strcmp(kind, kinds[i].name)) {
            const word w = word_small(name, strlen(name));
            JSValue *place = *name == '#' ? &shadow_proto : kinds[i].kind != ELEMENT ? &kind_protos[kinds[i].kind] : !*name ? &usual_protos[kinds[i].space]
                             : *name == '-' ? &custom_proto : w < WORD_COUNT ? &protos[kinds[i].space][w] : NULL;
            if (place)
                *place = JS_DupValue(ctx, argv[2]);
        }
    JS_FreeCString(ctx, kind);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

void objects_start(JSContext *ctx) {
    static JSClassExoticMethods by_name = { .get_own_property = find_named, .get_own_property_names = names_of, .set_property = set_named }, in_window = { .get_own_property = find_in_window };
    static const JSClassDef nodes = { "Node", .finalizer = end_node, .gc_mark = mark_node },
                            named = { "Node", .finalizer = end_node, .gc_mark = mark_node, .exotic = &by_name },
                            window = { "WindowProperties", .exotic = &in_window };
    JSRuntime *rt = JS_GetRuntime(ctx);
    JS_NewClassID(&node_class);
    JS_NewClassID(&named_class);
    JS_NewClassID(&window_class);
    JS_NewClass(rt, node_class, &nodes);
    JS_NewClass(rt, named_class, &named);
    JS_NewClass(rt, window_class, &window);
}

void objects_stop(void) {
    memset(protos, 0, sizeof protos);
    memset(usual_protos, 0, sizeof usual_protos);
    memset(kind_protos, 0, sizeof kind_protos);
    memset(selectors, 0, sizeof selectors);
    leaving.count = 0;
    changes_forget();
}

FUNCTION(set_wrong) {            // for :invalid in style sheets
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    n->state = JS_ToBool(ctx, argv[1]) ? n->state | IS_WRONG : n->state & ~IS_WRONG;
    news |= LOOKS;
    return JS_UNDEFINED;
}

FUNCTION(set_used) {             // for :user-invalid: whether someone has filled it in or tried to send it
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    n->state = JS_ToBool(ctx, argv[1]) ? n->state | WAS_USED : n->state & ~WAS_USED;
    news |= LOOKS;
    return JS_UNDEFINED;
}

FUNCTION(is_mixed) {             // a check box that's neither on nor off. With a value, that changes it
    (void)this;
    struct node *n = node_of(argv[0]);
    if (argc > 1) {
        n->state = JS_ToBool(ctx, argv[1]) ? n->state | IS_MIXED : n->state & ~IS_MIXED;
        news |= LOOKS;
    }
    return JS_NewBool(ctx, n->state & IS_MIXED);
}

const struct functions object_functions[] = {
    FUNCTIONS("Node", JS_CGETSET_MAGIC_DEF("parentNode", get_relative, NULL, PARENT), JS_CGETSET_MAGIC_DEF("parentElement", get_relative, NULL, PARENT_ELEMENT),
              JS_CGETSET_MAGIC_DEF("firstChild", get_relative, NULL, FIRST), JS_CGETSET_MAGIC_DEF("lastChild", get_relative, NULL, LAST),
              JS_CGETSET_MAGIC_DEF("previousSibling", get_relative, NULL, BEFORE), JS_CGETSET_MAGIC_DEF("nextSibling", get_relative, NULL, AFTER),
              JS_CGETSET_MAGIC_DEF("ownerDocument", get_relative, NULL, OWNER), JS_CGETSET_DEF("nodeType", get_kind, NULL),
              JS_CGETSET_MAGIC_DEF("nodeName", get_name, NULL, 0), JS_CGETSET_DEF("isConnected", is_connected, NULL),
              JS_CGETSET_MAGIC_DEF("nodeValue", get_text, set_text, 1), JS_CGETSET_MAGIC_DEF("textContent", get_text, set_text, 0),
              JS_CFUNC_DEF("hasChildNodes", 0, has_children), JS_CFUNC_DEF("contains", 1, contains), JS_CFUNC_DEF("compareDocumentPosition", 1, compare),
              JS_CFUNC_DEF("appendChild", 1, append_child), JS_CFUNC_DEF("insertBefore", 2, insert_before), JS_CFUNC_DEF("removeChild", 1, remove_child),
              JS_CFUNC_DEF("replaceChild", 2, replace_child), JS_CFUNC_DEF("cloneNode", 0, clone)),
    FUNCTIONS("CharacterData", JS_CGETSET_MAGIC_DEF("data", get_text, set_text, 1)),
    FUNCTIONS("Element Document DocumentFragment", JS_CGETSET_MAGIC_DEF("firstElementChild", get_relative, NULL, FIRST_ELEMENT),
              JS_CGETSET_MAGIC_DEF("lastElementChild", get_relative, NULL, LAST_ELEMENT), JS_CFUNC_MAGIC_DEF("append", 0, put_inside, APPEND),
              JS_CFUNC_MAGIC_DEF("prepend", 0, put_inside, PREPEND), JS_CFUNC_MAGIC_DEF("replaceChildren", 0, put_inside, REPLACE_ALL),
              JS_CFUNC_MAGIC_DEF("querySelector", 1, query, 0), JS_CFUNC_MAGIC_DEF("querySelectorAll", 1, query, 1)),
    FUNCTIONS("Element CharacterData DocumentType", JS_CFUNC_MAGIC_DEF("before", 0, put_beside, PUT_BEFORE), JS_CFUNC_MAGIC_DEF("after", 0, put_beside, PUT_AFTER),
              JS_CFUNC_MAGIC_DEF("replaceWith", 0, put_beside, REPLACE), JS_CFUNC_MAGIC_DEF("remove", 0, put_beside, REMOVE)),
    FUNCTIONS("Element CharacterData", JS_CGETSET_MAGIC_DEF("previousElementSibling", get_relative, NULL, BEFORE_ELEMENT),
              JS_CGETSET_MAGIC_DEF("nextElementSibling", get_relative, NULL, AFTER_ELEMENT)),
    FUNCTIONS("Document DocumentFragment", JS_CFUNC_DEF("getElementById", 1, get_by_id)),
    FUNCTIONS("DocumentType", JS_CGETSET_DEF("publicId", get_public, NULL)),
    FUNCTIONS("Element", JS_CGETSET_MAGIC_DEF("tagName", get_name, NULL, 0), JS_CGETSET_MAGIC_DEF("localName", get_name, NULL, 1),
              JS_CGETSET_DEF("namespaceURI", get_space, NULL), JS_CFUNC_MAGIC_DEF("getAttribute", 1, get_attribute, 0),
              JS_CFUNC_MAGIC_DEF("setAttribute", 2, set_attribute, 0), JS_CFUNC_MAGIC_DEF("hasAttribute", 1, has_attribute, 0),
              JS_CFUNC_MAGIC_DEF("removeAttribute", 1, remove_attribute, 0), JS_CFUNC_MAGIC_DEF("getAttributeNS", 2, get_attribute, 1),
              JS_CFUNC_MAGIC_DEF("setAttributeNS", 3, set_attribute, 1), JS_CFUNC_MAGIC_DEF("hasAttributeNS", 2, has_attribute, 1),
              JS_CFUNC_MAGIC_DEF("removeAttributeNS", 2, remove_attribute, 1), JS_CFUNC_DEF("toggleAttribute", 1, toggle_attribute),
              JS_CFUNC_DEF("getAttributeNames", 0, attribute_names),
              JS_CGETSET_MAGIC_DEF("outerHTML", get_html, set_html, 1), JS_CFUNC_DEF("insertAdjacentHTML", 2, insert_html),
              JS_CFUNC_MAGIC_DEF("matches", 1, matches, 0), JS_CFUNC_MAGIC_DEF("closest", 1, matches, 1)),
    FUNCTIONS("Element ShadowRoot", JS_CGETSET_MAGIC_DEF("innerHTML", get_html, set_html, 0)),
    FUNCTIONS("HTMLTemplateElement", JS_CGETSET_MAGIC_DEF("content", get_relative, NULL, CONTENT)),
    FUNCTIONS("Document", JS_CGETSET_MAGIC_DEF("documentElement", get_part, NULL, W_html), JS_CGETSET_MAGIC_DEF("body", get_part, set_body, W_body),
              JS_CGETSET_MAGIC_DEF("head", get_part, NULL, W_head), JS_CGETSET_MAGIC_DEF("doctype", get_part, NULL, W_NONE),
              JS_CFUNC_MAGIC_DEF("createElement", 1, create_element, 0), JS_CFUNC_MAGIC_DEF("createElementNS", 2, create_element, 1),
              JS_CFUNC_MAGIC_DEF("createTextNode", 1, create_text, TEXT), JS_CFUNC_MAGIC_DEF("createComment", 1, create_text, REMARK),
              JS_CFUNC_DEF("createDocumentFragment", 0, create_fragment)),
    FUNCTIONS("native", JS_CFUNC_DEF("attributeAt", 2, attribute_at), JS_CFUNC_DEF("own", 2, set_owner), JS_CFUNC_DEF("doctype", 2, create_doctype), JS_CFUNC_DEF("reflect", 3, reflect), JS_CFUNC_DEF("fragment", 2, make_fragment), JS_CFUNC_DEF("document", 1, create_document),
              JS_CFUNC_DEF("looks", 3, set_proto), JS_CFUNC_DEF("kind", 1, get_kind_of), JS_CFUNC_DEF("names", 0, make_names),
              JS_CFUNC_DEF("define", 1, define), JS_CFUNC_DEF("custom", 2, make_custom),
              JS_CFUNC_DEF("setWrong", 2, set_wrong), JS_CFUNC_DEF("setUsed", 2, set_used), JS_CFUNC_DEF("mixed", 1, is_mixed)),
    { 0 }
};
