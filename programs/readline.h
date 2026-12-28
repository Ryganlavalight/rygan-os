// The program adventure wants the library "editline" to let you type. RYGAN does that itself, so this is all it needs.
#pragma once
#include <stdio.h>
#include <string.h>

#define add_history(line)

void autosave(void);  // the game's own. It only calls this itself when Linux tells it to end, and RYGAN doesn't do that

static inline char *readline(const char *prompt) {
    char line[1000];
    autosave();
    fputs(prompt, stdout);
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin))
        return NULL;
    line[strcspn(line, "\n")] = 0;
    return strdup(line);
}
