// Selecting text with the mouse. The boxes with lines of text have numbers, in the order of the page, and so do their letters.
#include "paint.h"

struct spot { uint32_t box, letter; };
static struct spot start, end;   // where someone began to select, and where the mouse is now

static int is_off(const struct piece *p) { return p->box->style->user_select == W_none; }

// Finds the letter in this box that's closest to a place in the window. A line at the same height always beats one that isn't.
static void look_in(const struct box *b, float x, float y, struct spot *best, float *distance) {
    const struct lines *lines = b->has_lines && b->style->visibility == W_visible ? b->lines : NULL;
    const struct move move = lines ? move_inside(b) : (struct move){ 0 };
    for (size_t i = 0; lines && i < lines->piece_count; i++) {
        const struct piece *p = &lines->pieces[i];
        const float left = b->page_x + move.x + p->x, top = b->page_y + move.y + p->y;
        const float to_side = max2(0, max2(left - x, x - left - p->w)), up_or_down = max2(0, max2(top - y, y - top - p->h));
        if (p->box->kind != TEXT_BOX || !p->length || is_off(p) || up_or_down * 1000 + to_side >= *distance)
            continue;
        *distance = up_or_down * 1000 + to_side;
        const char *text = lines->text + p->start;
        struct letters l = { .at = text, .end = text + p->length, .style = p->box->style, .stretch = p->stretch };
        uint32_t letter = 0;
        while (next_letter(&l) && x > left + l.x + l.wide / 2)
            letter = l.at - text;
        *best = (struct spot){ b->number, p->start + letter };
    }
    for (const struct box *c = b->first; c; c = c->next)
        look_in(c, x, y, best, distance);
}

static struct spot spot_at(const struct node *on, float x, float y) {
    struct spot best = { 0 };
    float distance = INFINITY;
    for (; on && distance == INFINITY; on = shown_parent(on))
        if (on->box)
            look_in(on->box, x, y, &best, &distance);
    return best;
}

// Marks everything in this part of the page
static void select_inside(const struct node *n) {
    int is_first = 1;
    for (uint32_t i = 0; i < page_texts.count; i++) {
        const struct lines *lines = page_texts.items[i]->lines;
        for (const struct piece *p = lines->pieces; p < lines->pieces + lines->piece_count; p++) {
            const struct node *at = p->box->node;
            while (at && at != n)
                at = shown_parent(at);
            if (!at || p->box->kind != TEXT_BOX)
                continue;
            if (is_first)
                start = (struct spot){ i, p->start };
            is_first = 0;
            end = (struct spot){ i, p->start + p->length };
        }
    }
}

// The page decides what can be marked (user-select): nothing, for example the names of icons that someone moves around, or only all of it.
// shortcut: moving the mouse from elsewhere into a part like that marks only some of it, until a page needs more.
int select_start(struct node *on, float x, float y) {
    if (on && on->style && on->style->user_select == W_none)
        return 0;
    start = end = spot_at(on, x, y);
    if (!on || !on->style || on->style->user_select != W_all)
        return 1;
    while (shown_parent(on) && shown_parent(on)->style && shown_parent(on)->style->user_select == W_all)
        on = shown_parent(on);
    select_inside(on);
    return 0;
}

void select_go_on(struct node *on, float x, float y) {
    if (!on || !on->style || on->style->user_select != W_none)
        end = spot_at(on, x, y);
}

void select_all(void) {
    start = (struct spot){ 0 };
    end = (struct spot){ -1, 0 };
}

void select_nothing(void) {
    start = end = (struct spot){ 0 };
}

int select_in(const struct box *b, uint32_t first, uint32_t length, uint32_t *from, uint32_t *to) {
    const int is_back = end.box < start.box || (end.box == start.box && end.letter < start.letter);
    const struct spot a = is_back ? end : start, z = is_back ? start : end;
    if (b->number < a.box || b->number > z.box)
        return 0;
    *from = b->number == a.box && a.letter > first ? a.letter : first;
    *to = b->number == z.box && z.letter < first + length ? z.letter : first + length;
    return *from < *to;
}

size_t select_copy(char *to, size_t room) {
    size_t length = 0;
    const struct box *last = NULL;
    for (size_t i = 0; i < page_texts.count; i++) {
        const struct box *b = page_texts.items[i];
        uint32_t from, until;
        if (!select_in(b, 0, b->lines->length, &from, &until))
            continue;
        const size_t before = length;
        // Cells of a table and the like are next to each other. Everything else gets a line of its own.
        if (last && length + 1 < room)
            to[length++] = b->page_y < last->page_y + last->h && b->page_x >= last->page_x + last->w ? '\t' : '\n';
        const size_t began = length;
        const struct piece *p = b->lines->pieces, *const last_piece = p + b->lines->piece_count;
        int was_off = 0;         // what comes before this letter can't be marked
        for (const char *text = b->lines->text, *at = text + from, *end_of_text = text + until; at < end_of_text && length + 4 < room;) {
            for (; p < last_piece && (p->box->kind != TEXT_BOX || text + p->start + p->length <= at); p++)
                was_off = p->box->kind == TEXT_BOX ? is_off(p) : was_off;
            if (p < last_piece && text + p->start <= at && is_off(p)) {
                at = text + p->start + p->length;
                continue;
            }
            if (*at == '\n' && was_off && (p == last_piece || is_off(p))) {
                at++;
                continue;
            }
            const uint32_t c = read_utf8(&at, end_of_text);
            if (c == 0xa0)
                to[length++] = ' ';
            else if (c != 0xad && c != 0x200b && c != 0x2060 && c != 0xfeff)  // these can't be seen
                length += write_utf8(to + length, c);
        }
        if (length > began)
            last = b;
        else
            length = before;
    }
    if (room)
        to[length] = 0;
    return length;
}
