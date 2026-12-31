// A part of a page can have an inside of its own, which the rules and scripts of the page don't reach: most buttons, menus and
// cards that websites make themselves have one. It's a FRAGMENT with IS_SHADOW, in front of everything else in that part, and it's
// what everyone sees there. What the page itself has put into the part only shows up in the <slot>s of the inside.
#include "script.h"

int page_insides;
static int has_listeners;        // a script wants to know when a slot shows something else
static int is_planned;           // js/watch.js calls tell_slots() soon
static LIST(struct node *) changed, unsettled;  // those that do now, and insides where that could have happened. Both are empty again once no script runs

void slots_forget(void) { page_insides = has_listeners = is_planned = changed.count = unsettled.count = 0; }

int is_slot(const struct node *n) { return node_is(n, W_slot); }

int can_have_inside(const struct node *n) {
    static const word names[] = { W_article, W_aside, W_blockquote, W_body, W_div, W_footer, W_h1, W_h2, W_h3, W_h4, W_h5, W_h6, W_header, W_main, W_nav, W_p, W_section, W_span };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (node_is(n, names[i]))
            return 1;
    return n->kind == ELEMENT && n->space == HTML && strchr(word_text(n->name), '-') != NULL;
}

void slots_open(struct node *host, struct node *shadow, uint32_t ways) {
    shadow->state |= IS_SHADOW | ways;
    node_put(host, host->first, shadow);
    page_insides++;
}

static void plan(void) {
    if (!has_listeners || is_planned || !(changed.count + unsettled.count))
        return;
    is_planned = 1;
    script_tell(HOOK_slots, 0, NULL);
}

static void note(typeof(changed) *list, struct node *n) {
    if (!scripts || n->state & IS_NOTED)
        return;
    n->state |= IS_NOTED;
    ADD(list) = n;
    plan();
}

static const char *name_in(const struct node *n, word attribute) {
    const char *name = n->kind == ELEMENT ? node_value(n, attribute) : NULL;
    return name ? name : "";
}

void slots_settle(struct node *shadow) {
    if (shadow->length == page_version)
        return;
    shadow->length = page_version;
    LIST(struct slot { struct node *node; size_t sum; }) slots = { 0 };  // the sum is another one if a slot shows something else
    for (struct node *s = shadow; s; s = node_next_seen(s, shadow))
        if (is_slot(s))
            ADD(&slots) = (struct slot){ s, 0 };
    int is_other = 0;            // what was in one of them isn't there any more
    for (struct node *c = shadow->after; c; c = c->after) {
        const struct node *before = c->slot;
        size_t i = 0;            // the first one with the right name
        while (i < slots.count && ((c->kind != ELEMENT && c->kind != TEXT) || strcmp(name_in(slots.items[i].node, W_name), name_in(c, W_slot))))
            i++;
        c->slot = i < slots.count ? slots.items[i].node : NULL;
        if (c->slot)
            slots.items[i].sum = slots.items[i].sum * 31 + (uintptr_t)c;
        is_other |= before && c->slot != before;
        if (!before && c->slot)
            change_looks(c, ALL_STYLES);
    }
    for (size_t i = 0; i < slots.count; i++) {
        struct node *slot = slots.items[i].node;
        const size_t sum = slots.items[i].sum;
        if (slot->length == sum)
            continue;
        is_other |= (!slot->length || !sum) && slot->first;  // it shows what's in it only as long as it's empty
        slot->length = sum;
        note(&changed, slot);
    }
    free(slots.items);
    news |= is_other && node_top(shadow) == now.page.root ? LOOKS : 0;
}

void slots_settle_page(void) {
    static uint32_t version;
    for (struct node *n = page_insides && version != page_version ? now.page.root : NULL; n; n = node_next_whole(n, NULL))
        if (n->state & IS_SHADOW)
            slots_settle(n);
    version = page_version;
}

struct node *slot_of(const struct node *n) {
    struct node *shadow = n->parent && n->kind != FRAGMENT ? node_shadow(n->parent) : NULL;
    if (shadow)
        slots_settle(shadow);
    return shadow ? n->slot : NULL;
}

struct node *shown_first(const struct node *n) {
    struct node *shadow = node_shadow(n), *root = is_slot(n) ? node_root(n) : NULL, *first = n->first;
    if (shadow)
        return shadow->first;
    if (root && root->state & IS_SHADOW) {
        slots_settle(root);
        for (struct node *c = root->after; c; c = c->after)
            if (c->slot == n)
                return c;
    }
    return first && first->kind == FRAGMENT ? first->after : first;
}

struct node *shown_after(const struct node *n) {
    struct node *next = n->after;
    while (next && n->slot && next->slot != n->slot)
        next = next->after;
    return next;
}

struct node *shown_parent(const struct node *n) {
    struct node *up = n->parent;
    return !up || n->state & IS_SHADOW ? up : up->state & IS_SHADOW ? up->parent : node_shadow(up) ? slot_of(n) : up;
}

struct node *shown_next(const struct node *n, const struct node *top) {
    struct node *inside = shown_first(n);
    if (inside)
        return inside;
    while (n && n != top && !shown_after(n))
        n = shown_parent(n);
    return n && n != top ? shown_after(n) : NULL;
}

// Scripts get to know when a slot shows something else, together with those that watch the page.
void slots_look_at(struct node *parent) {
    struct node *root = page_insides && scripts ? node_root(parent) : NULL;
    if (root && node_shadow(parent))
        note(&unsettled, node_shadow(parent));
    if (root && root->state & IS_SHADOW)
        note(&unsettled, root);
}

void slot_filled(struct node *slot) {
    if (!slot->length && node_root(slot)->state & IS_SHADOW)
        note(&changed, slot);
}

void slots_look_everywhere(void) {
    for (struct node *n = page_insides ? now.page.root : NULL; n; n = node_next_whole(n, NULL))
        if (n->state & IS_SHADOW)
            note(&unsettled, n);
}

void slot_left(struct node *slot) {
    if (slot->length)
        note(&changed, slot);
    slot->length = 0;
}

FUNCTION(tell_slots) {
    (void)ctx, (void)this, (void)argc, (void)argv;
    while (unsettled.count) {
        struct node *shadow = unsettled.items[--unsettled.count];
        shadow->state &= ~IS_NOTED;
        slots_settle(shadow);
    }
    const typeof(changed) now = changed;
    changed = (typeof(changed)){ 0 };
    is_planned = 0;
    for (size_t i = 0; i < now.count; i++)
        now.items[i]->state &= ~IS_NOTED;
    for (size_t i = 0; i < now.count; i++)
        script_tell(HOOK_fire, 3, (JSValue[]){ object_of(scripts, now.items[i]), JS_NewString(scripts, "slotchange"), JS_TRUE });
    free(now.items);
    return JS_UNDEFINED;
}

void slots_rest(void) {          // nobody has asked for these
    for (; changed.count; changed.count--)
        changed.items[changed.count - 1]->state &= ~IS_NOTED;
    for (; unsettled.count; unsettled.count--)
        unsettled.items[unsettled.count - 1]->state &= ~IS_NOTED;
}

FUNCTION(listen) {               // someone does at this part, or at anything else
    (void)ctx, (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    if (!has_listeners)
        slots_look_everywhere();
    has_listeners = 1;
    if (n)
        slots_look_at(n);
    plan();
    return JS_UNDEFINED;
}

// What js/shadow.js needs.
FUNCTION(attach) {               // gives a part an inside: native.attachShadow(host, isClosed, takesKeys). null if it can't have one
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]);
    if (!can_have_inside(n))
        return JS_NULL;
    struct node *shadow = node_make(FRAGMENT);
    slots_open(n, shadow, (JS_ToBool(ctx, argv[1]) ? IS_CLOSED : 0) | (JS_ToBool(ctx, argv[2]) ? TAKES_KEYS : 0));
    news |= node_top(n) == now.page.root ? LOOKS : 0;
    slots_look_at(n);
    return object_of(ctx, shadow);
}

FUNCTION(get_shadow) {
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    return object_of(ctx, n ? node_shadow(n) : NULL);
}

FUNCTION(get_host) {
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    return object_of(ctx, n && n->state & IS_SHADOW ? n->parent : NULL);
}

FUNCTION(get_ways) {             // whether it's closed, whether it gives the keys to a field, and whether it was written into the page
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    return JS_NewInt32(ctx, !n ? 0 : (n->state & IS_CLOSED ? 1 : 0) | (n->state & TAKES_KEYS ? 2 : 0) | (n->state & FROM_PAGE_ITSELF ? 4 : 0));
}

FUNCTION(take_over) {            // one that was written into the page belongs to a script now
    (void)ctx, (void)this, (void)argc;
    node_of(argv[0])->state &= ~FROM_PAGE_ITSELF;
    return JS_UNDEFINED;
}

FUNCTION(get_root) {             // of its own tree, or of the whole one that's around it
    (void)this;
    const struct node *n = node_of(argv[0]);
    return object_of(ctx, !n ? NULL : argc > 1 && JS_ToBool(ctx, argv[1]) ? node_top(n) : node_root(n));
}

FUNCTION(get_slot) {             // the one that shows it, or null
    (void)this, (void)argc;
    const struct node *n = node_of(argv[0]);
    return object_of(ctx, n ? slot_of(n) : NULL);
}

FUNCTION(get_assigned) {         // what the page has put into a slot
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]), *root = n ? node_root(n) : NULL;
    LIST(struct node *) all = { 0 };
    if (root && root->state & IS_SHADOW) {
        slots_settle(root);
        for (struct node *c = root->after; c; c = c->after)
            if (c->slot == n)
                ADD(&all) = c;
    }
    const JSValue list = list_fixed(ctx, all.items, all.count);
    free(all.items);
    return list;
}

// Nobody outside of an inside gets to know what happens in there. For them, it's always the part around it.
static struct node *seen_from(struct node *n, const struct node *from) {
    for (struct node *root; (root = node_root(n))->state & IS_SHADOW && !node_contains(root, from);)
        n = root->parent;
    return n;
}

FUNCTION(get_seen) {
    (void)this, (void)argc;
    struct node *n = node_of(argv[0]), *from = node_of(argv[1]);
    return object_of(ctx, n && from ? seen_from(n, from) : n);
}

// Where an event goes, native.path(target, leavesInsides, relatedTarget): a list of parts, and if it comes through an inside,
// what each of them sees as the target and the related one.
FUNCTION(get_path) {
    (void)this;
    struct node *target = node_of(argv[0]), *related = argc > 2 ? node_of(argv[2]) : NULL, *root = target ? node_root(target) : NULL;
    const int leaves = argc > 1 && JS_ToBool(ctx, argv[1]);
    const JSValue result = JS_NewArray(ctx), lists[] = { JS_NewArray(ctx), page_insides ? JS_NewArray(ctx) : JS_UNDEFINED, page_insides ? JS_NewArray(ctx) : JS_UNDEFINED };
    int count = 0;
    for (struct node *n = target; n && !(related && related != target && seen_from(related, n) == n && seen_from(target, n) == n);) {
        JS_DefinePropertyValueUint32(ctx, lists[0], count, object_of(ctx, n), JS_PROP_C_W_E);
        if (page_insides) {
            JS_DefinePropertyValueUint32(ctx, lists[1], count, object_of(ctx, seen_from(target, n)), JS_PROP_C_W_E);
            JS_DefinePropertyValueUint32(ctx, lists[2], count, object_of(ctx, related ? seen_from(related, n) : NULL), JS_PROP_C_W_E);
        }
        count++;
        struct node *slot = slot_of(n);
        n = slot ? slot : n->state & IS_SHADOW ? leaves || n != root ? n->parent : NULL : n->kind == FRAGMENT ? NULL : n->parent;
    }
    for (int i = 0; i < 3; i++)
        JS_DefinePropertyValueUint32(ctx, result, i, lists[i], JS_PROP_C_W_E);
    return result;
}

const struct functions slot_functions[] = {
    FUNCTIONS("native", JS_CFUNC_DEF("attachShadow", 3, attach), JS_CFUNC_DEF("shadow", 1, get_shadow), JS_CFUNC_DEF("host", 1, get_host),
              JS_CFUNC_DEF("shadowWays", 1, get_ways), JS_CFUNC_DEF("takeOver", 1, take_over), JS_CFUNC_DEF("root", 2, get_root), JS_CFUNC_DEF("slotOf", 1, get_slot),
              JS_CFUNC_DEF("assigned", 1, get_assigned), JS_CFUNC_DEF("seenFrom", 2, get_seen), JS_CFUNC_DEF("path", 3, get_path), JS_CFUNC_DEF("listenToSlots", 1, listen), JS_CFUNC_DEF("tellSlots", 0, tell_slots)),
    { 0 }
};
