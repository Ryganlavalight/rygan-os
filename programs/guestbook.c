// A guest book for your website. To open it, type: page guestbook guestbook guests
// RYGAN starts this each time that someone opens the page. What they typed into the form comes in like keys, and what this prints is
// the page. The entries are in the file that you name behind it, one in each line.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MOST (256 << 10)  // bytes in that file

// Finds a field like name=Ann+Lee%21 in what the form has sent, and writes it down as it was typed.
static void read_field(const char *form, const char *name, char *to, size_t room) {
    const size_t size = strlen(name);
    size_t length = 0;
    while (form && (strncmp(form, name, size) || form[size] != '='))
        form = strchr(form, '&') ? strchr(form, '&') + 1 : NULL;
    for (form = form ? form + size + 1 : ""; *form && *form != '&' && length < room - 1; form++) {
        unsigned char c = *form == '+' ? ' ' : *form;
        if (c == '%' && form[1] && form[2]) {
            c = strtol((char[]){ form[1], form[2], 0 }, NULL, 16);
            form += 2;
        }
        if (c >= ' ' || c == '\n')
            to[length++] = c == '\n' ? ' ' : c;  // an entry is one line
    }
    while (length && to[length - 1] == ' ')
        length--;
    to[length] = 0;
}

// Prints a text that someone else wrote. Without this, a guest could put a part of a web page in there, or a script.
static void print_safely(const char *text) {
    for (; *text; text++)
        if (*text == '<' || *text == '>' || *text == '&' || *text == '"')
            printf("&#%d;", *text);
        else
            putchar(*text);
}

int main(int count, char **words) {
    static char form[8192], name[100], text[2000], entries[MOST + 1], new[sizeof name + sizeof text + 40];
    if (count < 2) {
        puts("Name a file for the entries, like: page guestbook guestbook guests");
        return 1;
    }
    fread(form, 1, sizeof form - 1, stdin);
    read_field(form, "name", name, sizeof name);
    read_field(form, "text", text, sizeof text);

    FILE *file = fopen(words[1], "r");
    size_t size = file ? fread(entries, 1, MOST, file) : 0;
    if (file)
        fclose(file);

    const char *news = "";
    if (*name && *text) {
        const time_t now = time(NULL);
        const size_t start = strftime(new, 40, "%Y-%m-%d %H:%M  ", localtime(&now));
        const size_t length = start + snprintf(new + start, sizeof new - start, "%s: %s\n", name, text);
        const size_t same = length - start;
        file = size + length <= MOST ? fopen(words[1], "a") : NULL;
        if (size >= same && !memcmp(entries + size - same, new + start, same)) {
            news = "Thank you!";  // someone has only loaded the page again
        } else if (!file || fputs(new, file) < 0) {
            news = "The guest book is full.";
        } else {
            memcpy(entries + size, new, length);
            size += length;
            news = "Thank you!";
        }
        if (file)
            fclose(file);
    } else if (*form) {
        news = "Please type your name and a few words.";
    }

    printf("<!DOCTYPE html><html lang=en><meta charset=utf-8><meta name=viewport content='width=device-width'><title>Guest book</title>"
           "<style>body { background: #000; color: #aaa; font: 18px/1.5 monospace; max-width: 40em; margin: auto; padding: 1em }"
           "h1 { color: #4c4 } input, textarea, button { font: inherit; color: #fff; background: #111; border: 1px solid #666;"
           "padding: .4em; box-sizing: border-box; width: 100%%; margin-bottom: .8em } p { overflow-wrap: anywhere }</style>"
           "<h1>Guest book</h1><p role=status>%s</p><form method=post>"
           "<label>Your name <input name=name maxlength=60 required></label>"
           "<label>A few words <textarea name=text rows=3 maxlength=500 required></textarea></label>"
           "<button>Sign</button></form>", news);
    while (size && entries[size - 1] == '\n')
        entries[--size] = 0;
    while (size) {  // the newest one comes first
        while (size && entries[size - 1] != '\n')
            size--;
        printf("<p>");
        print_safely(entries + size);
        printf("</p>\n");
        if (size)
            entries[--size] = 0;
    }
}
