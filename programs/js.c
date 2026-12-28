// JavaScript: write and run your own programs.
// The engine is Fabrice Bellard's QuickJS. This lets you type a line at a time, or runs a file.
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "quickjs-libc.h"

// Files can ask for these, too: std is about files and text, and os about time and the system.
static const char start[] =
    "import * as std from 'std'; import * as os from 'os';"
    "Object.assign(globalThis, { std, os, setTimeout: os.setTimeout, clearTimeout: os.clearTimeout,"
    "prompt(text) { std.out.puts(text); std.out.flush(); return std.in.getline(); } });";

// The engine uses these two to hear from other threads, but here are none. So all it has to do is to wait.
int pipe(int ends[2]) {
    ends[0] = ends[1] = -1;
    return 0;
}

int poll(struct pollfd *files, nfds_t count, int milliseconds) {
    (void)files, (void)count;
    usleep(milliseconds * 1000);
    return 0;
}

static void write_to(void *file, const char *text, size_t length) {
    fwrite(text, 1, length, file);
}

// Runs some code, and shows what comes out if someone typed it.
static void run(JSContext *js, const char *code, size_t length, const char *name, int kind, int is_typed) {
    JSValue result = JS_Eval(js, code, length, name, kind);
    if (kind == JS_EVAL_TYPE_MODULE)
        result = js_std_await(js, result);
    if (JS_IsException(result)) {
        js_std_dump_error(js);
    } else if (is_typed && !JS_IsUndefined(result)) {
        JS_PrintValue(js, write_to, stdout, result, NULL);
        puts("");
    }
    JS_FreeValue(js, result);
}

// Reads lines until every bracket has its other half, or up to an empty line. Returns how long they are, or 0 at the end.
static size_t read_code(char *code, size_t room) {
    size_t length = 0;
    int open = 0;
    do {
        fputs(length ? "... " : "js> ", stdout);
        fflush(stdout);
        const size_t before = length;
        if (!fgets(code + length, room - length, stdin))
            return 0;
        for (; code[length]; length++)
            open += (strchr("([{", code[length]) != NULL) - (strchr(")]}", code[length]) != NULL);
        if (length == before + 1)
            break;
    } while (open > 0 && length + 1 < room);
    return length;
}

int main(int count, char **words) {
    static char code[64 << 10];
    JSRuntime *runtime = JS_NewRuntime();
    js_std_init_handlers(runtime);
    JSContext *js = JS_NewContext(runtime);
    js_init_module_std(js, "std");
    js_init_module_os(js, "os");
    js_std_add_helpers(js, count - 1, words + 1);
    run(js, start, strlen(start), "start", JS_EVAL_TYPE_MODULE, 0);
    if (count > 1) {
        size_t size;
        char *file = (char *)js_load_file(js, &size, words[1]);
        if (!file) {
            printf("There is no file with the name %s.\n", words[1]);
            return 1;
        }
        run(js, file, size, words[1], JS_DetectModule(file, size) ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL, 0);
        js_std_loop(js);
        return 0;
    }
    puts("QuickJS. Type some JavaScript, like: 6 * 7\nTo run a file, start it like this: run js hello.js");
    for (size_t length; (length = read_code(code, sizeof code));) {
        run(js, code, length, "typed", JS_EVAL_TYPE_GLOBAL, 1);
        js_std_loop(js);
    }
    return 0;
}
