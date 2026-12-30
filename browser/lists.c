// The list that opens when someone clicks on a <select>. It lies above the page.
#include "script.h"
#include "../programs/calls.h"

#define EDGE     1
#define INSIDE   7               // how much room there is on both sides of the words
#define IN_GROUP 16              // how much further right they are in a group
#define LETTERS_TOGETHER TICKS_PER_SECOND  // letters that come faster than this are one word

static float row_high(void) { return list_row(now.list.select->box->style) + 5; }

// It's below the field, or above it if there's more room.
static struct area place_of_list(void) {
    const struct node *select = now.list.select;
    const struct style *s = select->box->style;
    const struct area field = outside_window(select->box);
    const struct dots v = paint_view;
    const float above = field.y - v.y, below = v.y + v.high - field.y - field.high, row = row_high();
    char text[1000];
    float wide = 0;
    int rows = 0;
    for (const struct node *o = NULL; (o = next_choice(select, o)); rows++)
        wide = max2(wide, text_width(s, text, option_label(o, text, sizeof text)) + (node_is(o->parent, W_optgroup) ? IN_GROUP : 0));
    const int is_above = rows * row + 2 * EDGE > below && above > below;
    const float fits = max2(1, floorf(((is_above ? above : below) - 2 * EDGE) / row)), high = min2(rows, fits) * row + 2 * EDGE;
    wide = min2(max2(field.wide, ceilf(wide) + 2 * INSIDE + 8), v.wide);
    return (struct area){ roundf(max2(v.x, min2(field.x, v.x + v.wide - wide))), roundf(is_above ? field.y - high : field.y + field.high), wide, high };
}

static float room_to_scroll(struct area a) {
    int rows = 0;
    for (const struct node *o = NULL; (o = next_choice(now.list.select, o));)
        rows++;
    return max2(0, rows * row_high() + 2 * EDGE - a.high);
}

static void show_marked(void) {
    const struct area a = place_of_list();
    const float row = row_high();
    float y = 0;
    for (const struct node *o = NULL; now.list.marked && (o = next_choice(now.list.select, o)) && o != now.list.marked;)
        y += row;
    now.list.scroll = max2(y + row + 2 * EDGE - a.high, min2(y, now.list.scroll));
    now.list.scroll = max2(0, min2(room_to_scroll(a), now.list.scroll));
}

void list_open(struct node *select) {
    now.list.select = select;
    now.list.marked = chosen_option(select);
    now.list.scroll = 0;
    show_marked();
}

void paint_open_list(void) {
    if (!now.list.select)
        return;
    const struct style *s = now.list.select->box->style;
    const struct area a = place_of_list();
    const float row = row_high(), more = room_to_scroll(a), up = letters_up(s), down = letters_down(s);
    float y = a.y + EDGE - now.list.scroll;
    char text[1000];
    draw_box(a, 0xff767676);
    const struct clip before = clip_to((struct area){ a.x + EDGE, a.y + EDGE, a.wide - 2 * EDGE, a.high - 2 * EDGE }, NULL);
    draw_box(a, 0xffffffff);
    for (const struct node *o = NULL; (o = next_choice(now.list.select, o)) && y < a.y + a.high; y += row) {
        const int is_marked = o == now.list.marked, is_title = node_is(o, W_optgroup);
        if (is_marked)
            draw_box((struct area){ a.x, y, a.wide, row }, 0xff1967d2);
        const size_t length = option_label(o, text, sizeof text);
        paint_letters(is_title && o->style ? o->style : s, text, length, a.x + EDGE + INSIDE + (node_is(o->parent, W_optgroup) ? IN_GROUP : 0),
                      y + floorf((row - up - down) / 2) + up, is_marked ? 0xffffffff : field_is_off(o) ? 0xff999999 : 0xff101010);
    }
    if (more > 0) {
        const float inside = a.high - 2 * EDGE - 4, size = max2(16, inside * a.high / (a.high + more));
        draw_round((struct area){ a.x + a.wide - 8, a.y + EDGE + 2 + now.list.scroll / more * (inside - size), 5, size },
                   (float[8]){ 2, 2, 2, 2, 2, 2, 2, 2 }, &(struct paint){ .color = 0x80808080, .alpha = 1 });
    }
    clip_back(before);
}

static int choose(struct node *select, struct node *option) {
    const int was_chosen = chosen_option(select) == option;
    for (struct node *o = select->first; o; o = node_next(o, select))
        o->state &= node_is(o, W_option) ? ~CHECKED : ~0;
    option->state |= CHECKED;
    const int result = USED | PAINT | page_text_changed(select);
    news |= result & (PAINT | PLACES);
    if (!was_chosen)
        scripts_hear("chosen", select, 0, 0, 0);
    return result;
}

static int can_choose(const struct node *option) { return node_is(option, W_option) && !field_is_off(option); }

static int starts_like(const struct node *option, const char *word) {
    char text[100];
    option_label(option, text, sizeof text);
    size_t i = 0;
    while (word[i] && small(text[i]) == small(word[i]))
        i++;
    return !word[i];
}

// Finds an option by its first letters. The same letter again and again goes through all that start with it.
static struct node *by_letters(const struct node *select, struct node *from, char letter) {
    static char word[40];
    static size_t length;
    static uint64_t last;
    if (page_time > last + LETTERS_TOGETHER || length == sizeof word - 1)
        length = 0;
    last = page_time;
    if (length != 1 || word[0] != letter)
        word[length++] = letter;
    word[length] = 0;
    struct node *first = NULL;
    int is_behind = !from;
    for (struct node *o = NULL; (o = next_choice(select, o)); is_behind |= o == from) {
        if (!can_choose(o) || !starts_like(o, word))
            continue;
        if (is_behind || (o == from && length > 1))
            return o;
        first = first ? first : o;
    }
    return first;
}

// The option that a key leads to, or NULL.
static struct node *by_key(const struct node *select, struct node *from, uint32_t key) {
    struct node *before = NULL, *last = NULL;
    int is_behind = !from;
    if (key > ' ' && key < 127)
        return by_letters(select, from, key);
    if (key != KEY_UP && key != KEY_DOWN && key != KEY_HOME && key != KEY_END && key != KEY_PAGE_UP && key != KEY_PAGE_DOWN)
        return NULL;
    for (struct node *o = NULL; (o = next_choice(select, o));) {
        if (o == from) {
            before = last;
            is_behind = 1;
        } else if (can_choose(o) && (key == KEY_HOME || key == KEY_PAGE_UP || (key == KEY_DOWN && is_behind))) {
            return o;
        }
        last = can_choose(o) ? o : last;
    }
    return key == KEY_UP ? before ? before : from : key == KEY_DOWN ? from : last;
}

int list_look_for(struct node *select, uint32_t key) {
    struct node *option = by_key(select, chosen_option(select), key);
    return option ? choose(select, option) : 0;
}

int list_key(uint32_t key) {
    struct node *select = now.list.select, *marked = now.list.marked;
    if (key == KEY_ESCAPE || key == '\n' || key == ' ' || key == '\t') {
        now.list.select = NULL;
        return key != KEY_ESCAPE && marked && can_choose(marked) ? choose(select, marked) : USED | PAINT;
    }
    struct node *option = by_key(select, marked, key);
    now.list.marked = option ? option : marked;
    show_marked();
    return USED | PAINT;
}

int list_mouse(uint32_t kind, float x, float y) {
    const struct area a = place_of_list();
    const int is_inside = x >= a.x && x < a.x + a.wide && y >= a.y && y < a.y + a.high;
    struct node *select = now.list.select, *option = NULL;
    if (!is_inside) {
        if (kind == KEY_MOVE)
            return USED;
        now.list.select = NULL;          // a click next to it only closes it
        return PAINT | (kind == KEY_CLICK ? USED : 0);
    }
    if (kind == KEY_WHEEL_UP || kind == KEY_WHEEL_DOWN)
        now.list.scroll = max2(0, min2(room_to_scroll(a), now.list.scroll + (kind == KEY_WHEEL_UP ? -3 : 3) * row_high()));
    float below = a.y + EDGE - now.list.scroll;
    while ((option = next_choice(select, option)) && y >= (below += row_high()))
        ;
    if (!option || !can_choose(option))
        return USED | PAINT;
    now.list.marked = option;
    if (kind != KEY_CLICK)
        return USED | PAINT;
    now.list.select = NULL;
    return choose(select, option);
}
