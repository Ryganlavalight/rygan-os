// Short lists that RYGAN remembers for itself, like when it starts which program. Each one is a file with a line for every entry.
#include "kernel.h"

const char *list_load(const char *file, char text[LIST_ROOM]) {
    size_t size;
    memset(text, 0, LIST_ROOM);
    return file_load(file, text, LIST_ROOM - SECTOR, &size);  // so there's always a 0 behind it
}

int list_next(const char **at, char line[LINE_SIZE]) {
    size_t length = 0;
    while (**at && (uint8_t)**at < ' ')
        ++*at;
    for (; (uint8_t)**at >= ' '; ++*at)
        if (length < LINE_SIZE - 1)
            line[length++] = **at;
    line[length] = 0;
    return length != 0;
}

const char *list_add(const char *file, const char *first, const char *rest) {
    char line[2 * LINE_SIZE];
    size_t size, length = strlen(first);
    file_load(file, NULL, 0, &size);
    memcpy(line, first, length);
    line[length++] = ' ';
    memcpy(line + length, rest, strlen(rest));
    length += strlen(rest);
    line[length++] = '\n';
    return size + length > LIST_ROOM - SECTOR ? "That list is full. Take something off first.\n" : file_add(file, line, length);
}

const char *list_remove(const char *file, int number) {
    static char text[LIST_ROOM], line[LINE_SIZE];  // only the command line changes lists
    const char *at = text, *problem = list_load(file, text);
    while (!problem && number > 0 && list_next(&at, line))
        if (!--number) {
            char *start = text + (at - text);
            while (start > text && start[-1] != '\n')
                start--;
            at += *at != 0;
            memmove(start, at, strlen(at) + 1);
            return *text ? file_save(file, text, strlen(text)) : file_delete(file, 0);
        }
    return problem ? problem : "There is nothing with that number in the list.\n";
}

void list_print(const char *file, const char *if_empty) {
    static char text[LIST_ROOM], line[LINE_SIZE];
    const char *at = text, *problem = list_load(file, text);
    int number = 0;
    while (!problem && list_next(&at, line)) {
        print_number(++number);
        print("  ");
        print(line);
        print("\n");
    }
    print(problem ? problem : number ? "" : if_empty);
}
