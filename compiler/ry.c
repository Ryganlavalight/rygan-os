// Translates Ry, RYGAN's own language, into C. Tiny C makes the program from that, together with programs/ry.h, which has all that
// Ry can do. This is a part of the compiler's program, and build.c calls it. The README explains the language.
//
// It reads the code three times: first it cuts it into words, then it collects all names, so that a function can come after the place
// that uses it, and then it writes the C code. What's wrong comes out the way that other compilers say it: game.ry:7: error: ...
#define _GNU_SOURCE
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *ry_translate(const char *name, const char *code, size_t *size);

enum { END_OF_FILE, END_OF_LINE, NAME, DIGITS, QUOTED, SIGN };

struct token {
    int kind, line;
    char *text;                    // names in small letters, signs as they are, and a text without its quotes
    size_t length;
};

struct scope {                     // the names in a function, or outside of all functions
    char **names;
    size_t count;
};

struct function {
    char *name;
    size_t takes;                  // the first names in its scope are what it gets
    struct scope scope;
};

static const char *ry_source;      // the file's name
static struct token *tokens;       // those that are left
static struct scope shared, *own;  // own is NULL outside of functions
static struct function *functions;
static size_t function_count;
static int deep, loops;            // how many things are in each other right now
static FILE *constants;            // all texts in the program

#define TOO_DEEP 200               // so that neither this nor Tiny C runs out of its stack

static _Noreturn void wrong(int line, const char *what, ...) {
    va_list more;
    va_start(more, what);
    fprintf(stderr, "%s:%d: error: ", ry_source, line);
    vfprintf(stderr, what, more);
    fputc('\n', stderr);
    va_end(more);
    exit(1);
}

static _Noreturn void no_memory(void) {
    wrong(1, "There isn't enough memory for this program.");
}

static void *more_room(void *old, size_t size) {
    void *new = realloc(old, size);
    if (!new)
        no_memory();
    return new;
}

static int begins(const char *text, const char *start) {
    return !strncmp(text, start, strlen(start));
}

// Makes a text like printf() does. Nobody gives these back, because the program ends soon.
static char *make(const char *how, ...) {
    va_list more;
    char *text = NULL;
    va_start(more, how);
    if (vasprintf(&text, how, more) < 0)
        no_memory();
    va_end(more);
    return text;
}

static int is_letter(char c) {
    return isalpha((unsigned char)c) || c == '_' || c & 0x80;
}

// The quotes that phones and word processors make from "
static size_t quote_size(const char *at) {
    return *at == '"' ? 1 : begins(at, "\xe2\x80\x9c") || begins(at, "\xe2\x80\x9d") || begins(at, "\xe2\x80\x9e") ? 3 : 0;
}

// Finds the quote that ends a text. In { } there can be other texts.
static const char *find_quote(const char *at, int line, int depth) {
    const int is_plain = *at == '"';
    if (depth > TOO_DEEP)
        wrong(line, "There are too many texts in each other here.");
    for (at += quote_size(at); *at && *at != '\n'; at++) {
        if (quote_size(at) && (is_plain ? *at == '"' : *at != '"'))
            return at;
        if (*at == '\\' && at[1] && at[1] != '\n') {
            at++;
        } else if (*at == '{' && at[1] == '{') {
            at++;
        } else if (*at == '{') {
            while (*at != '}') {
                if (!*at || *at == '\n')
                    find_quote("\"", line, 1);  // that says so
                at = quote_size(at) ? find_quote(at, line, depth + 1) : at;
                at += quote_size(at) ? quote_size(at) : 1;
            }
        }
    }
    wrong(line, depth ? "This text has a { without a }. To show a { as it is, write {{" : "This text has no \" at its end.");
}

// Cuts code into words, numbers, texts and signs.
static struct token *cut(const char *at, int line) {
    struct token *list = NULL;
    size_t count = 0, brackets = 0;
    for (;;) {
        while (*at == ' ' || *at == '\t' || *at == '\r')
            at++;
        if (*at == '#')
            while (*at && *at != '\n')
                at++;
        if (*at == '\n' && brackets) {  // a list can go on in the next line
            line++;
            at++;
            continue;
        }
        if (count % 1000 == 0)
            list = more_room(list, (count + 1000) * sizeof *list);
        struct token *token = &list[count++];
        const char *start = at;
        *token = (struct token){ .line = line, .text = "" };
        if (!*at)
            return list;
        if (*at == '\n') {
            token->kind = END_OF_LINE;
            line++;
            at++;
            continue;
        }
        if (quote_size(at)) {
            token->kind = QUOTED;
            start += quote_size(at);
            at = find_quote(at, line, 0);
            token->length = at - start;
            at += quote_size(at);
        } else if (is_letter(*at)) {
            token->kind = NAME;
            while (is_letter(*at) || isdigit((unsigned char)*at))
                at++;
        } else if (isdigit((unsigned char)*at) || (*at == '.' && isdigit((unsigned char)at[1]))) {
            token->kind = DIGITS;
            while (isdigit((unsigned char)*at))
                at++;
            if (*at == '.' && isdigit((unsigned char)at[1]))
                for (at++; isdigit((unsigned char)*at);)
                    at++;
            if (at - start > 300)
                wrong(line, "This number is too long.");
            if (is_letter(*at))
                wrong(line, "A name can't start with a digit. And there's a * between a number and a name, like 2 * x");
        } else {
            token->kind = SIGN;
            at += begins(at, "<=") || begins(at, ">=") || begins(at, "!=") || begins(at, "==") || begins(at, "<>") ? 2 : 1;
            if (!strchr("=<>!+-*/()[],", *start) || (*start == '!' && at == start + 1))
                wrong(line, *start == '\'' ? "Texts need the other quotes, like \"hello\"" : *start == '%' ? "For what's left after dividing, write mod, like 7 mod 2"
                      : *start == ';' || *start == ':' ? "Ry doesn't need a %c here" : *start == '!' || *start == '&' || *start == '|' ? "Write this with words: and, or, not"
                      : isprint((unsigned char)*start) ? "Ry doesn't know the sign %c" : "There's something here that isn't a letter", *start);
            brackets += *start == '(' || *start == '[';
            brackets -= brackets && (*start == ')' || *start == ']');
        }
        if (!token->length)
            token->length = token->kind == QUOTED ? 0 : at - start;
        token->text = make("%.*s", (int)token->length, start);
        for (char *c = token->text; token->kind == NAME && *c; c++)
            *c = *c & 0x80 ? *c : tolower(*c);
    }
}

static int is(const struct token *token, const char *text) {
    return (token->kind == NAME || token->kind == SIGN) && !strcmp(token->text, text);
}

static int is_end(const struct token *token) {
    return token->kind == END_OF_LINE || token->kind == END_OF_FILE;
}

static int take(const char *text) {
    const int found = is(tokens, text);
    tokens += found;
    return found;
}

// What this is called in a message.
static const char *show(const struct token *token) {
    return is_end(token) ? "the end of the line" : token->kind == QUOTED ? make("\"%.20s\"", token->text) : make("%.30s", token->text);
}

// Words that can't be names, because they mean something in the middle of a line.
static int is_reserved(const char *name) {
    static const char *const words[] = { "if", "else", "end", "repeat", "while", "for", "function", "return", "stop", "skip", "and", "or",
                                         "not", "mod", "is", "in", "yes", "no", "nothing" };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        if (!strcmp(words[i], name))
            return 1;
    return 0;
}

// The words that Ry knows. `in_c` is what they're called in ry.h. The least and the most that they take; the rest is UNSET there.
static const struct word {
    const char *name, *in_c;
    size_t least, most;
} known[] = {
    { "say", "say", 0, 1000 }, { "ask", "ask", 0, 1 }, { "ask_number", "ask_number", 0, 1 }, { "words", "get_words", 0, 0 },
    { "number", "to_number", 1, 1 }, { "text", "to_text", 1, 1 }, { "length", "length", 1, 1 }, { "upper", "upper", 1, 1 },
    { "lower", "lower", 1, 1 }, { "trim", "trim", 1, 1 }, { "split", "split", 1, 2 }, { "join", "join_list", 1, 2 },
    { "replace", "replace", 3, 3 }, { "part", "part", 2, 3 }, { "find", "find", 2, 2 }, { "copy", "copy", 1, 1 },
    { "sort", "sort", 1, 1 }, { "reverse", "reverse", 1, 1 }, { "round", "round", 1, 2 }, { "round_down", "round_down", 1, 1 }, { "decimals", "decimals", 2, 2 },
    { "round_up", "round_up", 1, 1 }, { "abs", "abs", 1, 1 }, { "root", "root", 1, 1 }, { "power", "power", 2, 2 },
    { "sin", "sin", 1, 1 }, { "cos", "cos", 1, 1 }, { "min", "min", 1, 2 }, { "max", "max", 1, 2 }, { "random", "random", 1, 2 },
    { "wait", "wait", 1, 1 }, { "seconds", "seconds", 0, 0 }, { "time", "time", 0, 0 }, { "date", "date", 0, 0 },
    { "weekday", "weekday", 0, 0 }, { "read_file", "read_file", 1, 1 }, { "write_file", "write_file", 2, 2 },
    { "add_to_file", "add_to_file", 2, 2 }, { "window", "window", 3, 3 }, { "columns", "columns", 0, 0 }, { "rows", "rows", 0, 0 },
    { "clear", "clear", 0, 0 }, { "put", "put", 3, 5 }, { "fill", "fill", 5, 5 }, { "button", "button", 5, 6 }, { "key", "key", 0, 0 },
    { "wait_key", "wait_key", 0, 0 }, { "held", "held", 1, 1 }, { "mouse_column", "mouse_column", 0, 0 },
    { "mouse_row", "mouse_row", 0, 0 }, { "color", "color", 3, 3 }, { "sound", "sound", 2, 2 },
};
#define KNOWN (sizeof known / sizeof *known)

static const struct { const char *name; unsigned color; } colors[] = {
    { "black", 0x000000 }, { "dark", 0x444444 }, { "dim", 0x777777 }, { "grey", 0xaaaaaa }, { "gray", 0xaaaaaa }, { "white", 0xffffff },
    { "green", 0x2e8b2e }, { "lit", 0x44cc44 }, { "red", 0xff5555 }, { "yellow", 0xcccc44 }, { "blue", 0x5588ff }, { "purple", 0xcc66cc },
    { "cyan", 0x44cccc }, { "orange", 0xee8833 }, { "pink", 0xff99bb }, { "brown", 0x885533 },
};
#define COLORS (sizeof colors / sizeof *colors)

static size_t find_name(const struct scope *scope, const char *name) {  // or its count if it isn't there
    size_t i = 0;
    while (i < scope->count && strcmp(scope->names[i], name))
        i++;
    return i;
}

static void add_name(struct scope *scope, char *name) {
    if (find_name(scope, name) < scope->count)
        return;
    if (scope->count % 64 == 0)
        scope->names = more_room(scope->names, (scope->count + 64) * sizeof *scope->names);
    scope->names[scope->count++] = name;
}

static const struct function *find_function(const char *name) {
    for (size_t i = 0; i < function_count; i++)
        if (!strcmp(functions[i].name, name))
            return &functions[i];
    return NULL;
}

static const struct word *find_word(const char *name) {
    for (size_t i = 0; i < KNOWN; i++)
        if (!strcmp(known[i].name, name))
            return &known[i];
    return NULL;
}

// How many letters are missing, wrong, too many or swapped in a name, or 9 if that's a lot.
static size_t distance(const char *a, const char *b) {
    size_t rows[32][32], long_a = strlen(a), long_b = strlen(b);
    if (long_a > 30 || long_b > 30)
        return 9;
    for (size_t i = 0; i <= long_a; i++)
        for (size_t j = 0; j <= long_b; j++) {
            size_t least = i && j ? rows[i - 1][j - 1] + (a[i - 1] != b[j - 1]) : i + j;
            if (i && rows[i - 1][j] + 1 < least)
                least = rows[i - 1][j] + 1;
            if (j && rows[i][j - 1] + 1 < least)
                least = rows[i][j - 1] + 1;
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1] && rows[i - 2][j - 2] + 1 < least)
                least = rows[i - 2][j - 2] + 1;
            rows[i][j] = least;
        }
    return rows[long_a][long_b];
}

static _Noreturn void unknown(const struct token *token, int is_call) {
    static const char *const elsewhere[][2] = {  // what other languages call it
        { "print", "say" }, { "echo", "say" }, { "input", "ask" }, { "elif", "else if" }, { "elseif", "else if" }, { "true", "yes" },
        { "false", "no" }, { "null", "nothing" }, { "none", "nothing" }, { "while", "repeat while" }, { "len", "length()" },
        { "def", "function" }, { "break", "stop" }, { "continue", "skip" }, { "sleep", "wait" }, { "sqrt", "root()" }, { "int", "number()" },
        { "str", "text()" },
    };
    const char *best = NULL;
    size_t least = strlen(token->text) < 7 ? 2 : 3;  // only names that are closer than that
    for (size_t i = 0; i < sizeof elsewhere / sizeof *elsewhere; i++)
        if (!strcmp(token->text, elsewhere[i][0]))
            wrong(token->line, "In Ry, %s is called %s", token->text, elsewhere[i][1]);
#define TRY(names, count, get) for (size_t i = 0; i < (count); i++) { \
        const size_t far = distance(token->text, (names)[i]get); \
        if (far < least) { least = far; best = (names)[i]get; } }
    if (own)
        TRY(own->names, own->count, )
    TRY(shared.names, shared.count, )
    TRY(functions, function_count, .name)
    TRY(known, KNOWN, .name)
    TRY(colors, COLORS, .name)
#undef TRY
    if (best)
        wrong(token->line, "There's no %s here. Did you mean %s?", show(token), best);
    if (is_call)
        wrong(token->line, "Ry doesn't know the word %s.", show(token));
    wrong(token->line, "There's no %s here. Give it a value first, or put \"quotes\" around a text.", show(token));
}

// Where a name's value is in the C code, or NULL if there's no such name.
static char *place_of(const char *name) {
    size_t at;
    if (own && (at = find_name(own, name)) < own->count)
        return make("v[%zu]", at);
    return (at = find_name(&shared, name)) < shared.count ? make("ry_shared[%zu]", at) : NULL;
}

static char *expression(void);

static void deeper(void) {
    if (++deep > TOO_DEEP)
        wrong(tokens->line, "This is too long or too complicated. Cut it into smaller steps.");
}

// A text in the C code.
static char *constant(const char *from, size_t length) {
    static int number;
    fprintf(constants, "static struct text t%d = { %zu, \"", ++number, length);
    for (size_t i = 0; i < length; i++)
        fprintf(constants, "\\%03o", (unsigned char)from[i]);
    fprintf(constants, "\" };\n");
    return make("ry_constant(&t%d)", number);
}

// A text with its {parts}.
static char *quoted(const struct token *token) {
    char *plain = more_room(NULL, token->length + 1), *parts = "";
    size_t size = 0, count = 0;
    for (const char *at = token->text, *end = at + token->length; at < end; at++) {
        if (*at == '\\' && (at[1] == 'n' || at[1] == '"' || at[1] == '\\')) {
            at++;
            plain[size++] = *at == 'n' ? '\n' : *at;
        } else if ((*at == '{' || *at == '}') && at[1] == *at) {
            plain[size++] = *at++;
        } else if (*at != '{') {
            plain[size++] = *at;
        } else {
            const char *start = ++at;
            while (*at != '}') {
                at = quote_size(at) ? find_quote(at, token->line, 0) : at;
                at += quote_size(at) ? quote_size(at) : 1;
            }
            struct token *const rest = tokens;
            tokens = cut(make("%.*s", (int)(at - start), start), token->line);
            if (is_end(tokens))
                wrong(token->line, "There's nothing between { and } here. To show a { as it is, write {{");
            if (size)
                parts = make("%s%s, ", parts, constant(plain, size));
            deeper();
            parts = make("%s%s, ", parts, expression());
            deep--;
            if (!is_end(tokens))
                wrong(token->line, "I don't understand %s between { and } here.", show(tokens));
            tokens = rest;
            count += 1 + (size > 0);
            size = 0;
        }
    }
    if (!count)
        return constant(plain, size);
    if (size)
        parts = make("%s%s, ", parts, constant(plain, size));
    return make("ry_fill_in(%zu, (value[]){ %s})", count + (size > 0), parts);
}

// Values with commas between them, up to this sign, or up to the end of the line if it's NULL.
static char *values(const struct token *start, const char *end, size_t *count) {
    char *list = NULL;
    size_t size = 0;
    FILE *to = open_memstream(&list, &size);
    *count = 0;
    while (end ? !is(tokens, end) : !is_end(tokens)) {
        if (*count && !take(",")) {
            if (end && (is_end(tokens) || tokens->line > start->line))
                wrong(start->line, "The %s in this line is never closed.", start->text);
            wrong(tokens->line, tokens->kind == SIGN ? "I don't understand %s here." : "Is there a comma missing before %s?", show(tokens));
        }
        if (end && is_end(tokens))
            wrong(start->line, "The %s in this line is never closed.", start->text);
        fprintf(to, "%s%s", *count ? ", " : "", expression());
        ++*count;
    }
    tokens += end != NULL;
    fclose(to);
    return list;
}

// Calls a function of the program's own, or one that Ry has.
static char *call(const struct token *name, int in_brackets) {
    const struct function *function = find_function(name->text);
    const struct word *word = function ? NULL : find_word(name->text);
    if (!function && !word)
        unknown(name, 1);
    size_t count;
    const struct token *start = tokens;
    tokens += in_brackets;
    char *list = values(start, in_brackets ? ")" : NULL, &count);
    const size_t least = function ? function->takes : word->least, most = function ? function->takes : word->most;
    if (count < least || count > most)
        wrong(name->line, "%s needs %s%zu value%s, but here it gets %zu.", name->text, least == most ? "" : count < least ? "at least " : "at most ",
              count < least ? least : most, (count < least ? least : most) == 1 ? "" : "s", count);
    if (function)
        return make("f%zu(%s)", (size_t)(function - functions), list);
    if (most > 100)  // any number of them
        return make("ry_%s(ry_list(%zu, (value[]){ %s%s }))", word->in_c, count, list, count ? "" : "{ 0 }");
    for (; count < most; count++)
        list = make("%s%s(value){ 0 }", list, count ? ", " : "");
    return make("ry_%s(%s)", word->in_c, list);
}

static char *simple(void) {
    const struct token *token = tokens++;
    char *code;
    size_t count;
    if (token->kind == DIGITS) {
        code = make("ry_number(%s%s)", token->text, strchr(token->text, '.') ? "" : ".0");
    } else if (token->kind == QUOTED) {
        code = quoted(token);
    } else if (is(token, "(")) {
        code = expression();
        const int is_open = is_end(tokens) || tokens->line > token->line;
        if (!take(")"))
            wrong(is_open ? token->line : tokens->line, is_open ? "The ( in this line is never closed." : "I don't understand %s here. Is a ) or a sign missing before it?",
                  show(tokens));
    } else if (is(token, "[")) {
        code = values(token, "]", &count);
        code = count ? make("ry_list(%zu, (value[]){ %s })", count, code) : "ry_new_list()";
    } else if (is(token, "yes") || is(token, "no")) {
        code = is(token, "yes") ? "ry_truth(1)" : "ry_truth(0)";
    } else if (is(token, "nothing")) {
        code = "ry_nothing()";
    } else if (token->kind == NAME && !is_reserved(token->text)) {
        if (is(tokens, "(")) {
            code = call(token, 1);
        } else if ((code = place_of(token->text))) {
            code = make("ry_use(%s, \"%s\")", code, token->text);
        } else {
            for (size_t i = 0; i < COLORS && !code; i++)
                if (!strcmp(colors[i].name, token->text))
                    code = make("ry_number(%u)", colors[i].color);
            if (!code && (find_function(token->text) || find_word(token->text)))
                wrong(token->line, "To use %s here, write ( ) behind it, like %s()", token->text, token->text);
            if (!code)
                unknown(token, 0);
        }
    } else {
        wrong(token->line, is_end(token) ? "Something is missing at the end of this line." : "I don't understand %s here.", show(token));
    }
    while (is(tokens, "[")) {
        const struct token *start = tokens++;
        deeper();
        char *at = expression();
        if (!take("]"))
            wrong(start->line, "The [ in this line is never closed.");
        code = make("ry_at(%s, %s)", code, at);
    }
    return code;
}

// Everything that calculates, compares or decides. What's further down in this list goes first, like * before +.
enum { OR, AND, COMPARE, PLUS, TIMES, DONE };
static const struct { int level; const char *sign, *code; } signs[] = {
    { OR, "or", "ry_truth(ry_is(%s) || ry_is(%s))" }, { AND, "and", "ry_truth(ry_is(%s) && ry_is(%s))" },
    { COMPARE, "=", "ry_equal(%s, %s)" }, { COMPARE, "==", "ry_equal(%s, %s)" }, { COMPARE, "is", "ry_equal(%s, %s)" },
    { COMPARE, "!=", "ry_truth(!ry_is(ry_equal(%s, %s)))" }, { COMPARE, "<>", "ry_truth(!ry_is(ry_equal(%s, %s)))" },
    { COMPARE, "<", "ry_truth(ry_compare(%s, %s, \"<\") < 0)" }, { COMPARE, ">", "ry_truth(ry_compare(%s, %s, \">\") > 0)" },
    { COMPARE, "<=", "ry_truth(ry_compare(%s, %s, \"<=\") <= 0)" }, { COMPARE, ">=", "ry_truth(ry_compare(%s, %s, \">=\") >= 0)" },
    { COMPARE, "in", "ry_in(%s, %s)" },
    { PLUS, "+", "ry_add(%s, %s)" }, { PLUS, "-", "ry_subtract(%s, %s)" },
    { TIMES, "*", "ry_multiply(%s, %s)" }, { TIMES, "/", "ry_divide(%s, %s)" }, { TIMES, "mod", "ry_mod(%s, %s)" },
};
#define SIGNS (sizeof signs / sizeof *signs)

static char *level(int from) {
    const int before = deep;
    char *code;
    deeper();
    if (from == COMPARE && take("not")) {
        code = make("ry_truth(!ry_is(%s))", level(COMPARE));
        deep = before;
        return code;
    }
    if (from == DONE) {
        code = take("-") ? make("ry_subtract(ry_number(0), %s)", level(DONE)) : simple();
        deep = before;
        return code;
    }
    code = level(from + 1);
    for (int count = 0;; count++) {
        size_t i = 0;
        while (i < SIGNS && (signs[i].level != from || !is(tokens, signs[i].sign)))
            i++;
        const int is_not = from == COMPARE && is(tokens, "not") && is(tokens + 1, "in");
        if (i == SIGNS && !is_not)
            break;
        if (from == COMPARE && count)
            wrong(tokens->line, "Ry only compares two things at once. Write it like: 1 < x and x < 10");
        deeper();  // in the C code, the first part of a long sum is the deepest one
        const int turns = is_not || (is(tokens, "is") && is(tokens + 1, "not"));
        tokens += 1 + turns;
        const char *how = is_not ? "ry_in(%s, %s)" : signs[i].code;
        char *second = level(from + 1);
        code = make(how, code, second);
        code = turns ? make("ry_truth(!ry_is(%s))", code) : code;
    }
    deep = before;
    return code;
}

static char *expression(void) {
    return level(OR);
}

static void end_line(void) {
    if (!is_end(tokens))
        wrong(tokens->line, is(tokens, "=") ? "I don't understand this =. Only a name can get a value."
              : is(tokens, ",") ? "I don't understand this comma. Big numbers go without one, like 1000000" : "I don't understand %s here.", show(tokens));
    tokens += tokens->kind == END_OF_LINE;
}

// Whether this line gives something a value, like x = 5 or list[2] = 5.
static int gives_value(const struct token *at) {
    size_t brackets = 0;
    if (at++->kind != NAME)
        return 0;
    for (; brackets || is(at, "["); at++) {
        if (is_end(at))
            return 0;
        brackets += is(at, "[") || is(at, "(");
        brackets -= is(at, "]") || is(at, ")");
    }
    return is(at, "=");
}

static int starts_block(const struct token *at) {
    return (is(at, "if") || is(at, "repeat") || is(at, "for") || is(at, "function")) && !gives_value(at);
}

static char *new_name(const struct token *token) {
    if (token->kind != NAME || is_reserved(token->text))
        wrong(token->line, token->kind == NAME ? "%s means something in Ry, so it can't be a name. Take another one."
              : "There should be a name here, and not %s", show(token));
    return token->text;
}

// Collects all functions, and the names that get a value. What gets one outside of functions is shared with all of them.
static void collect(void) {
    size_t depth = 0;
    for (int pass = 0; pass < 2; pass++) {
        struct function *function = NULL;
        size_t next = 0;
        for (const struct token *at = tokens; at->kind != END_OF_FILE;) {
            struct scope *scope = function ? &function->scope : &shared;
            const int is_each = is(at, "for") && is(at + 1, "each");
            if (is(at, "function") && !gives_value(at)) {
                if (depth)
                    wrong(at->line, "A function can't start inside of something else. Is there an end missing above?");
                if (!pass) {
                    char *name = new_name(at + 1);
                    if (find_function(name))
                        wrong(at->line, "There are two functions with the name %s.", name);
                    functions = more_room(functions, (function_count + 1) * sizeof *functions);
                    functions[function_count++] = (struct function){ .name = name };
                }
                function = &functions[pass ? next++ : function_count - 1];
                at += 2;
                if (!pass && !is(at, "("))
                    wrong(at->line, "A function needs ( ) behind its name, like: function %s()", function->name);
                while (!pass && !is(at, ")")) {
                    at++;
                    if (is(at, ")") && !function->takes)
                        break;
                    if (find_name(&function->scope, new_name(at)) < function->scope.count)
                        wrong(at->line, "This function has the name %s twice.", at->text);
                    add_name(&function->scope, at->text);
                    function->takes++;
                    at++;
                    if (!is(at, ",") && !is(at, ")"))
                        wrong(at->line, "I don't understand %s here. A function starts like: function double(x)", show(at));
                }
                depth = 1;
            } else if (starts_block(at)) {
                depth++;
                // What counts in a loop belongs to the function, even if there's the same name outside. So two loops never mix.
                if (is(at, "for") && at[1 + is_each].kind == NAME && (pass || !function))
                    add_name(scope, new_name(at + 1 + is_each));
            } else if (is(at, "end") && is_end(at + 1) && depth) {
                function = --depth ? function : NULL;
            } else if (gives_value(at) && !(function && !pass)) {
                if (!function || find_name(&shared, at->text) == shared.count)
                    add_name(scope, new_name(at));
            }
            while (!is_end(at))
                at++;
            at += at->kind == END_OF_LINE;
        }
        depth = 0;
    }
}

static void block(FILE *to, const struct token *start);

// A loop or a function, up to its end.
static void inside(FILE *to, const struct token *start, int is_loop) {
    const int before = loops;
    end_line();
    loops = is_loop ? loops + 1 : loops;
    deeper();
    block(to, start);
    deep--;
    loops = before;
    tokens++;
    end_line();
    fprintf(to, is_loop ? "}\n" : "return ry_leave(line, ry_nothing());\n}\n");
}

static void statement(FILE *to) {
    const struct token *start = tokens;
    const int is_function = is(start, "function") && !gives_value(start);
    if (!is_function)
        fprintf(to, "ry_line = %d;\n", start->line);
    if (gives_value(tokens)) {
        new_name(tokens++);
        char *place = place_of(start->text);
        if (take("=")) {
            fprintf(to, "%s = %s;\n", place, expression());
            end_line();
            return;
        }
        place = make("ry_use(%s, \"%s\")", place, start->text);
        for (;;) {
            tokens++;
            char *at = expression();
            if (!take("]"))
                wrong(start->line, "The [ in this line is never closed.");
            if (take("=")) {
                fprintf(to, "{\nvalue list = %s, at = %s;\nry_set(list, at, %s);\n}\n", place, at, expression());
                end_line();
                return;
            }
            place = make("ry_at(%s, %s)", place, at);
        }
    }
    if (start->kind != NAME)
        wrong(start->line, "A line has to start with a word, like say, or with a name, and not with %s", show(start));
    tokens++;
    if (is(start, "if")) {
        fprintf(to, "if (ry_is(%s)) {\n", expression());
        take("then");  // other languages want that
        for (;;) {
            end_line();
            deeper();
            block(to, start);
            deep--;
            const struct token *word = tokens++;
            if (is(word, "end"))
                break;
            if (take("if"))
                fprintf(to, "} else if (ry_line = %d, ry_is(%s)) {\n", word->line, expression()), take("then");
            else
                fprintf(to, "} else {\n");
            if (!is(word + 1, "if")) {
                end_line();
                deeper();
                block(to, start);
                deep--;
                if (!is(tokens, "end"))
                    wrong(tokens->line, "There can't be another else after the last one.");
                tokens++;
                break;
            }
        }
        end_line();
        fprintf(to, "}\n");
    } else if (is(start, "repeat")) {
        if (take("while")) {
            fprintf(to, "while (ry_line = %d, ry_is(%s)) {\n", start->line, expression());
        } else if (is_end(tokens)) {
            fprintf(to, "for (;;) {\n");
        } else {
            fprintf(to, "for (double most = ry_get_number(%s, \"repeat\"), i = 0; i < most; i++) {\n", expression());
            if (!take("times"))
                wrong(tokens->line, "I don't understand %s here. Write it like: repeat 5 times", show(tokens));
        }
        inside(to, start, 1);
    } else if (is(start, "for") && take("each")) {
        char *place = place_of(new_name(tokens++));
        if (!take("in"))
            wrong(start->line, "This needs the word in, like: for each name in names");
        fprintf(to, "{\nconst value over = ry_letters(%s);\nfor (size_t i = 0; i < over.list->count; i++) {\n%s = over.list->items[i];\n",
                expression(), place);
        inside(to, start, 1);
        fprintf(to, "}\n");
    } else if (is(start, "for")) {
        char *place = place_of(new_name(tokens++)), *from, *most, *by = NULL;
        if (!take("from"))
            wrong(start->line, "Write this like: for i from 1 to 10. Or like: for each name in names");
        from = expression();
        if (!take("to"))
            wrong(start->line, "This needs the word to, like: for i from 1 to 10");
        most = expression();
        by = take("by") ? expression() : "ry_number(1)";
        fprintf(to, "{\nconst double from = ry_get_number(%s, \"from\"), most = ry_get_number(%s, \"to\"), by = ry_get_number(%s, \"by\");\n"
                "if (!by)\nry_fail(\"by 0 would never end.\");\n"
                "for (double i = 0; i <= (most - from) / by + 1e-9; i++) {\n%s = ry_number(from + i * by);\n", from, most, by, place);
        inside(to, start, 1);
        fprintf(to, "}\n");
    } else if (is_function) {
        const struct function *function = find_function(tokens->text);
        fprintf(to, "static value f%zu(", (size_t)(function - functions));
        for (size_t i = 0; i < function->takes; i++)
            fprintf(to, "%svalue a%zu", i ? ", " : "", i);
        fprintf(to, "%s) {\nvalue v[%zu] = {", function->takes ? "" : "void", function->scope.count + 1);
        for (size_t i = 0; i < function->takes; i++)
            fprintf(to, " a%zu,", i);
        fprintf(to, " { 0 } };\nconst int line = ry_enter();\n");
        while (!take(")"))
            tokens++;
        own = (struct scope *)&function->scope;
        inside(to, start, 0);
        own = NULL;
    } else if (is(start, "return")) {
        if (!own)
            wrong(start->line, "return only works in a function. To leave a loop, write stop");
        fprintf(to, "return ry_leave(line, %s);\n", is_end(tokens) ? "ry_nothing()" : expression());
        end_line();
    } else if (is(start, "stop") || is(start, "skip")) {
        if (!loops)
            wrong(start->line, "%s only works in a loop, like repeat or for.", start->text);
        fprintf(to, is(start, "stop") ? "break;\n" : "continue;\n");
        end_line();
    } else if (is(start, "add") && !is(tokens, "(") && !find_function("add")) {
        char *what = expression();
        if (!take("to"))
            wrong(start->line, "This needs the word to, like: add \"milk\" to shopping");
        fprintf(to, "{\nvalue what = %s;\nry_add_to(what, %s);\n}\n", what, expression());
        end_line();
    } else if (is(start, "remove") && !is(tokens, "(") && !find_function("remove")) {
        if (!is(tokens, "item") || is(tokens + 1, "from"))
            wrong(start->line, "Write this like: remove item 2 from shopping");
        tokens++;
        char *what = expression();
        if (!take("from"))
            wrong(start->line, "This needs the word from, like: remove item 2 from shopping");
        fprintf(to, "{\nvalue what = %s;\nry_remove_from(what, %s);\n}\n", what, expression());
        end_line();
    } else if (is(start, "end")) {
        wrong(start->line, "This end is one too many.");
    } else if (is(start, "else")) {
        wrong(start->line, "This else doesn't belong to an if. Is there an end missing above?");
    } else if (is_reserved(start->text)) {
        wrong(start->line, "A line can't start with %s", start->text);
    } else {
        if (is(tokens, "==") || (!find_function(start->text) && !find_word(start->text) && place_of(start->text)))
            wrong(start->line, "What should happen with %s? To give it a value, write: %s = ...", start->text, start->text);
        // With a space before it, a ( belongs to the first value, like in: say (1 + 2) * 3. It's the same if the line ends there.
        const struct token *after = tokens;
        size_t brackets = is(after, "(");
        for (after += brackets; brackets && !is_end(after); after++)
            brackets += is(after, "(") - is(after, ")");
        fprintf(to, "%s;\n", call(start, is(tokens, "(") && is_end(after)));
        end_line();
    }
}

// Everything up to an end or an else. Without `start`, that's the whole program.
static void block(FILE *to, const struct token *start) {
    for (;;) {
        if (tokens->kind == END_OF_LINE) {
            tokens++;
            continue;
        }
        if (tokens->kind == END_OF_FILE && start)
            wrong(start->line, "This %s has no end. Write end in a line of its own after it.", start->text);
        if (tokens->kind == END_OF_FILE)
            return;
        if (start && !gives_value(tokens) && (is(tokens, "end") || (is(tokens, "else") && is(start, "if"))))
            return;
        statement(to);
    }
}

// Returns the C code for the program in this file.
char *ry_translate(const char *name, const char *code, size_t *size) {
    char *texts = NULL, *body = NULL, *own_functions = NULL, *all = NULL;
    size_t length;
    ry_source = name;
    constants = open_memstream(&texts, &length);
    FILE *program = open_memstream(&body, &length), *made = open_memstream(&own_functions, &length), *to = open_memstream(&all, size);
    if (!constants || !program || !made || !to)
        no_memory();
    tokens = cut(begins(code, "\xef\xbb\xbf") ? code + 3 : code, 1);  // some editors put an invisible mark at the start
    collect();
    while (tokens->kind != END_OF_FILE)
        if (tokens->kind == END_OF_LINE)
            tokens++;
        else
            statement(is(tokens, "function") && !gives_value(tokens) ? made : program);
    fclose(constants);
    fclose(program);
    fclose(made);
    fprintf(to, "#include \"ry.h\"\nstatic const char ry_file[] = \"");
    for (const char *c = name; *c; c++)
        fprintf(to, "\\%03o", (unsigned char)*c);
    fprintf(to, "\";\nstatic value ry_shared[%zu];\nstatic const size_t ry_shared_count = %zu;\n", shared.count + 1, shared.count);
    for (size_t i = 0; i < function_count; i++) {
        fprintf(to, "static value f%zu(", i);
        for (size_t j = 0; j < functions[i].takes; j++)
            fprintf(to, "%svalue", j ? ", " : "");
        fprintf(to, "%s);\n", functions[i].takes ? "" : "void");
    }
    fprintf(to, "%s%sstatic void ry_program(void) {\n%s}\n", texts, own_functions, body);
    fclose(to);
    return all;
}
