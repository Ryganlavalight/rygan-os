// Which part of the page the mouse is on, which one gets the keys, and what a click or a key does there.
#include "script.h"
#include "../programs/calls.h"
#include <limits.h>
#include <strings.h>

uint64_t page_time;

// Gives a part with all in it new styles, because it has another state now.
static int restyle(struct node *top) {
    if (!top || !now.page.html->style)
        return 0;
    if (++now.restyle_count % 200 && top->kind == ELEMENT && shown_parent(top) && shown_parent(top)->style)
        style_again(top);
    else
        style_page(&now.page);  // the old styles only go away when all of them do
    return PLACES;
}

// Takes a state away from one part and everything around it, and gives it to another. Only those that have rules for it matter,
// with what's next to them and in them.
static int move_state(struct node *from, struct node *to, int state, int matters) {
    struct node *highest[2] = { 0 }, *both = to;
    for (; both && !(both->state & state); both = shown_parent(both)) {
        both->state |= state;
        highest[0] = both->state & matters ? both : highest[0];
    }
    for (struct node *n = from; n && n != both; n = shown_parent(n)) {
        n->state &= ~state;
        highest[1] = n->state & matters ? n : highest[1];
    }
    return restyle(highest[0] && highest[1] ? both : highest[0] ? shown_parent(highest[0]) : highest[1] ? shown_parent(highest[1]) : NULL);
}

int page_hover(struct node *on) {
    struct node *before = now.hovered;
    now.hovered = on;
    return on == before ? 0 : move_state(before, on, HOVERED, HOVER_MATTERS);
}

static int is_typed(const struct node *n) {
    const int kind = field_kind(n);
    return kind == TEXT_FIELD || kind == AREA_FIELD || (kind == DATE_FIELD && !strcasecmp(node_value(n, W_type), "date"));
}

static int is_link(const struct node *n) { return node_is(n, W_a) && node_has(n, W_href); }
static int is_summary(const struct node *n) { return node_is(n, W_summary) && node_is(n->parent, W_details); }

static int does_something(const struct node *n) {
    const int kind = field_kind(n);
    return (kind != NO_FIELD && kind != BAR_FIELD) || node_is(n, W_button) || is_link(n) || is_summary(n);
}

// With an open dialog, only what's in it can be used, and what's above that.
static int is_reachable(const struct node *n) {
    size_t first = page_above.count;
    while (first && !node_is(page_above.items[first - 1], W_dialog))
        first--;
    int is_in = !first;
    for (; n; n = shown_parent(n)) {
        if (n->kind == ELEMENT && node_has(n, W_inert))
            return 0;
        for (size_t i = first - 1; !is_in && i < page_above.count; i++)
            is_in = n == page_above.items[i];
    }
    return is_in;
}

static int gives_keys_away(const struct node *n) { return node_shadow(n) && node_shadow(n)->state & TAKES_KEYS; }

static int can_have_keys(const struct node *n) {
    return n->kind == ELEMENT && !gives_keys_away(n) && !field_is_off(n) && (does_something(n) || node_has(n, W_tabindex) || node_is(n, W_dialog)) && is_reachable(n);
}

int page_can_focus(struct node *n) {
    page_settle();
    return can_have_keys(n) && n->box && node_top(n) == now.page.root;
}

struct node *page_first_field(struct node *host) {
    struct node *shadow = gives_keys_away(host) ? node_shadow(host) : NULL;
    page_settle();
    if (shadow && now.focused && node_contains(shadow, now.focused))
        return now.focused;
    for (struct node *n = shadow; n; n = node_next_seen(n, shadow)) {
        struct node *found = can_have_keys(n) && n->box ? n : page_first_field(n);
        if (found)
            return found;
    }
    return NULL;
}

// A part that gives the keys to a field in its inside looks as if it had them itself. Returns the outermost one with a rule for that.
static struct node *mark_focus(struct node *n, uint32_t state) {
    struct node *top = NULL;
    for (int has_it = 1; n;) {
        n->state = has_it ? (n->state & ~(FOCUSED | FOCUS_SEEN)) | state : n->state;
        top = has_it && n->state & FOCUS_MATTERS ? n : top;
        const struct node *root = node_root(n);
        n = root->state & IS_SHADOW ? root->parent : NULL;
        has_it = root->state & TAKES_KEYS;
    }
    return top;
}

static int move_keys(struct node *n, int is_seen) {
    struct node *before = now.focused;
    const uint32_t new = n ? FOCUSED | (is_seen ? FOCUS_SEEN : 0) : 0;
    if (n == before && (!n || (n->state & (FOCUSED | FOCUS_SEEN)) == new))
        return 0;
    now.focused = n;
    now.left_at = n ? n : now.left_at;
    now.list.select = NULL;
    if (before)
        before->scroll_x = is_typed(before) ? 0 : before->scroll_x;
    struct node *old_top = mark_focus(before, 0), *new_top = mark_focus(n, new);
    int result = PAINT;
    if (old_top)
        result |= restyle(shown_parent(old_top));
    if (new_top && !(result & PLACES && shown_parent(old_top) == shown_parent(new_top)))
        result |= restyle(shown_parent(new_top));
    return result | move_state(before, n, FOCUS_IN, FOCUS_IN_MATTERS);
}

// Scripts get to know both sides of that. Any of them can send the keys somewhere else.
int page_focus(struct node *n, int is_seen) {
    struct node *before = now.focused;
    if (!scripts || n == before)
        return move_keys(n, is_seen);
    int result = before ? move_keys(NULL, 0) : 0;
    news |= result & (PAINT | PLACES);
    scripts_hear_both("blur", before, n);
    if (n && !now.focused && node_top(n) == now.page.root) {
        result |= move_keys(n, is_seen);
        news |= result & (PAINT | PLACES);
        scripts_hear_both("focus", n, before);
    }
    return result;
}

int page_start_focus(void) {
    for (struct node *n = now.page.root; n; n = shown_next(n, NULL))
        if (n->kind == ELEMENT && node_has(n, W_autofocus) && can_have_keys(n))
            return page_focus(n, 1);
    return 0;
}

static int check(struct node *n) {
    const int is_radio = field_kind(n) == RADIO_FIELD;
    if (is_radio && n->state & CHECKED)
        return USED;
    field_check(n, !(n->state & CHECKED));
    style_page(&now.page);
    return USED | PLACES;
}

static int use(struct node *n, float x, float y);

static int check_next(struct node *n, int back) {
    struct node *next = NULL, *edge = NULL;  // after the last one comes the first one
    int is_behind = 0;
    for (struct node *o = now.page.root; o; o = shown_next(o, NULL)) {
        is_behind |= o == n;
        if (o == n || !is_same_group(o, n) || !can_have_keys(o) || !o->box)
            continue;
        if (is_behind != back)
            next = next && !back ? next : o;
        else
            edge = edge && !back ? edge : o;
    }
    next = next ? next : edge;
    return next ? page_focus(next, 1) | use(next, paint_view.x, paint_view.y) : USED;
}

// When it's the turn of this part, or -1 if Tab leaves it out. Most have no number, and come last.
static int turn_of(const struct node *n) {
    const char *index = node_value(n, W_tabindex);
    const int number = index ? atoi(index) : node_is(n, W_dialog) ? -1 : 0;
    return number > 0 ? number : number < 0 ? -1 : INT_MAX;
}

static int has_turn(const struct node *n) {
    if (!can_have_keys(n) || !n->box || n->box->style->visibility != W_visible || turn_of(n) < 0)
        return 0;
    if (field_kind(n) == RADIO_FIELD && !(n->state & CHECKED))  // the arrow keys get you from one to the next
        for (const struct node *o = now.page.root; o; o = shown_next(o, NULL))
            if (o->state & CHECKED && is_same_group(o, n))
                return 0;
    return 1;
}

struct node *page_first_in(struct node *around, int is_any) {
    struct node *first = NULL;
    page_settle();
    for (struct node *n = shown_next(around, around); n; n = shown_next(n, around)) {
        const int can = can_have_keys(n) && n->box && n->box->style->visibility == W_visible;
        if (n->kind == ELEMENT && node_has(n, W_autofocus) && (can || gives_keys_away(n)))
            return n;
        first = is_any && !first && can ? n : first;
    }
    return first;
}

int page_tab(int back) {
    const struct node *from = now.focused ? now.focused : now.left_at;
    const int turn = now.focused && turn_of(from) > 0 ? turn_of(from) : from || back ? INT_MAX : 0;
    struct node *best = NULL;
    int best_turn = 0, is_behind = 0;
    for (struct node *n = now.page.root; n; n = shown_next(n, NULL)) {
        is_behind |= n == from;
        if (n == from || (from && is_same_group(from, n)) || !has_turn(n))
            continue;
        const int t = turn_of(n), is_wanted = t == turn ? is_behind != back : (t > turn) != back;
        if (is_wanted && (!best || (back ? t >= best_turn : t < best_turn)))
            best = n, best_turn = t;
    }
    const int result = page_focus(best, 1) | (best ? USED : 0);
    if (best && is_typed(best) && field_kind(best) != AREA_FIELD)
        edit_key(field_edit(best), KEY_ALL);
    return result;
}

float page_bring(struct node *n) {
    const struct box *b = n->box;
    if (!b)
        return 0;
    int is_pinned = b->is_pinned;
    for (const struct box *f = b->frame; f && !is_pinned; f = f->frame) {
        const struct area a = outside_window(b), inside = inside_window(f);
        float right, down;
        is_pinned = f->is_pinned;
        if (!box_clips(f) || !f->node || f->part)
            continue;
        scroll_room(f, &right, &down);
        const float by = min2(0, a.y - inside.y) + max2(0, a.y + a.high - inside.y - inside.high);
        f->node->scroll_y = max2(0, min2(down, f->node->scroll_y + by));
    }
    const struct area a = outside_window(b);
    const struct dots v = paint_view;
    const float high = min2(a.high, v.high);
    return is_pinned || (a.y >= v.y && a.y + high <= v.y + v.high) ? 0 : a.y + high / 2 - v.y - v.high / 2;
}

struct edit *page_typing(void) {
    struct node *n = now.focused;
    return n && n->box && is_typed(n) ? field_edit(n) : NULL;
}

// Some pages change as soon as a field isn't empty any more.
int page_text_changed(struct node *field) {
    const int was_empty = (field->state & IS_EMPTY) != 0, is_empty = field_is_empty(field) != 0;
    if (field->state & TEXT_MATTERS && field->edit && field->edit->was_wrong != field_is_wrong(field))
        return restyle(now.page.html);  // the form around it changes, too
    return field->state & TEXT_MATTERS && was_empty != is_empty ? restyle(shown_parent(field)) : 0;
}

static int has_typed(struct node *n, const char *change, const char *text, size_t length) {  // the change is NULL if only the cursor has moved
    field_follow(n);
    const int result = USED | FIELD | page_text_changed(n);
    news |= result & (FIELD | PLACES);
    if (change)
        scripts_hear_text("input", n, change, text, length);
    return result;
}

static int type(struct node *n, uint32_t key) {
    struct edit *e = field_edit(n);
    const int cuts = key == KEY_CUT;
    key = cuts ? KEY_DELETE : key;
    const uint32_t kind = key & ~KEY_SHIFT;
    const char *change = key >= ' ' && key < 127 ? "insertText" : key == '\n' ? "insertLineBreak" : key == '\b' ? "deleteContentBackward"
        : cuts ? "deleteByCut" : key == KEY_DELETE ? "deleteContentForward" : NULL;
    const char *type = node_value(n, W_type);
    const int is_letter = key >= ' ' && key < 127, is_edge = kind == KEY_HOME || kind == KEY_END;
    const int is_up_or_down = kind == KEY_UP || kind == KEY_DOWN, is_page = kind == KEY_PAGE_UP || kind == KEY_PAGE_DOWN;
    if (key == '\n' && !e->has_lines && !scripts)
        return USED | form_enter(n);
    if ((is_letter || key == '\n' || key == '\b' || key == KEY_DELETE) && node_has(n, W_readonly))
        return USED;
    if (is_letter && type && !strcasecmp(type, "number") && !strchr("0123456789.,-+eE", key))
        return USED;
    if (change && !scripts_hear_text("beforeinput", n, change, &(char){ key }, 1))
        return USED;
    if (!n->box)                 // a script has taken the field away
        return USED;
    if (key == '\n' && !e->has_lines) {
        scripts_hear("enter", n, 0, 0, 0);
        return USED;
    }
    e = field_edit(n);
    const size_t before = e->length;
    if (key == '\n')
        edit_put(e, "\n", 1);
    else if (e->has_lines && (is_up_or_down || is_edge || is_page))
        field_to_row(n, key);
    else if (is_up_or_down)
        edit_move(e, kind == KEY_UP ? 0 : e->length, key & KEY_SHIFT);
    else if (!edit_key(e, key))
        return 0;
    return has_typed(n, is_letter || e->length != before ? change : NULL, &(char){ key }, 1);
}

int page_paste(const char *text, size_t length) {
    struct node *n = now.focused;
    if (!page_typing() || node_has(n, W_readonly))
        return 0;
    if (!scripts_hear_text("beforeinput", n, "insertFromPaste", text, length) || !n->box)
        return USED;
    edit_put(field_edit(n), text, length);
    return has_typed(n, "insertFromPaste", text, length);
}

// A click on a line in a list that's always open.
static int pick(struct node *select, float y) {
    float below = inside_window(select->box).y - select->scroll_y;
    struct node *option = NULL;
    while ((option = next_choice(select, option)) && y >= (below += list_row(select->box->style)))
        ;
    if (!option || !node_is(option, W_option) || field_is_off(option))
        return USED;
    for (struct node *o = node_has(select, W_multiple) ? NULL : select->first; o; o = node_next(o, select))
        o->state &= o != option && node_is(o, W_option) ? ~CHECKED : ~0;
    option->state = node_has(select, W_multiple) ? option->state ^ CHECKED : option->state | CHECKED;
    news |= PAINT;
    scripts_hear("chosen", select, 0, 0, 0);
    return USED | PAINT | page_text_changed(select);
}

// Does what a part is there for, after a click on it or the Enter key.
static int use(struct node *n, float x, float y) {
    if (scripts && field_kind(n) != CHOICE_FIELD) {
        scripts_hear("click", n, x - paint_view.x, y - paint_view.y, 0);
        return USED;
    }
    if (is_link(n)) {
        now.link = node_value(n, W_href);
        now.form = NULL;
        return USED | LEAVES;
    }
    if (is_summary(n)) {
        node_set(n->parent, W_open, node_has(n->parent, W_open) ? NULL : "", 0);
        style_page(&now.page);
        return USED | PLACES;
    }
    if (is_submit(n))
        return USED | form_send(form_of(n), n, x, y);
    switch (field_kind(n)) {
    case CHECK_FIELD: case RADIO_FIELD:
        return check(n);
    case CHOICE_FIELD:
        list_open(n);
        return USED | PAINT;
    case LIST_FIELD:
        return pick(n, y);
    default:
        if (!is_reset(n) || !form_of(n))
            return field_is(n) ? USED : 0;
        form_reset(form_of(n));
        style_page(&now.page);
        return USED | PLACES;
    }
}

// The field that a label is for.
static struct node *labeled(struct node *label) {
    const char *name = node_value(label, W_for);
    struct node *n = name ? node_by_id(label, name, strlen(name)) : label->first;
    while (n && !name && !field_is(n) && field_kind(n) == NO_FIELD)
        n = node_next(n, label);
    return n && field_is(n) ? n : NULL;
}

int page_click(struct node *on, float x, float y) {
    for (struct node *n = on; n; n = shown_parent(n)) {
        struct node *target = node_is(n, W_label) ? labeled(n) : n;
        if (target && field_is_off(target))
            break;
        if (!target || !can_have_keys(target))
            continue;
        int result = page_focus(target, is_typed(target));
        if (is_typed(target) && target->box) {
            struct edit *e = field_edit(target);
            edit_move(e, n == target ? field_letter(n, x, y) : e->length, 0);
            field_follow(target);
            return result | USED | FIELD;
        }
        return result | use(target, x, y);
    }
    now.left_at = on;
    return page_focus(NULL, 0);
}

// For pages with scripts. What a click does comes when the button goes up again, see js/input.js.
int page_press(struct node *on, float x, float y) {
    if (!scripts_hear("down", on, x - paint_view.x, y - paint_view.y, 0))
        return USED;
    struct node *n = now.hovered;
    while (n && !can_have_keys(n) && !field_is_off(n))
        n = page_first_field(n) ? page_first_field(n) : shown_parent(n);
    if (n && !can_have_keys(n))
        return USED;
    now.left_at = n ? n : on;
    const int result = page_focus(n, n && is_typed(n));
    if (!n || !n->box || now.focused != n)
        return result;
    if (is_typed(n)) {
        edit_move(field_edit(n), field_letter(n, x, y), 0);
        field_follow(n);
        return result | USED | FIELD;
    }
    if (field_kind(n) == CHOICE_FIELD)
        list_open(n);
    if (field_kind(n) == LIST_FIELD)
        return result | pick(n, y);
    return result | PAINT | (field_is(n) || is_link(n) ? USED : 0);
}

int page_drag(float x, float y) {
    struct edit *e = page_typing();
    if (!e)
        return 0;
    edit_move(e, field_letter(now.focused, x, y), 1);
    field_follow(now.focused);
    return USED | FIELD;
}

// A button that's pressed with this key only does something once the key goes up again.
int page_is_pressed(uint32_t key) {
    const struct node *n = now.focused;
    const int kind = n ? field_kind(n) : NO_FIELD;
    return key == ' ' && n && does_something(n) && !is_link(n) && !is_typed(n) && kind != LIST_FIELD && kind != CHOICE_FIELD;
}

int page_key(uint32_t key) {
    struct node *n = now.focused;
    if (now.list.select)
        return list_key(key & ~KEY_SHIFT);
    if (!n || !n->box)
        return 0;
    if (is_typed(n))
        return type(n, key);
    const int kind = field_kind(n), is_back = key == KEY_UP || key == KEY_LEFT;
    if (kind == RADIO_FIELD && (is_back || key == KEY_DOWN || key == KEY_RIGHT))
        return check_next(n, is_back);
    if ((kind == CHECK_FIELD || kind == RADIO_FIELD) && key == '\n')
        return scripts ? scripts_hear("enter", n, 0, 0, 0), USED : USED | form_enter(n);
    if (kind == LIST_FIELD || (kind == CHOICE_FIELD && key != '\n' && key != ' '))
        return list_look_for(n, key);
    if (!does_something(n) || (key != '\n' && (key != ' ' || is_link(n))))
        return 0;
    return use(n, paint_view.x, paint_view.y);  // websites know from this place that it was a key
}
