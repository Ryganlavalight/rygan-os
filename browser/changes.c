// Everything that scripts do to a page goes through here, because a change has to reach whoever has to know about it: its styles
// and places, new scripts and style sheets that came with it, what the mouse and the keys are on, and other scripts that watch.
#include "script.h"

int is_watched;
static LIST(struct node *) came;
static LIST(JSValue) new_scripts;  // the objects, because one of them can take another one out before it runs
static int FLEETING is_moving;   // something is on its way from one place to another, so nobody hears of it yet

// Elements that a page has made itself, like <my-menu>. Each of them wants to know when it comes, goes or changes, once that's
// complete. js/watch.js does the rest.
static LIST(word) own_names;     // of all kinds of them
struct reaction { JSValue element; const char *function; };  // NULL if it has no class yet, because the page was too late
static LIST(struct reaction) reactions;

void changes_forget(void) { new_scripts.count = came.count = own_names.count = reactions.count = is_watched = svg_waits = 0; }
void change_wait(int more) { is_moving += more; }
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
        ADD(&reactions) = (struct reaction){ object_of(scripts, n), n->state & IS_CUSTOM ? function : NULL };
}

static void tell_elements(void) {
    while (reactions.count && !is_moving) {  // one of them can change others
        LIST(struct reaction) all = { reactions.items, reactions.count, reactions.room };
        reactions.items = NULL, reactions.count = reactions.room = 0;
        for (size_t i = 0; i < all.count; i++)
            script_tell(HOOK_custom, 2, (JSValue[]){ all.items[i].element,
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

// Small changes. Only what can look different gets a new style, the next time that someone wants to know. The way there is marked.
void change_looks(struct node *n, int stale) {
    if (!n || !is_on_page(n))
        return;
    if (n->kind == DOCUMENT)
        news |= LOOKS;
    if (n->kind == TEXT || n->kind == DOCUMENT) {
        news |= PLACES;
        return;
    }
    n = n->kind == FRAGMENT ? n->parent : n;
    n->stale |= stale;
    for (n = shown_parent(n); n && !(n->stale & STYLES_IN_IT); n = shown_parent(n))
        n->stale |= STYLES_IN_IT;
    news |= SOME_LOOKS;
}

static void look_around(struct node *n) {  // for :has(), from what's around a change
    for (n = css_uses(LIST_, W_has) ? n : NULL; n; n = n->parent) {
        if (n->asked & HAS_MATTERS)
            change_looks(n, ASKS_AGAIN);
        for (struct node *in = n->asked & NEXT_MATTERS ? n->first : NULL; in; in = in->after)
            if (in->asked & HAS_MATTERS)
                change_looks(in, ASKS_AGAIN);
    }
}

void change_name(struct node *n, int uses) {
    if (uses & NEIGHBORS && n->parent)
        change_looks(n->parent, ALL_STYLES);
    else if (uses & (ITSELF | INNER))
        change_looks(n, uses & INNER ? ALL_STYLES : ITS_STYLE);
    if (uses & OUTER)
        look_around(n->parent);
}

// Parts have come or gone between these two.
static void look_beside(struct node *parent, struct node *before, struct node *after) {
    int is_next = 1;
    for (struct node *n = after; n; n = n->after)
        if (n->kind == ELEMENT && (parent->asked & BEFORE_MATTERS || (is_next && parent->asked & ENDS_MATTER)))
            change_looks(n, ALL_STYLES), is_next = 0;
    is_next = 1;
    for (struct node *n = before; n; n = n->before)
        if (n->kind == ELEMENT && (parent->asked & AFTER_MATTERS || (is_next && parent->asked & ENDS_MATTER)))
            change_looks(n, ALL_STYLES), is_next = 0;
}

static int states_of(const word *names) {
    int uses = 0;
    for (; *names; names++)
        uses |= css_uses(STATE, *names);
    return uses;
}

static const word checks[] = { W_checked, W_indeterminate, W_valid, W_invalid, W_user_valid, W_user_invalid, 0 };  // they also change other fields, and the form

// Whether nothing in there can be seen, so nothing there needs a place. In drawings, others can show it.
static int is_hidden(const struct node *n) {
    while (n && !n->style)
        n = shown_parent(n);
    return n && n->style->display == W_none && n->space != SVG;
}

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
            ADD(&new_scripts) = object_of(scripts, n);
        now.wants_keys |= n->kind == ELEMENT && !now.had_first && node_has(n, W_autofocus);
        if ((svg_waits && n->space == SVG && n->id) || (field_is(n) && states_of(checks) & ~ITSELF))
            news |= LOOKS;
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
            change_name(n, n->state & FOCUS_IN_MATTERS ? css_uses(STATE, W_focus_within) : 0);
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
        news |= field_is(n) && states_of(checks) & ~ITSELF ? LOOKS : 0;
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
    while (new_scripts.count && !is_moving) {  // one of them can put others there
        LIST(JSValue) found = { new_scripts.items, new_scripts.count, new_scripts.room };
        new_scripts.items = NULL, new_scripts.count = new_scripts.room = 0;
        for (size_t i = 0; i < found.count; i++) {
            script_found(node_of(found.items[i]), 0);
            JS_FreeValue(scripts, found.items[i]);
        }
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
    if (parent == now.page.root || parent == now.page.html) {
        page_find_parts(&now.page);
        news |= LOOKS;
    }
    if (node_is(select, W_select)) {
        choice_settle(select);
        change_name(select, css_uses(STATE, W_checked) ? INNER : 0);
    }
    if (node_is(parent, W_textarea) && parent->edit && !parent->edit->is_new)
        field_forget(parent);
    if (node_is(parent, W_script) && node_first(parent))  // it had nothing to run until now
        ADD(&new_scripts) = object_of(scripts, parent);
}

// Takes out everything from one part on up to another, and puts the new one there. A FRAGMENT stands for everything that's in it.
static void replace(struct node *parent, struct node *from, struct node *until, struct node *new) {
    is_moving++;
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
    is_moving--;
    const int is_shown = is_on_page(parent);
    struct node *before = from ? from->before : parent->last;
    before = before && before->kind == FRAGMENT ? NULL : before;
    const JSValue removed = objects_from(from, until);
    int has_elements = 0;
    for (struct node *n = from, *next; n != until; n = next) {
        next = n->after;
        has_elements |= n->kind == ELEMENT;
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
        has_elements |= n->kind == ELEMENT;
        if (is_shown)
            enter(n);
        if (n->kind == ELEMENT)
            change_looks(n, ALL_STYLES);
    }
    if (new && new->kind == FRAGMENT && !new->object)
        node_drop(new);
    if (is_shown) {
        if (has_elements && parent->asked & (BEFORE_MATTERS | AFTER_MATTERS | ENDS_MATTER))
            look_beside(parent, before, until);
        if (parent->asked & EMPTY_MATTERS)
            change_name(parent, css_uses(STATE, W_empty));
        look_around(parent);
        if (node_is(parent, W_details))  // the first <summary> stays when it's closed
            change_looks(parent, ALL_STYLES);
        news |= is_hidden(parent) ? 0 : PLACES;
    }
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
        ADD(&new_scripts) = object_of(scripts, n);
}

// Attributes that a state of a part can go by, and those that only rules and scripts look at. So are all that the browser doesn't know.
static const word for_states[] = { W_href, W_checked, W_selected, W_disabled, W_readonly, W_required, W_type, W_value, W_min, W_max, W_step, W_pattern, 
    W_maxlength, W_placeholder, W_open, W_lang, W_dir, W_multiple, W_name, W_form, 0 };
static const word only_for_rules[] = { W_class, W_style, W_id, W_title, W_tabindex, W_target, W_rel, W_name, W_for, W_part, W_exportparts, W_slot, W_hidden, 0 };
static const word states[] = { W_link, W_any_link, W__webkit_any_link, W_visited, W_enabled, W_disabled, W_read_only, W_read_write, W_required, W_optional, W_placeholder_shown,
    W_open, W_lang, W_dir, 0 };

static int is_in(const word *list, word name) {
    while (*list && *list != name)
        list++;
    return *list != 0;
}

static int uses_of_others(int kind, const word *names, size_t count, const word *others, size_t other_count) {  // the names that aren't in the other list
    int uses = 0;
    for (size_t i = 0; i < count; i++) {
        size_t known = 0;
        while (known < other_count && others[known] != names[i])
            known++;
        uses |= known == other_count ? css_uses(kind, names[i]) : 0;
    }
    return uses;
}

// Who looks different because of an attribute. For classes and an id, only those count that it didn't have before, or doesn't have now.
static void look_for_attribute(struct node *n, word name, const word *before, size_t count) {
    const int kind = name == W_id ? ID : CLASS;
    const word *now_there = name == W_id ? &n->id : n->classes;
    const size_t now_count = name == W_id ? 1 : name == W_class ? n->class_count : 0;
    int uses = css_uses(ATTRIBUTE, name) | uses_of_others(kind, before, count, now_there, now_count) | uses_of_others(kind, now_there, now_count, before, count);
    uses |= name == W_id ? css_uses(STATE, W_target) : 0;
    if (n->space == SVG && n->name == W_use && n->first && n->first->state & IS_COPY && (name == W_href || !strcmp(word_text(name), "xlink:href"))) {
        struct node *copy = n->first;  // it shows something else now
        node_take_out(copy);
        node_drop(copy);
        uses |= INNER;
    }
    const int is_known = name < WORD_COUNT && !is_in(only_for_rules, name);
    if (is_in(for_states, name) || !strcmp(word_text(name), "xml:lang")) {
        uses |= states_of(states) | states_of(checks) | INNER;
        news |= states_of(checks) & ~ITSELF ? LOOKS : 0;
    }
    if (is_known || name == W_style || name == W_part)
        uses |= n->name == W_table || n->name == W_body ? INNER : ITSELF;
    if (name == W_exportparts)
        uses |= INNER;
    change_name(n, uses);
    if (is_known || uses & SHOWN || n->space == SVG)
        news |= is_on_page(n) ? PLACES : 0;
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
        LIST(word) names = { 0 };    // before the change
        for (int i = 0; name == W_class && i < n->class_count; i++)
            ADD(&names) = n->classes[i];
        if (name == W_id)
            ADD(&names) = n->id;
        node_set(n, name, value, length);
        style_attributes_changed(n);
        look_at_attribute(n, name, value);
        look_for_attribute(n, name, names.items, names.count);
        free(names.items);
        if (node_is(n, W_input) && name == W_type)
            field_turns(n, kind);
        if (is_on_page(n) && has_rules(n))
            change_rules(node_root(n));
        if (name == W_slot || is_slot(n)) {
            slots_look_at(name == W_slot && n->parent ? n->parent : n);
            news |= is_on_page(n) ? PLACES : 0;
        }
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
    if (n->kind == TEXT && n->parent && is_on_page(n)) {
        if (was_empty != !length && n->parent->asked & EMPTY_MATTERS)
            change_name(n->parent, css_uses(STATE, W_empty));
        if (was_empty != !length)
            look_around(n->parent);
        news |= is_hidden(n->parent) ? 0 : PLACES;
    }
    tell("characterData", n, JS_UNDEFINED, old, NULL, NULL);
    run_new_scripts();
}
