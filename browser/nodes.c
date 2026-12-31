// The tree that a page is: its parts, and what can be done with them.
#include "css.h"

uint32_t page_version;

struct node *node_new(int kind) {
    struct node *node = pool_take(read_pool(), sizeof *node);
    node->kind = kind;
    node->chunk = read_chunk();
    if (node->chunk)
        node->chunk->users++;
    return node;
}

struct node *node_make(int kind) {
    struct node *node = heap_take(sizeof *node);
    node->kind = kind;
    node->state = IS_OWN;
    return node;
}

void node_take_out(struct node *node) {
    struct node *parent = node->parent;
    if (!parent)
        return;
    page_version++;
    *(node->before ? &node->before->after : &parent->first) = node->after;
    *(node->after ? &node->after->before : &parent->last) = node->before;
    node->parent = node->before = node->after = node->slot = NULL;
    if (node->object)
        object_left(node, parent);
}

void node_put(struct node *parent, struct node *before, struct node *node) {
    node_take_out(node);
    page_version++;
    node->parent = parent;
    node->after = before;
    node->before = before ? before->before : parent->last;
    *(node->before ? &node->before->after : &parent->first) = node;
    *(before ? &before->before : &parent->last) = node;
    if (node->object)
        object_joins(node);
}

struct node *node_behind(const struct node *node, const struct node *top) {
    while (node && node != top && !node->after)
        node = node->parent;
    return node && node != top ? node->after : NULL;
}

struct node *node_next(const struct node *node, const struct node *top) {
    return node->first ? node->first : node_behind(node, top);
}

static struct node *not_hidden(struct node *node) {  // the hidden ones always come first
    while (node && (node->kind == FRAGMENT || node->state & IS_COPY))
        node = node->after;
    return node;
}

struct node *node_first(const struct node *node) { return not_hidden(node->first); }

struct node *node_next_seen(const struct node *node, const struct node *top) {
    struct node *inside = node_first(node);
    return inside ? inside : node_behind(node, top);
}

struct node *node_shadow(const struct node *node) { return node->first && node->first->state & IS_SHADOW ? node->first : NULL; }

struct node *node_next_whole(const struct node *node, const struct node *top) {
    struct node *inside = node_shadow(node);
    return inside ? inside : node_next_seen(node, top);
}

struct node *node_root(const struct node *node) {
    while (node->parent && node->kind != FRAGMENT)
        node = node->parent;
    return (struct node *)node;
}

struct node *node_top(const struct node *node) {
    while (node->parent && (node->kind != FRAGMENT || node->state & IS_SHADOW))
        node = node->parent;
    return (struct node *)node;
}

int node_contains(const struct node *around, const struct node *node) {
    while (node && node != around)
        node = node->parent;
    return node != NULL;
}

// The ones that were found last are remembered, because drawings ask for the same ones again and again.
static struct { const struct node *top; word id; uint32_t version; struct node *node; } found[1024];

struct node *node_by_id(const struct node *near, const char *id, size_t length) {
    const word name = word_of(id, length);
    const struct node *top = node_root(near), *n = top;
    typeof(*found) *f = &found[(name * 31 + ((uintptr_t)top >> 4)) % (sizeof found / sizeof *found)];
    if (f->top == top && f->id == name && f->version == page_version)
        return f->node;
    while (n && !(n->kind == ELEMENT && n->id == name))
        n = node_next_seen(n, top);
    f->top = top, f->id = name, f->version = page_version, f->node = (struct node *)n;
    return f->node;
}

static struct attribute *attribute(const struct node *node, word name) {
    for (int i = 0; i < node->attribute_count; i++)
        if (node->attributes[i].name == name)
            return &node->attributes[i];
    return NULL;
}

const char *node_value(const struct node *node, word name) {
    const struct attribute *a = attribute(node, name);
    return a ? a->value : NULL;
}

// Which way letters go: 1 from left to right, 2 from right to left, and 0 if they don't say it.
static int way_of(const char *at, const char *end) {
    while (at < end) {
        const uint32_t c = read_utf8(&at, end);
        if ((c >= 0x5be && c < 0x660) || (c >= 0x66d && c < 0x6f0) || (c >= 0x6fa && c < 0x900) || (c >= 0xfb1d && c < 0xfe00)
            || (c >= 0xfe70 && c < 0xfeff) || (c >= 0x10800 && c < 0x11000) || (c >= 0x1e800 && c < 0x1f000))
            return 2;
        if (((c | 32) >= 'a' && (c | 32) <= 'z') || (c >= 0xc0 && c != 0xd7 && c != 0xf7 && !(c >= 0x2000 && c < 0x2c00) && !(c >= 0x3000 && c < 0x3005) && c < 0x1f000))
            return 1;
    }
    return 0;
}

static int has_way(const struct node *n) {
    const char *dir = n->kind == ELEMENT && n->space == HTML ? node_value(n, W_dir) : NULL;
    return dir && (!strcasecmp(dir, "ltr") || !strcasecmp(dir, "rtl") || !strcasecmp(dir, "auto"));
}

int node_is_rtl(const struct node *n) {
    while (n && !has_way(n) && !node_is(n, W_bdi))
        n = n->parent;
    if (!n || (has_way(n) && strcasecmp(node_value(n, W_dir), "auto")))
        return n && !strcasecmp(node_value(n, W_dir), "rtl");
    int way = 0;                 // then it goes by the first letters in it
    for (const struct node *i = n->first; i && !way; ) {
        const int is_aside = i->kind == ELEMENT && (has_way(i) || node_is(i, W_bdi) || node_is(i, W_script) || node_is(i, W_style) || node_is(i, W_textarea));
        way = i->kind == TEXT ? way_of(i->text, i->text + i->length) : 0;
        i = is_aside ? node_next_whole(i, n) : node_next(i, n);
    }
    return way == 2;
}

int node_has(const struct node *node, word name) {
    return attribute(node, name) != NULL;
}

const struct attribute *node_attribute(const struct node *node, word name) { return attribute(node, name); }

int node_is(const struct node *node, word name) {
    return node && node->kind == ELEMENT && node->name == name && node->space == HTML;
}

static int count_classes(const struct attribute *a) {
    int count = 0;
    for (size_t i = 0; a && i < a->length; i++)
        count += !is_blank(a->value[i]) && (!i || is_blank(a->value[i - 1]));
    return count < 1000 ? count : 1000;
}

static void read_classes(struct node *node, const struct attribute *a, int count) {
    node->class_count = 0;
    for (size_t i = 0; a && i < a->length; i++) {
        const size_t start = i;
        while (i < a->length && !is_blank(a->value[i]))
            i++;
        if (i > start && node->class_count < count)
            node->classes[node->class_count++] = word_of(a->value + start, i - start);
    }
}

static void find_id(struct node *node) {
    const struct attribute *a = attribute(node, W_id);
    node->id = a ? word_of(a->value, a->length) : W_NONE;
}

static void find_name(struct node *node) {  // scripts look for it, see has_name()
    const struct attribute *a = attribute(node, W_name);
    if (a)
        word_of(a->value, a->length);
}

// The id and the classes come up all the time, so they get numbers.
void node_names(struct node *node) {
    const struct attribute *a = attribute(node, W_class);
    const int count = count_classes(a);
    if (count)
        node->classes = pool_take(read_pool(), count * sizeof(word));
    read_classes(node, a, count);
    find_id(node);
    find_name(node);
}

static void find_classes(struct node *node) {
    const struct attribute *a = attribute(node, W_class);
    const int count = count_classes(a);
    if (count > node->class_room) {
        if (node->class_room)
            heap_drop(node->classes, node->class_room * sizeof(word));
        node->class_room = count < 4 ? 4 : count;
        node->classes = heap_take(node->class_room * sizeof(word));
    }
    read_classes(node, a, count);
}

static struct attribute *add_attribute(struct node *node, word name) {
    if (node->attribute_count >= node->attribute_room) {
        const int count = node->attribute_count, room = count < 4 ? 4 : count < 30000 ? count * 2 : 65535;
        struct attribute *more = heap_take(room * sizeof *more);
        if (count == room)
            page_failed("This page is too big for RYGAN.");
        if (count)
            memcpy(more, node->attributes, count * sizeof *more);
        if (node->attribute_room)
            heap_drop(node->attributes, node->attribute_room * sizeof *more);
        node->attributes = more;
        node->attribute_room = room;
    }
    struct attribute *a = &node->attributes[node->attribute_count++];
    *a = (struct attribute){ .name = name };
    return a;
}

void node_set(struct node *node, word name, const char *value, size_t length) {
    struct attribute *a = attribute(node, name);
    if (!value && !a)
        return;
    page_version++;
    char *copy = value ? heap_take(length + 1) : NULL;
    if (copy)
        memcpy(copy, value, length);
    if (a && a->is_own)
        heap_drop(a->value, a->length + 1);
    if (copy) {
        a = a ? a : add_attribute(node, name);
        *a = (struct attribute){ name, 1, copy, length };
    } else {
        const size_t behind = node->attributes + --node->attribute_count - a;
        memmove(a, a + 1, behind * sizeof *a);
    }
    if (name == W_id)
        find_id(node);
    if (name == W_class)
        find_classes(node);
    if (name == W_name)
        find_name(node);
}

void node_write(struct node *node, const char *text, size_t length) {
    char *copy = heap_take(length + 1);
    memcpy(copy, text, length);
    if (node->room)
        heap_drop(node->text, node->room);
    node->text = copy;
    node->length = length;
    node->room = length + 1;
    page_version++;
}

size_t node_text(const struct node *top, char *to, size_t room) {
    size_t length = 0;
    for (const struct node *n = top; n; n = node_next(n, top))
        for (size_t i = 0; n->kind == TEXT && i < n->length && length + 1 < room; i++)
            to[length++] = n->text[i];
    if (room)
        to[length] = 0;
    return length;
}

size_t node_text_length(const struct node *top) {
    size_t length = 0;
    for (const struct node *n = top; n; n = node_next(n, top))
        length += n->kind == TEXT ? n->length : 0;
    return length;
}

static struct node *copy_one(const struct node *node) {
    struct node *copy = node_make(node->kind);
    copy->space = node->space;
    copy->name = node->name;
    copy->state |= node->state & (node_is(node, W_option) ? HAS_RUN : CHECKED | TOUCHED | HAS_RUN);
    if (node->text)
        node_write(copy, node->text, node->kind == DOCTYPE ? strlen(node->text) : node->length);
    for (int i = 0; i < node->attribute_count; i++)
        if (!is_hidden_attribute(node->attributes[i].name) || node->attributes[i].name == W_SPACE)
            node_set(copy, node->attributes[i].name, node->attributes[i].value, node->attributes[i].length);
    if (node_is(node, W_option) && node_has(node, W_selected))
        copy->state |= CHECKED;
    if ((node_is(node, W_input) || node_is(node, W_textarea)) && node->edit && node->edit->is_new)
        field_write(copy, node->edit->text, node->edit->length);
    return copy;
}

struct node *node_copy(const struct node *top, int is_deep) {
    struct node *copy = copy_one(top), *c = copy;
    for (const struct node *n = top;;) {
        const struct node *inside = n->first && n->first->state & (IS_COPY | IS_SHADOW) ? node_first(n) : n->first;
        if (inside && (is_deep || inside->kind == FRAGMENT)) {  // a <template> always has one of those
            n = inside;
            node_put(c, NULL, copy_one(n));
            c = c->last;
            continue;
        }
        for (; n != top && !(n->after && is_deep); n = n->parent)
            c = c->parent;
        if (n == top)
            return copy;
        n = n->after;
        node_put(c->parent, NULL, copy_one(n));
        c = c->after;
    }
}

// Trees that nobody needs any more. Someone who's just working with them may still look at them, so they stay for a while.
static LIST(struct node *) dead;

void node_drop(struct node *top) {
    if (!(top->state & IS_DEAD))
        ADD(&dead) = top;
    top->state |= IS_DEAD;
}

static void free_node(struct node *n) {
    uploads_drop(n);
    for (int i = 0; i < n->attribute_count; i++)
        if (n->attributes[i].is_own)
            heap_give_back((char *)n->attributes[i].value, n->attributes[i].length + 1);
    if (n->attribute_room)
        heap_give_back(n->attributes, n->attribute_room * sizeof *n->attributes);
    if (n->class_room)
        heap_give_back(n->classes, n->class_room * sizeof *n->classes);
    if (n->room)
        heap_give_back(n->text, n->room);
    if (n->state & IS_SHADOW) {
        css_scope_leave(n->rules);
    } else if (n->edit) {
        heap_give_back(n->edit->text, n->edit->room);
        heap_give_back(n->edit, sizeof *n->edit);
    }
    chunk_leave(n->looks);
    if (n->state & HAS_FIELDS) {  // form_of() can still ask where it is
        n->parent = NULL;
        return;
    }
    if (n->state & IS_OWN)
        heap_give_back(n, sizeof *n);
    else
        chunk_leave(n->chunk);
}

static void free_tree(struct node *top) {
    for (struct node *n = top; n;) {     // what's in a part goes before the part
        if (n->first) {
            n = n->first;
            continue;
        }
        struct node *next = n == top ? NULL : n->after ? n->after : n->parent;
        if (n->parent && !n->after)
            n->parent->first = NULL;
        free_node(n);
        n = next;
    }
}

void nodes_clean(void) {
    size_t count = 0;
    for (size_t i = 0; i < dead.count; i++) {
        dead.items[i]->state &= ~IS_DEAD;
        if (!dead.items[i]->parent && !dead.items[i]->object)  // otherwise someone needed it after all
            dead.items[count++] = dead.items[i];
    }
    for (size_t i = 0; i < count; i++)
        free_tree(dead.items[i]);
    dead.count = 0;
    heap_clean();
    chunks_clean();
}

void nodes_forget(void) { dead.count = 0; }

// The names in SVG that have capitals. Everywhere else in the browser, all names are small.
static const char *const proper_names[] = {
    "altGlyph", "altGlyphDef", "altGlyphItem", "animateColor", "animateMotion", "animateTransform", "attributeName", "attributeType", "baseFrequency",
    "baseProfile", "calcMode", "clipPath", "clipPathUnits", "diffuseConstant", "edgeMode", "feBlend", "feColorMatrix", "feComponentTransfer", "feComposite",
    "feConvolveMatrix", "feDiffuseLighting", "feDisplacementMap", "feDistantLight", "feDropShadow", "feFlood", "feFuncA", "feFuncB", "feFuncG", "feFuncR",
    "feGaussianBlur", "feImage", "feMerge", "feMergeNode", "feMorphology", "feOffset", "fePointLight", "feSpecularLighting", "feSpotLight", "feTile",
    "feTurbulence", "filterUnits", "foreignObject", "glyphRef", "gradientTransform", "gradientUnits", "kernelMatrix", "kernelUnitLength", "keyPoints",
    "keySplines", "keyTimes", "lengthAdjust", "limitingConeAngle", "linearGradient", "markerHeight", "markerUnits", "markerWidth", "maskContentUnits",
    "maskUnits", "numOctaves", "pathLength", "patternContentUnits", "patternTransform", "patternUnits", "pointsAtX", "pointsAtY", "pointsAtZ",
    "preserveAlpha", "preserveAspectRatio", "primitiveUnits", "radialGradient", "refX", "refY", "repeatCount", "repeatDur", "requiredExtensions",
    "requiredFeatures", "specularConstant", "specularExponent", "spreadMethod", "startOffset", "stdDeviation", "stitchTiles", "surfaceScale", "systemLanguage",
    "tableValues", "targetX", "targetY", "textLength", "textPath", "viewBox", "viewTarget", "xChannelSelector", "yChannelSelector", "zoomAndPan",
};

const char *node_proper_name(const struct node *in, word name) {
    const char *text = word_text(name);
    for (size_t i = 0; in->space == SVG && i < sizeof proper_names / sizeof *proper_names; i++)
        if (same(text, word_length(name), proper_names[i]))
            return proper_names[i];
    return text;
}

static void add(chars *to, const char *text) {
    while (*text)
        ADD(to) = *text++;
}

// Writes a text so that it stays one when it's read again. Quotes only mean something in attributes.
static void add_text(chars *to, const char *text, size_t length, int in_attribute) {
    for (size_t i = 0; i < length; i++) {
        const char c = text[i];
        if (c == '&' || c == '<' || c == '>' || (c == '"' && in_attribute))
            add(to, c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : "&quot;");
        else if (c == '\xc2' && i + 1 < length && text[i + 1] == '\xa0')
            add(to, "&nbsp;"), i++;
        else
            ADD(to) = c;
    }
}

static int is_among(word name, const word *list) {
    while (*list && *list != name)
        list++;
    return *list != 0;
}

static void open_tag(const struct node *n, chars *to) {
    add(to, "<");
    add(to, node_proper_name(n, n->name));
    for (int i = 0; i < n->attribute_count; i++) {
        if (is_hidden_attribute(n->attributes[i].name))
            continue;
        add(to, " ");
        add(to, node_proper_name(n, n->attributes[i].name));
        add(to, "=\"");
        add_text(to, n->attributes[i].value, n->attributes[i].length, 1);
        add(to, "\"");
    }
    add(to, ">");
}

void node_html(const struct node *top, int only_inside, chars *to) {
    static const word plain[] = { W_style, W_script, W_xmp, W_iframe, W_noembed, W_noframes, W_plaintext, W_noscript, 0 };
    static const word never_closed[] = { W_area, W_base, W_basefont, W_bgsound, W_br, W_col, W_embed, W_frame, W_hr, W_img, W_input, W_keygen,
                                         W_link, W_meta, W_param, W_source, W_track, W_wbr, 0 };
    for (const struct node *n = top; n;) {
        const int is_shown = n != top || !only_inside, is_html = n->kind == ELEMENT && n->space == HTML;
        if (n->kind == TEXT && n->parent && n->parent->kind == ELEMENT && n->parent->space == HTML && is_among(n->parent->name, plain))
            for (size_t i = 0; i < n->length; i++)
                ADD(to) = n->text[i];
        else if (n->kind == TEXT)
            add_text(to, n->text, n->length, 0);
        else if (n->kind == ELEMENT && is_shown)
            open_tag(n, to);
        if (n->kind == REMARK || n->kind == DOCTYPE) {
            add(to, n->kind == REMARK ? "<!--" : "<!DOCTYPE ");
            for (const char *c = n->kind == REMARK ? n->text : word_text(n->name); n->kind == REMARK ? c < n->text + n->length : *c; c++)
                ADD(to) = *c;
            add(to, n->kind == REMARK ? "-->" : ">");
        }
        // The next one, and on the way the ends of all that it isn't in any more.
        const struct node *inside = n->first && n->first->state & (IS_COPY | IS_SHADOW) ? node_first(n) : n->first;
        if (inside && !(is_html && is_among(n->name, never_closed))) {
            n = inside;
            continue;
        }
        for (;; n = n->parent) {
            const int closes = n->kind == ELEMENT && (n != top || !only_inside) && !(n->space == HTML && is_among(n->name, never_closed));
            if (closes)
                add(to, "</"), add(to, node_proper_name(n, n->name)), add(to, ">");
            if (n == top)
                return;
            if (n->after)
                break;
        }
        n = n->after;
    }
}
