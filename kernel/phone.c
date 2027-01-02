// The page at /phone on RYGAN's website: the terminal, for your phone. It asks for a password, because whoever gets in can do
// everything that you can do.
// shortcut: no encryption, like on the page for your PC (pc.c), so someone who listens in on your network could read along
#include "kernel.h"

#define PASSWORD_FILE SETTINGS "phone"  // has a random number and the hash of the password with that
#define ROUNDS        5000   // so many times it goes through the hash, so that trying out many passwords takes long
#define HASH          64
#define TOKEN         32
#define SHORTEST      8      // password
#define PASSWORD_ROOM 64
#define TRIES         10     // so many wrong ones in a row, and everyone has to wait
#define ROWS          100    // of the terminal that the page gets

static const char page[] =
    "<!DOCTYPE html>\n"
    "<html lang=en>\n"
    "<meta charset=utf-8>\n"
    "<meta name=viewport content='width=device-width'>\n"
    "<title>RYGAN's terminal</title>\n"
    "<link rel=icon href=data:,>\n"
    "<style>\n"
    ":root { color-scheme: dark }\n"
    "body { background: #000; color: #aaa; font: 16px/1.4 monospace; margin: 0; height: 100dvh; display: flex; flex-direction: column }\n"
    "body > * { margin: 0; padding: .5em }\n"
    "[hidden] { display: none !important }\n"
    "input, button { font: inherit; color: #fff; background: #111; border: 1px solid #666; padding: .5em .6em; min-width: 0 }\n"
    "pre { flex: 1; overflow: auto; font-size: 13px; white-space: pre-wrap; overflow-wrap: anywhere }\n"
    "#bar { display: flex; gap: .4em }\n"
    "#line { flex: 1 }\n"
    "#news:empty { display: none }\n"
    "#news { color: #fff }\n"
    "</style>\n"
    "<form id=door>\n"
    "<p>This is RYGAN's terminal. To choose the password, type <b>phone</b> in the terminal on RYGAN's own screen.</p>\n"
    "<p><label>Password <input id=password type=password autocomplete=current-password autofocus></label> <button>Open</button></p>\n"
    "</form>\n"
    "<pre tabindex=0 aria-label=Terminal hidden></pre>\n"
    "<p id=news role=status></p>\n"
    "<form id=bar hidden>\n"
    "<input id=line aria-label=Command placeholder='Type a command' autocomplete=off autocapitalize=off autocorrect=off spellcheck=false maxlength=190>\n"
    "<button>Enter</button>\n"
    "<button type=button id=stop>Stop</button>\n"
    "</form>\n"
    "<script>\n"
    "const find = what => document.querySelector(what), news = find('#news'), screen_ = find('pre'), line = find('#line');\n"
    "let code = '';\n"
    "\n"
    "async function ask(what, headers) {\n"
    "  const answer = await fetch('/phone', { method: 'POST', headers: { do: what, code, ...headers } })\n"
    "    .catch(() => { throw `RYGAN doesn't answer. Is it running?`; });\n"
    "  const text = await answer.text();\n"
    "  if (answer.status == 403) show(false);\n"
    "  if (!answer.ok) throw text;\n"
    "  return text;\n"
    "}\n"
    "\n"
    "function show(open) {\n"
    "  if (!open) code = '';\n"
    "  screen_.hidden = find('#bar').hidden = !open;\n"
    "  find('#door').hidden = open;\n"
    "}\n"
    "\n"
    "async function run(action) {\n"
    "  try { await action(); news.textContent = ''; } catch (problem) { news.textContent = problem; }\n"
    "}\n"
    "\n"
    "async function look() {\n"
    "  const text = await ask('show');\n"
    "  if (screen_.textContent == text) return;\n"
    "  const at_end = screen_.scrollTop + screen_.clientHeight > screen_.scrollHeight - 30;\n"
    "  screen_.textContent = text;\n"
    "  if (at_end) screen_.scrollTop = screen_.scrollHeight;\n"
    "}\n"
    "\n"
    "(async () => {\n"
    "  for (;; await new Promise(done => setTimeout(done, 700)))\n"
    "    if (code && !document.hidden) await run(look);\n"
    "})();\n"
    "\n"
    "find('#door').onsubmit = event => {\n"
    "  event.preventDefault();\n"
    "  run(async () => {\n"
    "    code = await ask('open', { password: encodeURIComponent(find('#password').value) });\n"
    "    find('#password').value = '';\n"
    "    show(true);\n"
    "    await look();\n"
    "    line.focus();\n"
    "  });\n"
    "};\n"
    "find('#bar').onsubmit = event => {\n"
    "  event.preventDefault();\n"
    "  const typed = line.value;\n"
    "  run(async () => { await ask('type', { line: encodeURIComponent(typed) }); line.value = ''; await look(); });\n"
    "};\n"
    "find('#stop').onclick = () => run(async () => { await ask('stop'); await look(); });\n"
    "</script>\n";

static char code[TOKEN + 1];  // whoever knew the password gets this, and has to say it each time. Empty as long as nobody did

static void make_hash(const char *salt, const char *password, char hash[HASH]) {
    char text[HASH + TOKEN + PASSWORD_ROOM];
    memset(hash, '0', HASH);
    memcpy(text + HASH, salt, TOKEN);
    memcpy(text + HASH + TOKEN, password, strlen(password));
    for (int i = 0; i < ROUNDS; i++) {
        memcpy(text, hash, HASH);
        secure_hash(text, HASH + TOKEN + strlen(password), hash);
    }
}

static void make_code(char to[TOKEN]) {
    uint8_t random[TOKEN / 2];
    secure_fill(random, sizeof random);
    for (int i = 0; i < TOKEN; i++)
        to[i] = "0123456789abcdef"[random[i / 2] >> i % 2 * 4 & 15];
}

static int is_right(const char *password) {
    char kept[SECTOR] = "", hash[HASH];
    size_t size;
    if (file_load(PASSWORD_FILE, kept, sizeof kept, &size) || size != TOKEN + HASH)
        return 0;
    make_hash(kept, password, hash);
    return !memcmp(hash, kept + TOKEN, HASH);
}

// Takes what a line of the request says out of its %20 and the like. Returns 0 if it isn't there or doesn't fit.
static int read_line(const char *request, const char *name, char *to, size_t room) {
    const char *from = line_in(request, name);
    size_t length = 0;
    memset(to, 0, room);
    for (int byte; from && *from > ' ' && length < room - 1; from += byte ? 3 : 1)
        to[length++] = (byte = byte_in(from)) ? byte : *from;
    return from && *from <= ' ';
}

// Gives out the code for the right password. Returns why not, or NULL.
static const char *open_door(const char *request) {
    static int wrong;
    static uint64_t wait_until;
    char password[PASSWORD_ROOM];
    if (ticks < wait_until)
        return "There were too many wrong passwords. Wait a minute.\n";
    if (!read_line(request, "password:", password, sizeof password) || !is_right(password)) {
        if (line_in(request, "password:") && ++wrong == TRIES) {  // other websites can't send this line, so those don't count
            wrong = 0;
            wait_until = ticks + 60 * TICKS_PER_SECOND;
        }
        return "That isn't the password.\n";
    }
    wrong = 0;
    if (!*code)
        make_code(code);
    return NULL;
}

// Types a line in the terminal, in place of what's there already.
static void type(const char *line) {
    keyboard_type((char[]){ KEY_ESCAPE, 0 });
    for (size_t i = 0; line[i]; i++) {
        if ((uint8_t)line[i] >= ' ' && (uint8_t)line[i] < 127)  // the others could be keys like the arrows
            keyboard_type((char[]){ line[i], 0 });
        if (i % 32 == 31)
            job_sleep(3);  // there's only room for 128 keys until the terminal has read them
    }
    keyboard_type("\n");
}

static void send_screen(struct connection *c, const char *request) {
    uint8_t *block = memory_take(WEB_HEADER + DESKTOP_TEXT(ROWS));
    if (block)
        web_answer(c, request, "200 OK", "text/plain; charset=utf-8", block, desktop_text((char *)block + WEB_HEADER, ROWS));
    else
        tcp_answer(c, NULL, NULL, 0);
}

void phone_answer(struct connection *c, const char *request) {
    static const char plain[] = "text/plain";
    if (!starts(request, "post ")) {
        web_answer_text(c, request, "200 OK", "text/html; charset=utf-8", page);
        return;
    }
    const char *what = line_in(request, "do:"), *known = line_in(request, "code:");
    const char *problem = !file_exists(PASSWORD_FILE) ? "This page is closed. To open it, type phone in the terminal on RYGAN's own screen.\n"
        : what && starts(what, "open") ? open_door(request)
        : !*code || !known || memcmp(known, code, TOKEN) ? "Type the password again.\n" : NULL;
    if (problem) {
        web_answer_text(c, request, "403 Forbidden", plain, problem);
        return;
    }
    char line[LINE_SIZE];
    if (what && starts(what, "open")) {
        web_answer_text(c, request, "200 OK", plain, code);
    } else if (what && starts(what, "show")) {
        send_screen(c, request);
    } else if (what && starts(what, "stop")) {
        keyboard_escape = 1;
        keyboard_type((char[]){ KEY_ESCAPE, 0 });
        web_answer_text(c, request, "200 OK", plain, "");
    } else if (what && starts(what, "type") && read_line(request, "line:", line, sizeof line)) {
        type(line);
        web_answer_text(c, request, "200 OK", plain, "");
    } else {
        web_answer_text(c, request, "400 Bad Request", plain, "That line is too long.\n");
    }
}

// Asks for a new password. Returns why there is none, or NULL.
static const char *choose_password(void) {
    char password[PASSWORD_ROOM], again[PASSWORD_ROOM], all[TOKEN + HASH];
    print("Whoever knows it can do everything on RYGAN. So take one that you don't use anywhere else.\n");
    if (!line_secret("New password: ", password, sizeof password))
        return "Nothing has changed.\n";
    if (strlen(password) < SHORTEST)
        return "That's too short. It needs at least 8 characters. Type phone to try again.\n";
    if (!line_secret("Once more: ", again, sizeof again) || !same(password, again))
        return "Those weren't the same, so nothing has changed. Type phone to try again.\n";
    make_code(all);
    make_hash(all, password, all + TOKEN);
    *code = 0;  // whoever is in there has to type the new one
    return file_save(PASSWORD_FILE, all, sizeof all);
}

void phone_command(const char *what) {
    if (begins(what, "off")) {
        *code = 0;
        const char *problem = file_exists(PASSWORD_FILE) ? file_delete(PASSWORD_FILE, 0) : NULL;
        print(problem ? problem : "The page is closed. To open it again, type: phone\n");
        return;
    }
    const char *problem = files_problem() ? files_problem() : network_problem() ? network_problem()
        : !editor_page ? "This needs the desktop.\n" : NULL;
    if (!problem && (begins(what, "new") || !file_exists(PASSWORD_FILE)))
        problem = choose_password();
    if (problem) {
        print(problem);
        return;
    }
    print("Open this page on your phone: ");
    network_print_website();
    print("/phone\nIt stays open, also after a restart. For a new password, type phone new, and to close it, phone off\n");
}
