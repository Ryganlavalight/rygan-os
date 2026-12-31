// Everything that scripts do to a page goes through here, because a change has to reach whoever has to know about it: its styles
// and places, new scripts and style sheets that came with it, what the mouse and the keys are on, and other scripts that watch.
#include "script.h"

int is_watched;
static LIST(struct node *) new_scripts, came;

// Elements that a page has made itself, like <my-menu>. Each of them wants to know when it comes, goes or changes, once that's
// complete. js/watch.js does the rest.
static LIST(word) own_names;     // of all kinds of them
struct reaction { struct node *node; const char *function; };  // NULL if it has no class yet, because the page was too late
static LIST(struct reaction) reactions;

void changes_forget(void) { new_scripts.count = came.count = own_names.count = reactions.count = is_watched = 0; }
void change_define(word name) { ADD(&own_names) = name; }

static int needs_class(const struct node *n) {
    if (!own_names.count || n->kind != ELEMENT || n->space != HTML || n->state & IS_CUSTOM || (n->name < WORD_COUNT && !node_has(n, W_is)))
        return 0;
    size_t i = 0;
    while (i < own_names.count && own_names.items[i] != n->name)
        i++;
    return i < own_names.count;
}

static void react(struct node *n, const char *function) {
    if (n->state & IS_CUSTOM || needs_class(n))
        ADD(&reactions) = (struct reaction){ n, n->state & IS_CUSTOM ? function : NULL };
}

static void tell_elements(void) {
    while (reactions.count) {        // one of them can change others
        LIST(struct reaction) all = { reactions.items, reactions.count, reactions.room };
        reactions.items = NULL, reactions.count = reactions.room = 0;
        for (size_t i = 0; i < all.count; i++)
            script_tell(HOOK_custom, 2, (JSValue[]){ object_of(scripts, all.items[i].node),
                                                     all.items[i].function ? JS_NewString(scripts, all.items[i].function) : JS_UNDEFINED });
        free(all.items);
    }
}

void change_give_classes(struct node *top) {
    for (struct node *n = own_names.count ? top : NULL; n; n = node_next_whole(n, top))
        if (needs_class(n))
            react(n, NULL);
    tell_elements();
}

static int is_on_page(const struct node *n) { return node_top(n) == now.page.root; }

// It belongs to a <style> or is a <link>, so the rules change with it.
static int has_rules(const struct node *n) { return n->kind == ELEMENT && (n->name == W_style || n->name == W_link); }

void change_rules(struct node *top) {
    if (top->state & IS_SHADOW) {    // the next one who needs them gets new ones
        css_scope_leave(top->rules);
        top->rules = NULL;
    }
    news |= top->state & IS_SHADOW ? LOOKS : STYLES_TOO;
}

static void look_at(struct node *n) {  // what else changes when it comes or goes
    if (has_rules(n) || n->state & IS_SHADOW)
        change_rules(node_root(n));
    if (node_is(n, W_title))
        news |= TITLE;
}

static void enter(struct node *top) {
    for (struct node *n = top; n; n = node_next_whole(n, top)) {
        look_at(n);
        if (n->kind == ELEMENT && n->name == W_script)
            ADD(&new_scripts) = n;
        if (node_is(n, W_input) && n->state & CHECKED)
            field_joins(n);
        load_watch(n);
        react(n, "connectedCallback");
    }
}

// Nobody is left with a part that's gone.
static void leave(struct node *top) {
    if (now.left_at && node_contains(top, now.left_at))
        now.left_at = top->before ? top->before : top->parent;
    if (now.hovered && node_contains(top, now.hovered))
        now.hovered = shown_parent(top);
    if (now.focused && node_contains(top, now.focused)) {
        for (struct node *n = shown_parent(top); n; n = shown_parent(n)) {
            n->state &= ~FOCUS_IN;
            news |= n->state & FOCUS_IN_MATTERS ? LOOKS : 0;
        }
        now.focused = NULL;
    }
    if (now.list.select && node_contains(top, now.list.select))
        now.list.select = NULL;
    for (size_t i = 0; i < scrolled.count; i++)
        if (scrolled.items[i] && node_contains(top, scrolled.items[i]))
            scrolled.items[i--] = scrolled.items[--scrolled.count];
    for (struct node *n = top; n; n = node_next(n, top)) {
        look_at(n);
        react(n, "disconnectedCallback");
        if (is_slot(n) && node_root(n) == node_root(top))
            slot_left(n);
        n->state &= ~(HOVERED | FOCUSED | FOCUS_SEEN | FOCUS_IN);
        n->box = NULL;
        if (n->state & IS_ABOVE)
            page_raise(n, 0);
        style_forget(n);
    }
}

// Tells js/watch.js, for its MutationObserver.
static JSValue objects_from(struct node *from, const struct node *until) {  // a list, or undefined if nobody wants to know
    LIST(struct node *) all = { 0 };
    for (struct node *n = is_watched ? from : NULL; n && n != until; n = n->after)
        ADD(&all) = n;
    const JSValue list = is_watched ? list_fixed(scripts, all.items, all.count) : JS_UNDEFINED;
    free(all.items);
    return list;
}

static void tell(const char *kind, struct node *node, JSValue a, JSValue b, struct node *before, struct node *after) {
    if (is_watched)
        script_tell(HOOK_changed, 6, (JSValue[]){ JS_NewString(scripts, kind), object_of(scripts, node), a, b, object_of(scripts, before), object_of(scripts, after) });
}

// What the page itself brings while it's read, not a script.
static void note_new(struct node *n) { ADD(&came) = n; }
void changes_listen(int is_reading) { html_came = is_reading && is_watched ? note_new : NULL; }

void changes_tell_new(void) {
    for (size_t i = 0; i < came.count; i++) {
        struct node *n = came.items[i], *before = n->before && n->before->kind != FRAGMENT ? n->before : NULL;
        if (n->parent && n->parent->kind != FRAGMENT)
            tell("childList", n->parent, list_fixed(scripts, &n, 1), JS_UNDEFINED, before, NULL);
    }
    came.count = 0;
}

static void run_new_scripts(void) {
    while (new_scripts.count) {      // one of them can put others there
        LIST(struct node *) found = { new_scripts.items, new_scripts.count, new_scripts.room };
        new_scripts.items = NULL, new_scripts.count = new_scripts.room = 0;
        for (size_t i = 0; i < found.count; i++)
            script_found(found.items[i], 0);
        free(found.items);
    }
}

static void look_at_parent(struct node *parent) {
    struct node *select = node_is(parent, W_optgroup) ? parent->parent : parent;
    parent->state &= ~OWN_RULES;
    if (is_on_page(parent))
        look_at(parent);
    slots_look_at(parent);
    if (is_slot(parent))
        slot_filled(parent);
    if (parent == now.page.root || parent == now.page.html)
        page_find_parts(&now.page);
    if (node_is(select, W_select))
        choice_settle(select);
    if (node_is(parent, W_textarea) && parent->edit && !parent->edit->is_new)
        field_forget(parent);
    if (node_is(parent, W_script) && node_first(parent))  // it had nothing to run until now
        ADD(&new_scripts) = parent;
}

// Takes out everything from one part on up to another, and puts the new one there. A FRAGMENT stands for everything that's in it.
static void replace(struct node *parent, struct node *from, struct node *until, struct node *new) {
    if (new && new->state & IS_SHADOW) {  // it stays where it is, and only what's in it comes
        struct node *inside = node_make(FRAGMENT);
        while (new->first)
            change_put(inside, NULL, new->first);
        new = inside;
    } else if (new && new->parent) {
        from = from == new ? new->after : from;
        until = until == new ? new->after : until;
        change_take_out(new);
    }
    const int is_shown = is_on_page(parent);
    struct node *before = from ? from->before : parent->last;
    before = before && before->kind == FRAGMENT ? NULL : before;
    const JSValue removed = objects_from(from, until);
    for (struct node *n = from, *next; n != until; n = next) {
        next = n->after;
        if (is_shown)
            leave(n);
        node_take_out(n);
        if (!n->object)
            node_drop(n);
    }
    struct node *first = new && new->kind == FRAGMENT ? new->first : new;
    for (struct node *n = first, *next; n; n = next) {
        next = new->kind == FRAGMENT ? n->after : NULL;
        node_put(parent, until, n);
        if (is_shown)
            enter(n);
    }
    if (new && new->kind == FRAGMENT && !new->object)
        node_drop(new);
    news |= is_shown ? LOOKS : 0;
    look_at_parent(parent);
    if (first || from != until)
        tell("childList", parent, objects_from(first ? first : until, until), removed, before, until);
    else
        JS_FreeValue(scripts, removed);
    tell_elements();
    run_new_scripts();
}

void change_put(struct node *parent, struct node *before, struct node *node) { replace(parent, before, before, node); }
void change_take_out(struct node *node) { replace(node->parent, node, node->after, NULL); }
void change_place(struct node *old, struct node *new) { replace(old->parent, old, old->after, new); }
void change_inside(struct node *node, struct node *inside) { replace(node, node_first(node), NULL, inside); }

// What an attribute is good for besides the look of a part.
static void look_at_attribute(struct node *n, word name, const char *value) {
    if (node_is(n, W_input) && name == W_checked && !(n->state & TOUCHED))
        n->state = value ? n->state | CHECKED : n->state & ~CHECKED;
    if (node_is(n, W_option) && name == W_selected && !(n->state & TOUCHED)) {
        struct node *select = select_of(n);
        for (struct node *o = value && select && !node_has(select, W_multiple) ? select->first : NULL; o; o = node_next(o, select))
            o->state &= ~CHECKED;    // it takes the place of the one before
        n->state = value ? n->state | CHECKED : n->state & ~CHECKED;
    }
    struct node *select = node_is(n, W_option) && (name == W_selected || name == W_disabled) ? select_of(n) : node_is(n, W_select) && (name == W_multiple || name == W_size) ? n : NULL;
    if (select)
        choice_settle(select);
    if (name == W_value && n->edit && !n->edit->is_new)
        field_forget(n);
    if (name == W_open && node_is(n, W_details))
        script_tell(HOOK_details, 1, (JSValue[]){ object_of(scripts, n) });
    if (name == W_src || name == W_srcset || name == W_sizes || name == W_href || name == W_rel) {
        n->file = NULL;
        n->state &= ~LOADS;
        load_watch(n);
    }
    if (n->name == W_script && name == W_src && value)
        ADD(&new_scripts) = n;
}

static void tell_fields(struct node *top) {  // those that a page has made itself: whether they are switched off
    for (struct node *n = top; n; n = node_next_seen(n, top))
        if (n->state & IS_FIELD)
            script_tell(HOOK_custom, 3, (JSValue[]){ object_of(scripts, n), JS_NewString(scripts, "formDisabledCallback"), JS_NewBool(scripts, field_is_off(n)) });
}

void change_attribute(struct node *n, word name, const char *value, size_t length) {
    const struct attribute *a = node_attribute(n, name);
    const int is_new = a ? !value || a->length != length || memcmp(a->value, value, length) : value != NULL;
    const int is_custom = n->state & IS_CUSTOM, kind = field_kind(n);
    const JSValue old = (is_watched || is_custom) && a ? new_text(scripts, a->value, a->length) : JS_NULL;
    if (is_new) {
        node_set(n, name, value, length);
        style_attributes_changed(n);
        look_at_attribute(n, name, value);
        if (node_is(n, W_input) && name == W_type)
            field_turns(n, kind);
        if (is_on_page(n) && has_rules(n))
            change_rules(node_root(n));
        news |= is_on_page(n) ? LOOKS : 0;
        if (name == W_slot || is_slot(n))
            slots_look_at(name == W_slot && n->parent ? n->parent : n);
    }
    if (is_custom && (a || value))
        script_tell(HOOK_custom, 5, (JSValue[]){ object_of(scripts, n), JS_NewString(scripts, "attributeChangedCallback"), JS_NewString(scripts, word_text(name)),
                                                 JS_DupValue(scripts, old), value ? new_text(scripts, value, length) : JS_NULL });
    if (name == W_disabled && is_new && (node_is(n, W_fieldset) || n->state & IS_FIELD))
        tell_fields(n);
    if (is_watched && (a || value))
        tell("attributes", n, JS_NewString(scripts, node_proper_name(n, name)), old, NULL, NULL);
    else
        JS_FreeValue(scripts, old);
    run_new_scripts();
}

void change_text(struct node *n, const char *text, size_t length) {
    const JSValue old = is_watched ? new_text(scripts, n->text ? n->text : "", n->length) : JS_NULL;
    const int was_empty = !n->length;
    node_write(n, text, length);
    if (n->parent)
        look_at_parent(n->parent);
    if (n->kind == TEXT && is_on_page(n))
        news |= was_empty != !length ? LOOKS : PLACES;  // :empty counts texts, too
    tell("characterData", n, JS_UNDEFINED, old, NULL, NULL);
    run_new_scripts();
}
