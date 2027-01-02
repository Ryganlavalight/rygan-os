// Chat with other RYGANs in your home, send files and play four in a row.
#include "rygan.h"

#define LIST     18                // how wide the list of RYGANs is
#define TEXT     (LIST + 1)        // where the messages are
#define WIDE     36
#define BOARD    (TEXT + WIDE + 2) // where the game is
#define COLUMNS  7                 // of the game
#define ROWS     6
#define SQUARE   4                 // how wide one of its places is
#define ALL_WIDE (BOARD + COLUMNS * SQUARE)
#define HIGH     25
#define LINES    (HIGH - 5)        // so many lines of messages fit
#define KEPT     200               // messages
#define LINE     (WIDE * 4 + 1)    // bytes, because a character can have up to 4
#define MOST     (MESSAGE_ROOM - 8)  // for what you type

enum { PICK = 0x80, SEND = 0xa0, PLAY, GET, DROP = 0xb0 };  // what the buttons do

static struct rygan rygans[RYGANS];
static struct friend {             // in the same places as in that list
    uint32_t address;              // of the one that the rest is about
    int has_news, plays;
    char moves[COLUMNS * ROWS + 1];  // the columns from both, one after the other, like "3342"
    int is_mine;                   // whether the last move came from here. Without any, that's who wanted to play
    int column;                    // the one that the arrow keys have chosen
    uint64_t offer;                // the number of the message about a file that nobody has taken yet, or 0
    char offer_text[MESSAGE_ROOM];
} friends[RYGANS];
static struct message kept[KEPT];
static uint64_t heard;             // so many messages came in
static int now;                    // the place of the one that you're talking to, or 0
static char typed[MOST + 1];
static int length;

static int starts(const char *text, const char *start) {
    while (*start)
        if (*text++ != *start++)
            return 0;
    return 1;
}

static int is_same(const char *a, const char *b) {
    return starts(a, b) && length_of(a) == length_of(b);
}

static char *add(char *to, const char *text) {
    while (*text)
        *to++ = *text++;
    *to = 0;
    return to;
}

// Puts the moves on a board: 1 for the one who made the first move, 2 for the other one, and 0 where nothing is. Returns 0 if
// they break the rules.
static int set_up(const char *moves, char board[ROWS][COLUMNS]) {
    for (int i = 0; i < ROWS * COLUMNS; i++)
        board[i / COLUMNS][i % COLUMNS] = 0;
    for (int i = 0; moves[i]; i++) {
        const int column = moves[i] - '1';
        int row = ROWS - 1;
        if (i == ROWS * COLUMNS || column < 0 || column >= COLUMNS)
            return 0;
        while (row >= 0 && board[row][column])
            row--;
        if (row < 0)
            return 0;
        board[row][column] = 1 + i % 2;
    }
    return 1;
}

static int is_won(char board[ROWS][COLUMNS]) {
    static const int ways[][2] = { { 0, 1 }, { 1, 0 }, { 1, 1 }, { 1, -1 } };
    for (int i = 0; i < ROWS * COLUMNS * 4; i++) {
        const int *way = ways[i % 4];
        int row = i / 4 / COLUMNS, column = i / 4 % COLUMNS, count = 0;
        const char who = board[row][column];
        for (; who && row < ROWS && column >= 0 && column < COLUMNS && board[row][column] == who; row += way[0], column += way[1])
            count++;
        if (count >= 4)
            return 1;
    }
    return 0;
}

// Whether the same moves are at the start of both texts.
static int is_same_start(const char *a, const char *b, int count) {
    while (count > 0 && *a == *b)
        a++, b++, count--;
    return count <= 0;
}

// A message about the game has all moves so far, so it doesn't matter if one before it got lost, or comes twice. An empty one starts a
// new game. Who gets it makes the first move.
static void take_moves(struct friend *f, const char *moves, int is_mine) {
    char board[ROWS][COLUMNS];
    const int count = length_of(moves), before = length_of(f->moves);
    if (count) {
        const int is_again = is_mine == f->is_mine && count == before;
        if (!f->plays || (!is_again && (is_mine == f->is_mine || count != before + 1)) || !is_same_start(moves, f->moves, count - 1))
            return;
        set_up(f->moves, board);
        if ((!is_again && is_won(board)) || !set_up(moves, board))
            return;
    }
    f->plays = 1;
    f->is_mine = is_mine;
    add(f->moves, moves);
}

static struct friend *friend_at(uint32_t address) {
    for (int i = 1; i < RYGANS; i++)
        if (address && friends[i].address == address)
            return &friends[i];
    return 0;
}

static void tell(const char *what, const char *text) {
    char all[MESSAGE_ROOM];
    const int size = add(add(all, what), text) - all;
    ask(ASK_TELL, rygans[now].address, (uint64_t)all, size, 0);
}

static void drop(int column) {
    struct friend *f = &friends[now];
    char board[ROWS][COLUMNS], moves[COLUMNS * ROWS + 2];
    if (!f->plays || f->is_mine || !set_up(f->moves, board) || is_won(board) || board[0][column])
        return;
    char *end = add(moves, f->moves);
    *end++ = '1' + column;
    *end = 0;
    tell("game ", moves);
}

// Gets new messages. Returns whether there were any.
static int listen(void) {
    static struct message m;
    int news = 0;
    for (; ask(ASK_HEAR, (uint64_t)&m, m.number + 1, 0, 0); news = 1) {
        kept[heard++ % KEPT] = m;
        struct friend *f = friend_at(m.address);
        if (!f)
            continue;
        if (m.kind != FROM_RYGAN && (is_same(m.text, "game") || starts(m.text, "game ")))
            take_moves(f, m.text + (m.text[4] ? 5 : 4), m.kind == FROM_ME);
        if (m.kind == FROM_THEM && starts(m.text, "file ")) {
            f->offer = m.number;
            add(f->offer_text, m.text);
        }
        if (m.kind == FROM_THEM) {
            f->has_news = f != &friends[now];
            now = now ? now : f - friends;
        }
    }
    return news;
}

// Finds out who is there. Returns whether that has changed.
static int look_around(void) {
    static struct rygan old[RYGANS];
    int changed = 0;
    ask(ASK_RYGANS, (uint64_t)rygans, 0, 0, 0);
    for (size_t i = 0; i < sizeof rygans; i++) {
        changed |= ((char *)rygans)[i] != ((char *)old)[i];
        ((char *)old)[i] = ((char *)rygans)[i];
    }
    for (int i = 1; i < RYGANS; i++) {
        if (friends[i].address != rygans[i].address) {  // someone new has this place now
            for (size_t j = 0; j < sizeof *friends; j++)
                ((char *)&friends[i])[j] = 0;
            now = now == i ? 0 : now;
        }
        friends[i].address = rygans[i].address;
        now = !now && rygans[i].is_here ? i : now;
    }
    return changed;
}

static int bytes_of(char c) {
    return (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
}

// How many bytes of a text fit in a line. It ends after a word if it can.
static int fitting(const char *text, int wide) {
    int at = 0, word = 0;
    for (int count = 0; text[at] && count < wide; count++) {
        for (int i = bytes_of(text[at]); i && text[at]; i--)
            at++;
        word = text[at] == ' ' ? at : word;
    }
    return text[at] && word ? word : at;
}

static char lines[LINES][LINE];    // the last ones
static uint32_t colors[LINES];
static int line_count;

static void add_lines(const char *text, uint32_t color) {
    while (*text) {
        const int size = fitting(text, WIDE);
        char *to = lines[line_count % LINES];
        for (int i = 0; i < size; i++)
            *to++ = text[i];
        *to = 0;
        colors[line_count++ % LINES] = color;
        text += size;
        while (*text == ' ')
            text++;
    }
}

// Writes something like "photo.png (12 KB)" for a message like "file 3 12000 photo.png".
static void name_file(char *to, const char *text) {
    uint64_t size = 0;
    for (text += 5; *text && *text != ' '; text++)
        ;
    for (text += *text == ' '; *text >= '0' && *text <= '9' && size < 1ull << 50; text++)
        size = size * 10 + *text - '0';
    to = add(add(to, text + (*text == ' ')), " (");
    size = (size + 1023) / 1024;
    char number[21], *start = number + 20;
    *start = 0;
    do
        *--start = '0' + size % 10;
    while (size /= 10);
    add(add(to, start), " KB)");
}

static void draw_messages(void) {
    static char text[MESSAGE_ROOM + RYGAN_NAME + 40];
    line_count = 0;
    for (uint64_t i = heard < KEPT ? 0 : heard - KEPT; i < heard; i++) {
        const struct message *m = &kept[i % KEPT];
        if (m->address != rygans[now].address)
            continue;
        char *end = add(add(text, m->kind == FROM_ME ? "You" : rygans[now].name), ": ");
        if (m->kind == FROM_RYGAN)
            add_lines(m->text, DIM);
        else if (starts(m->text, "chat ")) {
            add(end, m->text + 5);
            add_lines(text, m->kind == FROM_ME ? LIT : WHITE);
        } else if (starts(m->text, "file ")) {
            name_file(end, m->text);
            add_lines(text, CYAN);
        } else if (is_same(m->text, "game")) {
            add(end - 2, " started a new game.");
            add_lines(text, YELLOW);
        }
    }
    for (int i = 0; i < LINES && i < line_count; i++) {
        const int line = (line_count < LINES ? 0 : line_count - LINES) + i;
        put_text(TEXT, 2 + i, lines[line % LINES], colors[line % LINES], BLACK);
    }
}

static int letters(const char *text) {
    int count = 0;
    for (; *text; text++)
        count += (*text & 0xc0) != 0x80;  // the other bytes belong to a character like é
    return count;
}

static void draw_typed(void) {
    int from = 0;
    while (letters(typed + from) > WIDE - 3)  // the end is always there to see
        from += bytes_of(typed[from]);
    fill(TEXT, HIGH - 1, WIDE, 1, 0x222222);
    put_text(TEXT, HIGH - 1, "> ", LIT, 0x222222);
    put_text(TEXT + 2, HIGH - 1, typed + from, WHITE, 0x222222);
    put_text(TEXT + 2 + letters(typed + from), HIGH - 1, "_", LIT, 0x222222);
}

static void draw_list(void) {
    fill(0, 0, LIST, HIGH, 0x111111);
    put_text(1, 0, "RYGANs at home", DIM, 0x111111);
    int row = 2;
    for (int i = 1; i < RYGANS; i++) {
        if (!rygans[i].address)
            continue;
        char name[RYGAN_NAME + 2], *end = add(name, friends[i].has_news ? "*" : "");
        for (int j = 0, size = fitting(rygans[i].name, LIST - 2); j < size; j++)
            *end++ = rygans[i].name[j];
        *end = 0;
        button(0, row, LIST, 1, name, PICK + i, i == now ? GREEN : rygans[i].is_here ? DARK : 0x222222);
        row++;
    }
    put_text(1, HIGH - 2, "You are", DIM, 0x111111);
    put_text(1, HIGH - 1, rygans[0].name, WHITE, 0x111111);
}

static void draw_game(void) {
    struct friend *f = &friends[now];
    char board[ROWS][COLUMNS], text[RYGAN_NAME + 20];
    const int count = length_of(f->moves), has_moved = count % 2 ? 1 : 2;  // the one with this number made the last move
    set_up(f->moves, board);
    const int won = is_won(board), goes_on = f->plays && !won && count < ROWS * COLUMNS, is_yours = goes_on && !f->is_mine;
    put_text(BOARD, 0, "Four in a row", WHITE, BLACK);
    for (int i = 0; i < ROWS * COLUMNS; i++) {
        const int row = i / COLUMNS, column = i % COLUMNS, who = board[row][column];
        const int left = BOARD + column * SQUARE, top = 5 + row * 2;
        const uint32_t behind = is_yours && column == f->column ? 0x223366 : 0x112244;
        const uint32_t color = !who ? BLACK : (who == has_moved) == f->is_mine ? LIT : RED;
        put_text(left, top, " ▄▄ ", color, behind);
        put_text(left, top + 1, " ▀▀ ", color, behind);
    }
    if (!f->plays) {
        put_text(BOARD, 2, "Play starts a game.", DIM, BLACK);
        return;
    }
    if (won)
        add(text, f->is_mine ? "You won!" : "You lost this one.");
    else if (!goes_on)
        add(text, "Nobody won.");
    else if (is_yours)
        add(text, "Your turn. Click a column.");
    else
        add(add(add(text, "Wait for "), rygans[now].name), ".");
    put_text(BOARD, 2, text, won && f->is_mine ? LIT : is_yours ? YELLOW : WHITE, BLACK);
    for (int column = 0; is_yours && column < COLUMNS; column++) {
        char number[] = { ' ', '1' + column, 0 };
        button(BOARD + column * SQUARE, 4, SQUARE, 1, number, DROP + column, column == f->column ? 0x335599 : 0x223366);
    }
    put_text(BOARD, 18, "You", LIT, BLACK);
    put_text(BOARD + 5, 18, rygans[now].name, RED, BLACK);
}

static void draw(void) {
    clear();
    draw_list();
    if (!now) {
        put_text(TEXT + 1, 2, "RYGAN looks for others in your home.", WHITE, BLACK);
        put_text(TEXT + 1, 4, "Start another one, and it shows up here after a few seconds.", DIM, BLACK);
        return;
    }
    put_text(TEXT, 0, rygans[now].name, WHITE, BLACK);
    if (!rygans[now].is_here)
        put_text(TEXT + letters(rygans[now].name) + 1, 0, "isn't here", DIM, BLACK);
    draw_messages();
    if (friends[now].offer) {
        char text[MESSAGE_ROOM + 20];
        name_file(add(text, "Get "), friends[now].offer_text);
        text[fitting(text, WIDE)] = 0;
        button(TEXT, HIGH - 2, WIDE, 1, text, (char)GET, BLUE);
    }
    draw_typed();
    draw_game();
    button(BOARD, HIGH - 3, 13, 3, "Send a file", (char)SEND, DARK);
    button(BOARD + 15, HIGH - 3, 13, 3, friends[now].plays ? "New game" : "Play", (char)PLAY, GREEN);
}

static void do_it(int what) {
    struct friend *f = &friends[now];
    if (what == SEND)
        ask(ASK_OFFER, rygans[now].address, 0, 0, 0);
    if (what == PLAY)
        tell("game", "");
    if (what == GET && f->offer && ask(ASK_TAKE, f->offer, 0, 0, 0))
        f->offer = 0;
}

// Enter: what you typed goes out, or it's the name of a button for those who don't have a hand on the mouse.
static void enter(void) {
    if (is_same(typed, "/send"))
        do_it(SEND);
    else if (is_same(typed, "/play"))
        do_it(PLAY);
    else if (is_same(typed, "/get"))
        do_it(GET);
    else if (length)
        tell("chat ", typed);
    typed[length = 0] = 0;
}

static void pick(int place) {
    now = place;
    friends[now].has_news = 0;
}

static void press(char key, int is_button) {
    const int what = is_button ? (uint8_t)key : 0;
    struct friend *f = &friends[now];
    if (what > PICK && what < PICK + RYGANS) {
        pick(what - PICK);
    } else if (key == KEY_UP || key == KEY_DOWN) {
        const int down = key == KEY_DOWN;
        for (int i = now; i && (down ? ++i < RYGANS : --i > 0);)
            if (rygans[i].address) {
                pick(i);
                break;
            }
    } else if (!now) {
        return;
    } else if (what >= DROP && what < DROP + COLUMNS) {
        f->column = what - DROP;
        drop(f->column);
    } else if (what == SEND || what == PLAY || what == GET) {
        do_it(what);
    } else if (key == KEY_LEFT || key == KEY_RIGHT) {
        f->column = (f->column + (key == KEY_LEFT ? COLUMNS - 1 : 1)) % COLUMNS;
    } else if (key == '\t') {
        drop(f->column);
    } else if (key == KEY_CLICK && mouse_row >= 5 && mouse_row < 5 + 2 * ROWS && mouse_column >= BOARD && mouse_column < ALL_WIDE) {
        f->column = (mouse_column - BOARD) / SQUARE;
        drop(f->column);
    } else if (key == '\n') {
        enter();
    } else if (key == '\b') {
        while (length && (typed[--length] & 0xc0) == 0x80)
            ;
        typed[length] = 0;
    } else if (!is_button && (uint8_t)key >= ' ' && key != 127 && length < MOST) {
        typed[length++] = key;
        typed[length] = 0;
    }
}

void main(void) {
    window("Chat", ALL_WIDE, HIGH);
    for (int changed = 1, time = 0;; time++) {
        if (time % 20 == 0)        // five times a second
            changed |= look_around();
        changed |= listen();
        for (char k; (k = key());) {
            press(k, rygan_pressed);
            changed |= rygan_pressed || (k > 0 && k < ' ');
            rygan_pressed = 0;     // pasted text can have the same bytes as the buttons
            if (!changed && now)
                draw_typed();
        }
        if (changed)
            draw();
        changed = 0;
        sleep(1);
    }
}
