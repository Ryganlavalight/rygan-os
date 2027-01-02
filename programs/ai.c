// Ask an AI on your own server, or let it write an app.
// The AI runs in the program Ollama (ollama.com) on a computer in your home. This sends it what you type, shows the answer while it
// comes in, and gives the code that it writes to RYGAN (kernel/ai.c). Everything between the two is JSON.
#include "rygan.h"

#define WIDE      84
#define HIGH      32
#define TOP       2               // the rows for the buttons
#define BOTTOM    3               // and those for what you type
#define PORT      ":11434"        // where Ollama usually is
#define MODELS    30
#define NAME      100             // room for the name of a model, or an address
#define TYPED     1500            // the longest question
#define TALK_ROOM 100000
#define SENT_ROOM 120000
#define MEMORY    12000           // so many bytes of what was said before go along with a question. The AI can't keep much more in mind
#define CODE_ROOM 40000
#define TRIES     5
#define CONTEXT   "8192"          // how many pieces of words the AI keeps in mind. With more, the server needs more memory

#define NEW_CHAT   ((char)0xf8)   // what the buttons send. No key and no character has these bytes
#define EXPLAIN    ((char)0xf9)
#define STOP       ((char)0xfa)
#define NEXT_MODEL ((char)0xfb)

enum { YOU, AI, NOTE, WISH };     // who said something. Notes and wishes for an app aren't a part of the chat with the AI
static struct { int who, start; } parts[500];
static int part_count;
static char talk[TALK_ROOM];      // all that was said, one part right behind the other
static int talk_size;

static char server[NAME], tried[NAME], model[NAME], models[MODELS][NAME];
static int model_count;
static char typed[TYPED], waiting[TYPED];  // the second one is a question for when the server is there
static int typed_size, back;      // how many rows someone has scrolled back
static int is_new = 1;            // there's something to draw

enum { IDLE, LOOKING, ANSWERING, WRITING };
static int state;                 // what the AI is doing
static int has_started, status, is_done, takes_next;
static uint64_t since;
static char failure[300];         // what the server says is wrong

static char sent[SENT_ROOM], came[65536], body[SENT_ROOM / 2];
static int sent_size, came_size;

static char code[CODE_ROOM], wish[TYPED + 600], mistake[700];  // for the app that the AI writes
static int code_size, tries, changes;  // changes is 1 if it's about the one that it made last
static char made_name[32];

// RYGAN's own compiler calls this to empty an array.
void *memset(void *to, int value, size_t count) {
    for (size_t i = 0; i < count; i++)
        ((char *)to)[i] = value;
    return to;
}

static int same(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static char small(char c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int begins(const char *text, const char *start) {
    for (; *start; text++, start++)
        if (small(*text) != *start)
            return 0;
    return 1;
}

static void copy(char *to, int room, const char *from) {
    int i = 0;
    for (; from[i] && i < room - 1; i++)
        to[i] = from[i];
    to[i] = 0;
}

static void append(char *to, int room, const char *from) {
    const int length = length_of(to);
    copy(to + length, room - length, from);
}

static void append_number(char *to, int room, int number) {
    char text[12], *start = text + 11;
    *start = 0;
    do
        *--start = '0' + number % 10;
    while (number /= 10);
    append(to, room, start);
}

// Starts a new part of the talk. The oldest ones go if there isn't enough room.
static void begin(int who) {
    while (part_count > 1 && (part_count == sizeof parts / sizeof *parts || talk_size > TALK_ROOM / 2)) {
        const int gone = parts[1].start;
        for (int i = gone; i < talk_size; i++)
            talk[i - gone] = talk[i];
        talk_size -= gone;
        part_count--;
        for (int i = 0; i < part_count; i++) {
            parts[i] = parts[i + 1];
            parts[i].start -= gone;
        }
    }
    parts[part_count].who = who;
    parts[part_count++].start = talk_size;
    is_new = 1;
}

static void say_char(char c) {
    if (c == '\t')
        for (int i = 0; i < 4; i++)
            say_char(' ');
    else if (((uint8_t)c >= ' ' || c == '\n') && talk_size < TALK_ROOM)
        talk[talk_size++] = c;
}

static void say(const char *text) {
    while (*text)
        say_char(*text++);
    is_new = 1;
}

static void note(const char *text) {
    begin(NOTE);
    say(text);
}

static int end_of(int part) {
    return part + 1 < part_count ? parts[part + 1].start : talk_size;
}

// Takes the last part back.
static void forget(void) {
    talk_size = parts[--part_count].start;
    is_new = 1;
}

// Writes a part of a line, and returns how wide it is. Some characters have several bytes.
static int write(int column, int row, const char *text, int length, uint32_t ink, uint32_t paper) {
    int wide = 0;
    for (int i = 0; i < length; i++)
        wide += (text[i] & 0xc0) != 0x80;
    ask(ASK_WRITE, (uint64_t)text, length, (uint32_t)column | (uint64_t)row << 32, ink | (uint64_t)paper << 32);
    return wide;
}

// Finds out where a row that starts here ends. It goes on with *next. Words stay whole if they fit.
static int row_end(int at, int end, int *next) {
    int wide = 0, space = -1, i = at;
    for (; i < end && talk[i] != '\n'; i++) {
        if ((talk[i] & 0xc0) == 0x80)
            continue;
        if (wide++ == WIDE - 3) {
            *next = space > at ? space + 1 : i;
            return space > at ? space : i;
        }
        if (talk[i] == ' ')
            space = i;
    }
    *next = i + 1;
    return i;
}

// Goes through all rows of the talk, and draws those from `first` on. Returns how many there are.
static int draw_talk(int first) {
    static const uint32_t colors[] = { LIT, WHITE, DIM, LIT };
    static char spaces[WIDE];
    const int high = HIGH - TOP - BOTTOM;
    int row = 0;
    for (int i = 0; i < WIDE; i++)
        spaces[i] = ' ';
    for (int part = 0; part < part_count; part++) {
        const int end = end_of(part);
        int is_code = 0;
        for (int at = parts[part].start, next; at < end || at == parts[part].start; at = next) {
            const int stop = row_end(at, end, &next), is_fence = stop - at >= 3 && talk[at] == '`' && talk[at + 1] == '`' && talk[at + 2] == '`';
            is_code ^= is_fence;
            if (first >= 0 && row >= first && row < first + high) {
                const uint32_t ink = is_fence ? DARK : is_code ? CYAN : colors[parts[part].who];
                const int wide = 1 + write(1, TOP + row - first, talk + at, stop - at, ink, BLACK);
                write(0, TOP + row - first, " ", 1, ink, BLACK);
                write(wide, TOP + row - first, spaces, WIDE - wide, ink, BLACK);
            }
            row++;
        }
        if (first >= 0 && row >= first && row < first + high)
            write(0, TOP + row - first, spaces, WIDE, DIM, BLACK);
        row++;                    // an empty one behind each part
    }
    for (int left = row; first >= 0 && left < first + high; left++)
        write(0, TOP + left - first, spaces, WIDE, DIM, BLACK);
    return row;
}

static void draw(void) {
    static const char *const working[] = { "", "Looking for the AI", "Waiting for the AI", "The AI is writing your app" };
    const int high = HIGH - TOP - BOTTOM, all = draw_talk(-1), most = all > high ? all - high : 0;
    back = back < 0 ? 0 : back > most ? most : back;
    draw_talk(most - back);

    char line[WIDE + 1];
    for (int i = 0; i < WIDE; i++)
        line[i] = ' ';
    line[WIDE] = 0;
    put_text(0, HIGH - BOTTOM, line, DIM, BLACK);
    if (state) {
        char text[80] = "";
        append(text, sizeof text, state == ANSWERING && talk_size > parts[part_count - 1].start ? "The AI is writing" : working[state]);
        append(text, sizeof text, ", for ");
        append_number(text, sizeof text, (ticks() - since) / TICKS_PER_SECOND);
        append(text, sizeof text, " s");
        put_text(1, HIGH - BOTTOM, text, YELLOW, BLACK);
    } else if (back) {
        put_text(1, HIGH - BOTTOM, "Page Down shows what's new", DIM, BLACK);
    }

    // Only the end of a long question fits.
    int start = typed_size, wide = 0;
    while (start && wide < WIDE - 6)
        wide += (typed[--start] & 0xc0) != 0x80;
    put_text(0, HIGH - 2, line, WHITE, 0x222222);
    put_text(1, HIGH - 2, ">", LIT, 0x222222);
    put_text(3 + write(3, HIGH - 2, typed + start, typed_size - start, WHITE, 0x222222), HIGH - 2, "_", LIT, 0x222222);
    put_text(1, HIGH - 1, state ? "Stop ends the answer. Esc closes the window" : *server ? "Enter sends it. Ctrl+C copies the last answer. Try: make me a tip calculator"
             : "Type the address of your server, and press Enter", DIM, BLACK);
    is_new = 0;
}

static void draw_buttons(void) {
    char text[40];
    clear();
    button(0, 0, 12, 1, "New chat", NEW_CHAT, DARK);
    button(13, 0, 17, 1, "Explain error", EXPLAIN, DARK);
    button(31, 0, 8, 1, "Stop", STOP, state ? 0x883333 : 0x222222);
    copy(text, sizeof text, *model ? model : "no model yet");
    button(WIDE - 42, 0, 42, 1, text, NEXT_MODEL, *model ? GREEN : 0x222222);
    is_new = 1;
}

// The question for the server.
static void send(const char *text) {
    for (; *text && sent_size < SENT_ROOM - 1; text++)
        sent[sent_size++] = *text;
}

static void send_text(const char *text, int length) {
    for (int i = 0; i < length && sent_size < SENT_ROOM - 8; i++) {
        const uint8_t c = text[i];
        if (c == '"' || c == '\\')
            sent[sent_size++] = '\\';
        if (c >= ' ') {
            sent[sent_size++] = c;
        } else {
            send("\\u00");
            sent[sent_size++] = '0' + (c >> 4);
            sent[sent_size++] = "0123456789abcdef"[c & 15];
        }
    }
}

static void send_message(const char *who, const char *text, int length) {
    send(sent[sent_size - 1] == '[' ? "{\"role\":\"" : ",{\"role\":\"");
    send(who);
    send("\",\"content\":\"");
    send_text(text, length);
    send("\"}");
}

static void start_question(const char *system) {
    sent_size = 0;
    send("{\"model\":\"");
    send_text(model, length_of(model));
    send("\",\"stream\":true,\"think\":false,\"options\":{\"num_ctx\":" CONTEXT "},\"messages\":[");
    send_message("system", system, length_of(system));
}

static void set_state(int new) {
    state = new;
    since = ticks();
    draw_buttons();
}

// Sends the question, or only looks at the page if `sends` is 0. What comes back is for look().
static void order(const char *at, const char *page, int sends) {
    static struct wanted wanted;
    static const char lines[] = "Accept: text/event-stream\r\nContent-Type: application/json\r\n";  // so it comes bit by bit, and not compressed
    *wanted.address = 0;
    append(wanted.address, sizeof wanted.address, at);
    append(wanted.address, sizeof wanted.address, page);
    wanted.is_form = sends;
    wanted.body = (uint64_t)sent;
    wanted.size = sends ? sent_size : 0;
    wanted.lines = (uint64_t)lines;
    wanted.lines_size = sizeof lines - 1;
    wanted.no_cookies = wanted.in_parts = wanted.one_answer = 1;
    has_started = came_size = is_done = 0;
    *failure = 0;
    ask(ASK_FETCH, 0, (uint64_t)&wanted, 0, 0);
}

static void stop(void) {
    ask(ASK_FETCH, 0, 0, 0, 0);
    set_state(IDLE);
}

// Finds the text with this name in a line of JSON, and returns where it starts. Inside of a text, there's always a \ before a ",
// so this can't find anything in there.
static const char *find(const char *json, const char *name) {
    for (; *json; json++) {
        const int length = length_of(name);
        if (json[0] != '"' || !begins(json + 1, name) || json[1 + length] != '"')
            continue;
        const char *at = json + 2 + length;
        while (*at == ' ' || *at == ':')
            at++;
        if (*at == '"')
            return at + 1;
    }
    return NULL;
}

static int read_hex(const char *at) {
    int number = 0;
    for (int i = 0; i < 4; i++) {
        const char c = small(at[i]);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return -1;
        number = number * 16 + (c <= '9' ? c - '0' : c - 'a' + 10);
    }
    return number;
}

// Reads the next character of such a text into `to`. Returns how many bytes it has there, or 0 at the end.
static int read_char(const char **json, char to[4]) {
    const char *at = *json;
    if (!*at || *at == '"')
        return 0;
    if (*at != '\\' || !at[1]) {
        *to = *at;
        *json = at + 1;
        return 1;
    }
    *json = at + 2;
    *to = at[1] == 'n' ? '\n' : at[1] == 't' ? '\t' : at[1] == 'r' || at[1] == 'b' || at[1] == 'f' ? ' ' : at[1];
    int c = at[1] == 'u' ? read_hex(at + 2) : -1;
    if (c < 0)
        return 1;
    *json = at + 6;
    if (c >= 0xd800 && c < 0xdc00 && at[6] == '\\' && at[7] == 'u' && read_hex(at + 8) >= 0xdc00) {
        c = 0x10000 + ((c - 0xd800) << 10) + (read_hex(at + 8) & 0x3ff);  // the big ones come as two
        *json = at + 12;
    }
    if (c < 0x80)
        return *to = c ? c : ' ', 1;
    const int size = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (int i = size - 1; i; i--, c >>= 6)
        to[i] = 0x80 | (c & 0x3f);
    to[0] = (0xf00 >> size) | c;
    return size;
}

static void read_text(const char *json, char *to, int room) {
    char part[4];
    int size, length = 0;
    while ((size = read_char(&json, part)) && length + size < room)
        for (int i = 0; i < size; i++)
            to[length++] = part[i];
    to[length] = 0;
}

static void save_settings(void) {
    char text[2 * NAME + 2] = "";
    append(text, sizeof text, server);
    append(text, sizeof text, "\n");
    append(text, sizeof text, model);
    append(text, sizeof text, "\n");
    ask(ASK_KEEP, 0, (uint64_t)text, length_of(text), 0);
}

static void load_settings(void) {
    char text[2 * NAME + 2] = "", *line = text;
    text[ask(ASK_KEPT, 0, (uint64_t)text, sizeof text - 1, 0)] = 0;
    while (*line && *line != '\n')
        line++;
    if (*line)
        *line++ = 0;
    for (char *end = line; *end; end++)
        *end = *end == '\n' ? 0 : *end;
    copy(server, sizeof server, text);
    copy(model, sizeof model, line);
}

static void look_for_ai(const char *at) {
    copy(tried, sizeof tried, at);
    order(tried, "/api/tags", 0);
    set_state(LOOKING);
}

// Takes an address that someone typed, like 192.168.1.50.
static void take_address(const char *text) {
    char address[NAME] = "";
    const char *c = text;
    int has_dot = 0, has_port = 0;
    if (!begins(text, "http://") && !begins(text, "https://"))
        append(address, sizeof address, "http://");
    else
        c += begins(text, "https://") ? 8 : 7;
    for (; *c > ' ' && *c != '/'; c++) {
        has_dot |= *c == '.';
        has_port |= *c == ':';
    }
    if (*c == ' ' || !has_dot || length_of(text) > NAME - 20) {
        note("That isn't an address. Your server's looks like this: 192.168.1.50");
        return;
    }
    append(address, sizeof address, text);
    if (address[length_of(address) - 1] == '/')
        address[length_of(address) - 1] = 0;
    append(address, sizeof address, has_port ? "" : PORT);
    begin(NOTE);
    say("Looking for the AI at ");
    say(address);
    look_for_ai(address);
}

static const char guide[] =
    "You write small programs in C for RYGAN, a homemade operating system. Reply with one complete C file in a single ```c block, "
    "and nothing else. It's compiled with Tiny C and musl. You have the standard C library, without threads, network, folders and "
    "unistd.h. The program has one window of text characters, and is used with the mouse and the keyboard.\n"
    "Put #include \"rygan.h\" after all other includes. It has only these functions:\n"
    "void window(const char *title, int columns, int rows); // call it once, first. At most 100 x 40\n"
    "void put_text(int column, int row, const char *text, uint32_t ink, uint32_t behind); // 0, 0 is the top left\n"
    "void fill(int column, int row, int wide, int high, uint32_t color);\n"
    "void button(int column, int row, int wide, int high, const char *text, char key, uint32_t color); // a click gives this key\n"
    "void clear(void); // empties the window and removes all buttons\n"
    "char wait_key(void); // waits for a key or a click\n"
    "char key(void); // the same without waiting, 0 if there is none. For games, in a loop with sleep()\n"
    "void sleep(uint64_t count); // in hundredths of a second\n"
    "uint64_t ticks(void); // hundredths of a second since the start, also good for srand()\n"
    "Colors are 0xRRGGBB, or BLACK DARK DIM GREY WHITE GREEN LIT RED YELLOW BLUE PURPLE CYAN. Keys are characters, '\\n' for Enter, "
    "'\\b' for Backspace, KEY_UP KEY_DOWN KEY_LEFT KEY_RIGHT, and KEY_CLICK for a click that isn't on a button, with its place in "
    "mouse_column and mouse_row. Esc closes the program by itself.\n"
    "Don't use printf or scanf: make texts with snprintf and show them with put_text. To let someone type a number or a text, "
    "collect the characters from wait_key in an array and draw it again after each key. Give every button a key of its own. Draw "
    "everything again after each change, with fill first where an old text was longer. Declare every function before you use it. "
    "Use only ASCII characters. Keep it short, and make it look good.\n"
    "An example:\n"
    "```c\n"
    "#include <stdio.h>\n"
    "#include <stdlib.h>\n"
    "#include <string.h>\n"
    "#include \"rygan.h\"\n"
    "\n"
    "int main(void) {\n"
    "    char typed[10] = \"\";\n"
    "    window(\"Doubler\", 30, 9);\n"
    "    button(2, 5, 12, 3, \"Clear\", 'c', DARK);\n"
    "    for (;;) {\n"
    "        char text[40];\n"
    "        int length = strlen(typed);\n"
    "        fill(0, 1, 30, 3, BLACK);\n"
    "        snprintf(text, sizeof text, \"Number: %s_\", typed);\n"
    "        put_text(2, 1, text, WHITE, BLACK);\n"
    "        snprintf(text, sizeof text, \"Twice that: %.2f\", atof(typed) * 2);\n"
    "        put_text(2, 3, text, LIT, BLACK);\n"
    "        char key = wait_key();\n"
    "        if (key == 'c')\n"
    "            typed[0] = 0;\n"
    "        else if (key == '\\b' && length)\n"
    "            typed[length - 1] = 0;\n"
    "        else if (((key >= '0' && key <= '9') || key == '.') && length < 9)\n"
    "            strcat(typed, (char[]){ key, 0 });\n"
    "    }\n"
    "}\n"
    "```";

// Sends what the AI needs to write the app. After a mistake, that's the last code and what's wrong with it.
static void order_app(void) {
    start_question(guide);
    send_message("user", wish, length_of(wish));
    if (code_size) {
        body[0] = 0;
        append(body, sizeof body, "```c\n");
        append(body, sizeof body, code);
        append(body, sizeof body, "\n```");
        if (*mistake) {
            send_message("assistant", body, length_of(body));
            send_message("user", mistake, length_of(mistake));
        } else {
            sent_size -= 2;       // the code goes into the same message as the wish
            send_text("\n\nThis is the program now:\n", 27);
            send_text(body, length_of(body));
            send("\"}");
        }
    }
    send("]}");
    order(server, "/api/chat", 1);
    begin(AI);
    set_state(WRITING);
}

static int is_word(const char *text, const char *word) {
    const char next = text[length_of(word)];
    return begins(text, word) && !((small(next) >= 'a' && small(next) <= 'z') || (next >= '0' && next <= '9'));
}

// Makes a name for the app from something like "make me a simple tip calculator that looks nice".
static void find_name(const char *text, char name[32]) {
    static const char *const skipped[] = { "make", "me", "a", "an", "the", "my", "some", "please", "another", "new", "simple", "small",
        "little", "nice", "cool", "app", "program", "game", "called" };
    static const char *const ends[] = { "that", "which", "with", "where", "for", "to", "and", "so", "in", "of", "like", "from" };
    int length = 0, words = 0;
    while (*text && words < 3) {
        while (*text && !((small(*text) >= 'a' && small(*text) <= 'z') || (*text >= '0' && *text <= '9')))
            text++;
        int is_skipped = 0, is_end = 0, size = 0;
        for (int i = 0; i < (int)(sizeof skipped / sizeof *skipped); i++)
            is_skipped |= is_word(text, skipped[i]);
        for (int i = 0; i < (int)(sizeof ends / sizeof *ends); i++)
            is_end |= is_word(text, ends[i]);
        while ((small(text[size]) >= 'a' && small(text[size]) <= 'z') || (text[size] >= '0' && text[size] <= '9'))
            size++;
        if (words && is_end)
            break;
        if (!is_skipped && !is_end && length + size < 26) {
            if (length)
                name[length++] = '-';
            for (int i = 0; i < size; i++)
                name[length++] = small(text[i]);
            words++;
        }
        text += size;
        if (words && (*text == '.' || *text == ',' || *text == ':'))
            break;
    }
    name[length] = 0;
}

// Whether this is about an app, and not a question.
static int is_wish(const char *text) {
    return is_word(text, "make") || (*made_name && (is_word(text, "fix") || is_word(text, "change")));
}

static void start_app(const char *text) {
    static const char *const about_last[] = { "make it", "make the", "make that", "make them", "make its", "fix", "change" };
    changes = 0;
    for (int i = 0; *made_name && i < (int)(sizeof about_last / sizeof *about_last); i++)
        changes |= is_word(text, about_last[i]);
    code_size = tries = 0;
    *mistake = 0;
    copy(wish, sizeof wish, text);
    if (changes) {
        code_size = ask(ASK_CODE, (uint64_t)code, CODE_ROOM - 1, 0, 0);
        copy(wish, sizeof wish, "Change the program below, and reply with all of it. What to change: ");
        append(wish, sizeof wish, text);
        static char last[300];    // if it has crashed or has a mistake, only the sentence about that
        last[ask(ASK_PROBLEM, (uint64_t)last, sizeof last - 1, 0, 0)] = 0;
        for (char *c = last; *c; c++)
            if (*c == '\n')
                *c = 0;
        if (*last) {
            append(wish, sizeof wish, "\nWhat went wrong last: ");
            append(wish, sizeof wish, last);
        }
    } else {
        find_name(text, made_name);
    }
    code[code_size] = 0;
    order_app();
}

static void ask_ai(void) {
    int first = part_count, size = 0;
    start_question("You are the AI in RYGAN, a homemade operating system. Answer briefly and in plain words, in the language of the "
                   "question. Your answer is shown as plain text in a small window, so don't use tables, bold text, headings or emojis.");
    while (first && parts[first - 1].start >= 0 && (size += end_of(first - 1) - parts[first - 1].start) < MEMORY)
        first--;
    first -= first == part_count;  // the question itself always goes along
    for (int i = first; i < part_count; i++)
        if ((parts[i].who == YOU || parts[i].who == AI) && end_of(i) > parts[i].start)
            send_message(parts[i].who == YOU ? "user" : "assistant", talk + parts[i].start, end_of(i) - parts[i].start);
    send("]}");
    order(server, "/api/chat", 1);
    begin(AI);
    set_state(ANSWERING);
}

static void explain(void) {
    static char text[7000];
    text[ask(ASK_PROBLEM, (uint64_t)text, sizeof text - 1, 0, 0)] = 0;
    if (!*text) {
        note("Nothing has gone wrong since RYGAN started. This is for mistakes in C code, and for programs that crash.");
        return;
    }
    begin(YOU);
    say("Explain this error to me in simple words, and how to correct it. ");
    say(text);
    ask_ai();
}

static void take_question(const char *text) {
    while (*text == ' ')
        text++;
    if (!*text || state)
        return;
    back = 0;
    if (!*server) {
        take_address(text);
    } else if (begins(text, "server ")) {
        take_address(text + 7);
    } else if (!*model) {
        copy(waiting, sizeof waiting, text);
        look_for_ai(server);
    } else if (is_word(text, "explain") && !text[7]) {
        explain();
    } else {
        begin(is_wish(text) ? WISH : YOU);
        say(text);
        if (is_wish(text))
            start_app(text);
        else
            ask_ai();
    }
}

// The address worked, and the list of models is there.
static void take_models(void) {
    int now = -1;
    model_count = 0;
    for (const char *at = came; model_count < MODELS && (at = find(at, "name"));)
        read_text(at, models[model_count++], NAME);
    for (int i = 0; i < model_count; i++)
        if (same(models[i], model))
            now = i;
    const int is_other = !same(server, tried) || !*model;
    copy(server, sizeof server, tried);
    copy(model, sizeof model, !model_count ? "" : models[now < 0 ? 0 : takes_next ? (now + 1) % model_count : now]);
    save_settings();
    begin(NOTE);
    if (!model_count) {
        say("Your server answers, but it has no AI model yet. Get one there with a line like this, and then type your question: ollama pull qwen2.5-coder:7b");
        *waiting = 0;
    } else {
        say(is_other ? "The AI is there. It's called " : model_count == 1 && takes_next ? "This is the only one that your server has: " : "Now you're talking to ");
        say(model);
        say(is_other ? ". Ask it something, or say what app you want, like: make me a tip calculator" : "");
    }
    takes_next = 0;
    set_state(IDLE);
    if (*waiting) {
        copy(typed, sizeof typed, waiting);
        *waiting = 0;
        take_question(typed);
        *typed = 0;
    }
}

// Something didn't work.
static void fail(const char *why) {
    if ((state == ANSWERING || state == WRITING) && parts[part_count - 1].who == AI && parts[part_count - 1].start == talk_size)
        forget();
    const int was = state;
    stop();
    takes_next = *waiting = 0;
    begin(NOTE);
    say(why);
    if (begins(why, "that computer doesn't answer"))
        say("Is it on, and may other computers talk to Ollama there? On your server, that needs the line "
            "Environment=\"OLLAMA_HOST=0.0.0.0\", see RYGAN's README. For another address, type something like: server 192.168.1.50");
    else if (status == 404 && was != LOOKING)
        say("\nClick on the green name at the top to take another model.");
}

// Takes the code out of the answer. Without the marks around it, all of it is code.
static void take_code(void) {
    int start = parts[part_count - 1].start, end = talk_size;
    for (int i = start; i + 8 <= talk_size; i++)
        if (begins(talk + i, "</think>"))
            start = i + 8;
    for (int i = start; i + 3 <= talk_size; i++)
        if (talk[i] == '`' && talk[i + 1] == '`' && talk[i + 2] == '`') {
            while (i < talk_size && talk[i] != '\n')
                i++;
            start = i + 1 < talk_size ? i + 1 : talk_size;
            for (end = start; end < talk_size && !(talk[end] == '`' && end + 2 < talk_size && talk[end + 1] == '`' && talk[end + 2] == '`'); end++)
                ;
            break;
        }
    for (code_size = 0; start < end && code_size < CODE_ROOM - 1; start++)
        code[code_size++] = talk[start];
    code[code_size] = 0;
}

// Tells the AI what the compiler says about its code, or how it crashed.
static void set_mistake(const struct ai_made *made) {
    copy(mistake, sizeof mistake, "What went wrong: ");
    append(mistake, sizeof mistake, made->problem);
    const char *line = code;
    for (uint64_t number = 1; number < made->line && *line; line++)
        number += *line == '\n';
    if (made->line) {
        char text[200];
        int length = 0;
        for (; line[length] && line[length] != '\n' && length < (int)sizeof text - 1; length++)
            text[length] = line[length];
        text[length] = 0;
        append(mistake, sizeof mistake, "\nThat's in line ");
        append_number(mistake, sizeof mistake, made->line);
        append(mistake, sizeof mistake, ", which is:\n");
        append(mistake, sizeof mistake, text);
    }
    append(mistake, sizeof mistake, "\nCorrect it, look for more mistakes of that kind, and reply with the whole program.");
}

// The AI has written all of its code, so now it turns into a program.
static void build_app(void) {
    static struct ai_made made;
    take_code();
    stop();
    forget();                     // the code is in a file from now on
    if (!code_size) {
        note("The AI didn't write any code. Say it in another way, or take another model with a click on its name at the top.");
        return;
    }
    copy(made.name, sizeof made.name, made_name);
    made.again = changes || tries;
    int result = ask(ASK_MAKE, (uint64_t)code, code_size, (uint64_t)&made, 0);
    if (*made.name)
        copy(made_name, sizeof made_name, made.name);
    else
        *made_name = 0;
    tries++;
    if (result == MADE) {         // some programs crash right away, and the AI can correct that, too
        sleep(TICKS_PER_SECOND / 2);
        char crash[300];
        crash[ask(ASK_PROBLEM, (uint64_t)crash, sizeof crash - 1, 0, 0)] = 0;
        for (char *c = crash; *c; c++)
            if (*c == '\n')
                *c = 0;
        if (is_word(crash, made_name)) {
            copy(made.problem, sizeof made.problem, crash);
            result = HAS_MISTAKE;
        }
    }
    begin(NOTE);
    if (result == MADE) {
        say("Done. ");
        say(made_name);
        say(" is open in a window of its own. To change it, say something like: make the buttons blue. To start it again later, type in the terminal: run ");
        say(made_name);
        say(". Its code is in the file ");
        say(made_name);
        say(".c");
        return;
    }
    if (result == HAS_MISTAKE) {
        char number[12] = "";
        append_number(number, sizeof number, tries);
        say("Try ");
        say(number);
        say(" has a mistake: ");
        say(made.problem);
        if (tries < TRIES) {
            say(". The AI corrects it.");
            set_mistake(&made);
            order_app();
            return;
        }
        say(". That was the last try. Type \"fix it\" for more, take another model, or look at the code yourself: it's in the file ");
        say(made_name);
        say(".c");
        return;
    }
    say(made.problem);
}

static void finish(void) {
    if (state == LOOKING) {
        take_models();
    } else if (state == WRITING) {
        build_app();
    } else {
        stop();
        if (parts[part_count - 1].start == talk_size) {
            forget();
            note("The AI had nothing to say.");
        }
    }
}

// One line of the answer, which has the next piece of a word.
static void read_line(void) {
    const char *text = find(came, "content"), *wrong = find(came, "error");
    char part[4];
    for (int size; text && (size = read_char(&text, part));)
        for (int i = 0; i < size; i++)
            say_char(part[i]);
    if (wrong)
        read_text(wrong, failure, sizeof failure);
    for (const char *at = came; *at; at++)
        is_done |= begins(at, "\"done\":true");
    is_new = 1;
}

// Looks whether more of the answer is here.
static void look(void) {
    static struct fetched fetched;
    static char header[16384], more[4096];
    if (!has_started) {
        if (!ask(ASK_FETCHED, 0, (uint64_t)&fetched, 0, 0))
            return;
        if (*fetched.problem) {
            fail(fetched.problem);
            return;
        }
        if (fetched.size > sizeof header || !ask(ASK_FETCHED, 0, (uint64_t)&fetched, (uint64_t)header, 0)) {
            fail("The server's answer makes no sense.");
            return;
        }
        const char *c = header;
        while (*c > ' ')
            c++;
        for (status = 0, c++; *c >= '0' && *c <= '9'; c++)
            status = status * 10 + *c - '0';
        has_started = 1;
    }
    for (;;) {
        const uint64_t size = ask(ASK_MORE, 0, (uint64_t)more, sizeof more, 0);
        if (!size)
            return;
        const int is_over = size == ALL_HERE || size == BROKEN;
        for (uint64_t i = 0; !is_over && i < size; i++) {
            if (more[i] && more[i] != '\n' && came_size < (int)sizeof came - 1)
                came[came_size++] = more[i];
            came[came_size] = 0;
            if (more[i] == '\n' && state != LOOKING && status == 200) {
                read_line();
                came_size = 0;
                came[0] = 0;
            }
        }
        if (is_over && came_size && state != LOOKING)
            read_line();
        if (!is_over && !*failure && !is_done)
            continue;
        if (*failure || status != 200) {
            char text[400] = "The server says: ";
            append(text, sizeof text, *failure ? failure : "no. Is that really Ollama?");
            fail(text);
        } else if (size == BROKEN || (state != LOOKING && !is_done)) {
            if (state == WRITING)
                forget();         // half of a program is no use
            fail("The answer broke off. Ask again.");
        } else {
            finish();
        }
        return;
    }
}

static void copy_answer(void) {
    for (int i = part_count - 1; i >= 0; i--)
        if (parts[i].who == AI) {
            ask(ASK_COPY, (uint64_t)talk + parts[i].start, end_of(i) - parts[i].start, 0, 0);
            return;
        }
}

static void press(char pressed, char next) {
    const int high = HIGH - TOP - BOTTOM;
    switch (pressed) {
    case KEY_WHEEL_UP:   back += 3; break;
    case KEY_WHEEL_DOWN: back -= 3; break;
    case KEY_UP:         back++; break;
    case KEY_DOWN:       back--; break;
    case KEY_PAGE_UP:    back += high - 2; break;
    case KEY_PAGE_DOWN:  back -= high - 2; break;
    case KEY_COPY:       copy_answer(); break;
    case STOP:
        if (state) {
            stop();
            note("Stopped.");
        }
        break;
    case NEW_CHAT:
        if (state)
            stop();
        part_count = talk_size = *made_name = 0;
        note("A new chat. The AI doesn't remember what was said before.");
        break;
    case EXPLAIN:
        if (!state)
            take_question("explain");
        break;
    case NEXT_MODEL:
        if (state || !*server)
            break;
        takes_next = 1;
        look_for_ai(server);
        break;
    default:
        if (pressed == '\b' && typed_size) {
            while (typed_size && (typed[--typed_size] & 0xc0) == 0x80)
                ;
        } else if (pressed == '\n' && !next) {
            if (state)
                break;            // it can stay there until the answer is done
            static char question[TYPED];
            copy(question, sizeof question, typed);
            typed_size = 0;
            typed[0] = 0;
            take_question(question);
        } else if (((uint8_t)pressed >= ' ' || pressed == '\n') && typed_size < TYPED - 1) {
            typed[typed_size++] = pressed == '\n' ? ' ' : pressed;  // more keys right behind Enter mean that someone pasted a text
        }
        typed[typed_size] = 0;
    }
    is_new = 1;
}

void main(void) {
    uint64_t drawn = 0;
    char after = 0;
    window("AI", WIDE, HIGH);
    load_settings();
    draw_buttons();
    note(*server ? "Hello! Ask me something, or tell me what app you want, like: make me a tip calculator"
         : "Hello! I'm the AI in RYGAN. I run on your own server, in the free program Ollama, so nothing that you type leaves your home. "
           "What's the address of your server? It looks like this: 192.168.1.50");
    ask(ASK_WORDS, (uint64_t)waiting, sizeof waiting, 0, 0);
    if (*server && *waiting) {
        copy(typed, sizeof typed, waiting);
        *waiting = 0;
        take_question(typed);
        *typed = 0;
    }
    for (;;) {
        for (char pressed; (pressed = after ? after : key());) {
            after = pressed == '\n' ? key() : 0;
            press(pressed, after);
        }
        if (state)
            look();
        if (is_new || (state && ticks() - drawn > TICKS_PER_SECOND / 2)) {  // for the seconds
            drawn = ticks();
            draw();
        }
        sleep(4);
    }
}
