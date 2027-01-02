// Pages of RYGAN's website that a program makes, each time that someone opens them. It reads what was typed into a form, and what it
// prints is the page. These programs run one after the other, so two guests never change the same file at once.
#include "program.h"

#define LIST      SETTINGS "pages"  // each line has the name of a page, and then what to start for it
#define GUESTS    32                // as many as there can be connections (tcp.c), so there's always room for the next one
#define FORM_MOST (64 << 10)        // bytes that someone can send
#define PATIENCE  (5 * TICKS_PER_SECOND)   // for what they send,
#define MOST_TIME (10 * TICKS_PER_SECOND)  // and for the program

// Guests may write something for other guests that's really a script. With this line, the browser keeps it away from RYGAN's other
// pages, like the one with the terminal.
#define ALONE "\r\nContent-Security-Policy: sandbox allow-forms allow-scripts allow-popups"

static struct guest {
    struct connection *c;
    char line[LINE_SIZE], request[8];  // that's only the start of it, for web_answer()
    char *form;    // what came behind a ? in the address, or NULL if it's still on its way
    size_t size;
} guests[GUESTS];
static volatile uint32_t added, taken;

int pages_find(const char *name, char line[LINE_SIZE]) {
    static char text[LIST_ROOM];  // only the website asks
    const char *at = text;
    if (!file_exists(LIST) || list_load(LIST, text))
        return 0;
    while (list_next(&at, line)) {
        const size_t length = strlen(name);
        if (begins(line, name) && line[length] == ' ') {
            memmove(line, line + length + 1, strlen(line + length));
            return 1;
        }
    }
    return 0;
}

void pages_answer(struct connection *c, const char *request, const char *line) {
    struct guest *g = &guests[added % GUESTS];
    *g = (struct guest){ .c = c };
    memcpy(g->line, line, strlen(line));
    memcpy(g->request, request, sizeof g->request - 1);
    if (starts(request, "post ")) {
        g->size = web_number(request, "content-length:");
    } else {
        const char *from = request, *end;
        while (*from >= ' ' && *from != '?')
            from++;
        from += *from == '?';
        for (end = from; *end > ' '; end++)
            ;
        g->size = end - from;
        g->form = memory_take(g->size + 1);
        if (g->form)
            memcpy(g->form, from, g->size);
    }
    added++;
}

static void send(struct guest *g, const struct program *p) {
    const struct hidden *h = &p->hidden;
    uint8_t *block = memory_take(WEB_HEADER + h->size + 1);
    if (!block) {
        tcp_answer(g->c, NULL, NULL, 0);
        return;
    }
    char *page = (char *)block + WEB_HEADER;
    memcpy(page, h->output, h->size);
    while (*page && *page <= ' ')
        page++;
    web_answer(g->c, g->request, p->result ? "500 Internal Server Error" : "200 OK",
               *page == '<' ? "text/html; charset=utf-8" ALONE : "text/plain; charset=utf-8" ALONE, block, h->size);
}

static void answer(struct guest *g) {
    static struct hidden h;
    static const char plain[] = "text/plain";
    if (g->size > FORM_MOST) {
        web_answer_text(g->c, g->request, "413 Content Too Large", plain, "That's too much text.\n");
        return;
    }
    if (!g->form)
        g->form = web_body(g->c, g->size, ticks + PATIENCE);
    if (!g->form) {
        tcp_answer(g->c, NULL, NULL, 0);
        return;
    }
    h = (struct hidden){ .input = g->form, .input_size = g->size, .end = ticks + MOST_TIME };
    memcpy(h.line, g->line, sizeof h.line);
    const char *problem = program_hide(&h);
    if (!problem) {
        while (!h.program->ended)
            job_sleep(1);
        if (h.program->result < 0 && !h.program->hidden.size)
            problem = "The program for this page took too long, or someone has stopped it.\n";
        else if (h.program->hidden.was_cut)
            problem = "The program for this page has printed too much.\n";
        else
            send(g, h.program);
        program_done(h.program);
    }
    if (problem)
        web_answer_text(g->c, g->request, "500 Internal Server Error", plain, problem);
    memory_give_back(g->form);
}

static void work(void) {
    for (;; job_sleep(1))
        for (; taken != added; taken++)
            answer(&guests[taken % GUESTS]);
}

void pages_start(void) {
    job_start(work, NULL);
}

// Returns the number of this page in the list, or 0.
static int number_of(const char *name) {
    static char text[LIST_ROOM], line[LINE_SIZE];
    const char *at = text;
    if (list_load(LIST, text))
        return 0;
    for (int number = 1; list_next(&at, line); number++)
        if (begins(line, name) && line[strlen(name)] == ' ')
            return number;
    return 0;
}

void pages_command(const char *name, const char *line) {
    if (!*name) {
        list_print(LIST, "No program makes a page of your website yet. To change that, type something like:\n"
                         "page guestbook guestbook guests\n"
                         "The first word is the page's name, and then come the program and its files.\n");
        return;
    }
    if (begins(name, "remove") && !name[6]) {
        const int number = number_of(line);
        const char *problem = number ? list_remove(LIST, number) : "No program makes a page with that name. To see them all, type: page\n";
        print(problem ? problem : "Removed.\n");
        return;
    }
    const int is_taken = (begins(name, "pc") && !name[2]) || (begins(name, "phone") && !name[5]);
    const char *problem = is_taken ? "RYGAN needs that page itself. Pick another name.\n" : *name == '/' ? "Leave out the / at the start.\n"
        : !*line ? "Type the page's name and then the program, like: page guestbook guestbook guests\n"
        : !program_is_there(line) ? NO_PROGRAM : NULL;
    const int old = problem ? 0 : number_of(name);
    if (old)
        problem = list_remove(LIST, old);
    if (!problem)
        problem = list_add(LIST, name, line);
    if (problem) {
        print(problem);
        return;
    }
    print("The program makes this page now: ");
    network_print_website();
    print("/");
    print(name);
    print("\nEveryone on your network can open it.\n");
}
