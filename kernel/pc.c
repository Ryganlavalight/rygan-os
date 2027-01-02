// The page at /pc on RYGAN's website, where your PC sends files to RYGAN's disk and gets them back. It asks for a code that
// only RYGAN's screen shows, because everyone on your network can open the page.
// shortcut: no encryption, so someone who listens in on your network could read along, use TLS if RYGAN ever leaves your home
#include "kernel.h"

#define TRIES 10  // how many wrong codes it takes until the page closes

static const char page[] =
    "<!DOCTYPE html>\n"
    "<html lang=en>\n"
    "<meta charset=utf-8>\n"
    "<meta name=viewport content='width=device-width'>\n"
    "<title>RYGAN</title>\n"
    "<link rel=icon href=data:,>\n"
    "<style>\n"
    ":root { color-scheme: dark }\n"
    "body { background: #000; color: #aaa; font: 16px/1.5 monospace; max-width: 50em; margin: auto; padding: 1em }\n"
    "h1, h2 { color: #4c4; font-size: 1.2em; margin: 1.5em 0 .5em }\n"
    "h1 { font-size: 1.6em; margin: 0 }\n"
    "input, textarea, button { font: inherit; color: #fff; background: #111; border: 1px solid #666; padding: .3em .6em }\n"
    "input, button { margin: .2em 0 }\n"
    "button { cursor: pointer }\n"
    "button:hover { border-color: #4c4 }\n"
    "textarea { box-sizing: border-box; width: 100%; height: 40vh; white-space: pre; overflow: auto }\n"
    "td { padding: 0 .8em 0 0 }\n"
    "td:first-child { overflow-wrap: anywhere }\n"
    "#news { position: sticky; top: 0; background: #000; color: #fff; min-height: 1.5em; padding: .3em 0; margin: 0 }\n"
    "</style>\n"
    "<h1>RYGAN</h1>\n"
    "<p id=news role=status></p>\n"
    "<form id=door>\n"
    "<p>Here you send files to RYGAN and get them back. Type <b>pc</b> in RYGAN's terminal, and it shows you a code.</p>\n"
    "<label>Code <input id=code size=8 inputmode=numeric autocomplete=off autofocus></label> <button>Open</button>\n"
    "</form>\n"
    "<main hidden>\n"
    "<form id=paper>\n"
    "<h2>Paste code or text</h2>\n"
    "<p><label>Name <input id=name size=20 placeholder=hello.c autocomplete=off autocapitalize=off spellcheck=false></label>\n"
    "<button>Save on RYGAN</button></p>\n"
    "<textarea id=text aria-label='Code or text' autocapitalize=off spellcheck=false></textarea>\n"
    "</form>\n"
    "<h2>Send files</h2>\n"
    "<p>Drop them anywhere on this page, or choose them here:</p>\n"
    "<input id=files type=file multiple aria-label='Files to send'>\n"
    "<h2>Save everything</h2>\n"
    "<p><button id=backup>Save all files on this PC</button> You get one ZIP file with all of them.</p>\n"
    "<p><label>Put the files from such a ZIP back on RYGAN: <input id=back type=file accept=.zip></label></p>\n"
    "<h2>Files on RYGAN</h2>\n"
    "<p id=place></p>\n"
    "<table></table>\n"
    "</main>\n"
    "<script>\n"
    "const find = what => document.querySelector(what), news = find('#news'), text = find('#text'), table = find('table');\n"
    "let code = '', folder = '', most = 0, busy = false;\n"
    "let known = '';  // the text from the box that RYGAN has already\n"
    "\n"
    "async function ask(what, name, body) {\n"
    "  const answer = await fetch('/pc', { method: 'POST', headers: { code, do: what, name }, body })\n"
    "    .catch(() => { throw `RYGAN doesn't answer. Is it running?`; });\n"
    "  if (answer.status == 403) show(false);\n"
    "  if (!answer.ok && answer.status != 409) throw await answer.text();\n"
    "  return answer;\n"
    "}\n"
    "\n"
    "function show(open) {\n"
    "  find('main').hidden = !open;\n"
    "  find('#door').hidden = open;\n"
    "}\n"
    "\n"
    "async function run(action) {\n"
    "  if (busy) return;\n"
    "  busy = true;\n"
    "  try { await action(); } catch (problem) { news.textContent = problem; }\n"
    "  busy = false;\n"
    "}\n"
    "\n"
    "function button(label, action) {\n"
    "  const it = document.createElement('button');\n"
    "  it.textContent = label;\n"
    "  it.onclick = () => run(action);\n"
    "  return it;\n"
    "}\n"
    "\n"
    "const size = n => n < 1000 ? n + ' bytes' : n < 1e6 ? Math.ceil(n / 1024) + ' KB' : (n / 1048576).toFixed(1) + ' MB';\n"
    "\n"
    "async function list(to) {\n"
    "  const lines = (await (await ask('list', to)).text()).split('\\n');\n"
    "  most = parseInt(lines.shift());\n"
    "  lines.pop();\n"
    "  folder = to;\n"
    "  find('#place').textContent = folder ? 'Folder: ' + folder : lines.length ? '' : 'There are none yet.';\n"
    "  table.replaceChildren();\n"
    "  const row = (...cells) => {\n"
    "    const it = table.insertRow();\n"
    "    cells.forEach(cell => it.insertCell().append(cell));\n"
    "    it.lastChild.colSpan = 5 - cells.length;\n"
    "  };\n"
    "  if (folder) row(button('Back', () => list(folder.replace(/[^/]*.$/, ''))));\n"
    "  for (const line of lines) {\n"
    "    const [, bytes, name] = line.match(/(\\d+) (.*)/);\n"
    "    if (name.endsWith('/')) row(button(name, () => list(folder + name)));\n"
    "    else row(name, size(bytes), button('Download', () => download(name)),\n"
    "      bytes < 1e6 && !name.endsWith(' (program)') ? button('Open', () => open(name)) : '');\n"
    "  }\n"
    "}\n"
    "\n"
    "function keep(blob, name) {\n"
    "  const link = document.createElement('a');\n"
    "  link.href = URL.createObjectURL(blob);\n"
    "  link.download = name;\n"
    "  link.click();\n"
    "  news.textContent = `Downloaded ${name}.`;\n"
    "}\n"
    "\n"
    "async function download(name) {\n"
    "  keep(await (await ask('load', folder + name)).blob(), name);\n"
    "}\n"
    "\n"
    "async function backup() {\n"
    "  const broken = 'Not all of it arrived, so there is no backup. Close the programs on RYGAN and try again.';\n"
    "  news.textContent = 'Getting all files...';\n"
    "  const zip = await (await ask('backup', '')).blob().catch(() => { throw broken; });\n"
    "  const end = new DataView(await zip.slice(-22).arrayBuffer());\n"
    "  if (zip.size < 22 || end.getUint32(0) != 0x504b0506) throw broken;  // that's how a whole ZIP ends\n"
    "  const now = new Date(), two = n => String(n).padStart(2, 0);\n"
    "  keep(zip, `rygan-${now.getFullYear()}-${two(now.getMonth() + 1)}-${two(now.getDate())}.zip`);\n"
    "}\n"
    "\n"
    "async function putBack(zip) {\n"
    "  const wrong = 'RYGAN can only put back a ZIP that comes from this page, just as it was.';\n"
    "  const end = zip.size < 22 ? null : new DataView(await zip.slice(-22).arrayBuffer());\n"
    "  if (!end || end.getUint32(0) != 0x504b0506) throw wrong;\n"
    "  const count = end.getUint16(10, true), start = end.getUint32(16, true), files = [];\n"
    "  const all = new DataView(await zip.slice(start, -22).arrayBuffer());\n"
    "  for (let i = 0, at = 0; i < count; i++) {\n"
    "    if (at + 46 > all.byteLength || all.getUint32(at) != 0x504b0102 || all.getUint16(at + 10, true)) throw wrong;\n"
    "    const bytes = all.getUint32(at + 24, true), length = all.getUint16(at + 28, true), place = all.getUint32(at + 42, true);\n"
    "    const name = String.fromCharCode(...new Uint8Array(all.buffer, at + 46, length));  // the bytes, as RYGAN has them\n"
    "    files.push({ name, bytes, body: zip.slice(place + 30 + length, place + 30 + length + bytes) });\n"
    "    at += 46 + length + all.getUint16(at + 30, true) + all.getUint16(at + 32, true);\n"
    "  }\n"
    "  if (!confirm(`Put ${files.length} files back? What RYGAN has in files with the same names becomes an older version of them.`)) return;\n"
    "  for (const [i, { name, bytes, body }] of files.entries()) {\n"
    "    news.textContent = `Putting back ${i + 1} of ${files.length}...`;\n"
    "    if (!(i % 20) || bytes > 1e6) await list(folder);\n"
    "    if (bytes > most) throw `Stopped after ${i} files: RYGAN only has room for ${size(most)}, and the next one is bigger.`;\n"
    "    await ask('replace', name, body);\n"
    "  }\n"
    "  await list(folder);\n"
    "  news.textContent = `RYGAN has ${files.length} files back.`;\n"
    "}\n"
    "\n"
    "async function open(name) {\n"
    "  if (text.value != known && !confirm(`You haven't saved what's in the box. Put ${name} there anyway?`)) return;\n"
    "  const content = await (await ask('load', folder + name)).text();\n"
    "  if (/[\\0\\ufffd]/.test(content)) throw `${name} isn't text, so you can only download it.`;\n"
    "  text.value = content;\n"
    "  known = text.value;\n"
    "  find('#name').value = name;\n"
    "  text.scrollIntoView({ block: 'center' });\n"
    "  news.textContent = `This is ${name}.`;\n"
    "}\n"
    "\n"
    "async function save(name, body) {\n"
    "  name = name.trim().replace(/ (?!\\(program\\)$)|[^ -~]/g, '-');  // RYGAN's commands can't take names with spaces\n"
    "  if (!name) throw 'Type a name for it, like hello.c';\n"
    "  name = folder + name;\n"
    "  news.textContent = `Sending ${name}...`;\n"
    "  await list(folder);  // so that RYGAN checks the code before it gets something big\n"
    "  if (body.size > most) throw `${name} is too big. RYGAN has room for ${size(most)}.`;\n"
    "  if ((await ask('save', name, body)).status == 409) {\n"
    "    if (!confirm(`RYGAN already has a file with the name ${name}. Replace it?`)) throw `RYGAN kept its own ${name}.`;\n"
    "    await ask('replace', name, body);\n"
    "  }\n"
    "  await list(folder);\n"
    "  news.textContent = `RYGAN has saved ${name}.`;\n"
    "  if (name.endsWith('.c')) news.append(` To compile and run it, type this in its terminal: run ${name}`);\n"
    "}\n"
    "\n"
    "async function send(files) {\n"
    "  for (const file of files) await save(file.name, file);\n"
    "  if (files.length > 1) news.textContent = `RYGAN has saved ${files.length} files.`;\n"
    "}\n"
    "\n"
    "find('#door').onsubmit = event => {\n"
    "  event.preventDefault();\n"
    "  code = find('#code').value.replace(/\\D/g, '');\n"
    "  run(async () => { await list(folder); show(true); news.textContent = ''; });\n"
    "};\n"
    "find('#paper').onsubmit = event => {\n"
    "  event.preventDefault();\n"
    "  const content = text.value, body = new Blob([content.replace(/[^\\n]$/, '$&\\n')]);\n"
    "  run(async () => { await save(find('#name').value, body); known = content; });\n"
    "};\n"
    "find('#backup').onclick = () => run(backup);\n"
    "find('#back').onchange = event => {\n"
    "  const zip = event.target.files[0];\n"
    "  event.target.value = '';\n"
    "  if (zip) run(() => putBack(zip));\n"
    "};\n"
    "find('#files').onchange = event => {\n"
    "  const files = [...event.target.files];\n"
    "  event.target.value = '';  // so that you can choose the same one again\n"
    "  run(() => send(files));\n"
    "};\n"
    "ondragover = event => { if (event.dataTransfer.types.includes('Files')) event.preventDefault(); };\n"
    "ondrop = event => {\n"
    "  const files = [...event.dataTransfer.files];\n"
    "  if (files.length) event.preventDefault();\n"
    "  if (!files.length || find('main').hidden) return;\n"
    "  const folder = [...event.dataTransfer.items].map(item => item.webkitGetAsEntry()).find(entry => entry?.isDirectory);\n"
    "  run(() => {\n"
    "    if (folder) throw `${folder.name} is a folder. Send the files in it instead.`;\n"
    "    return send(files);\n"
    "  });\n"
    "};\n"
    "</script>\n";

static uint32_t code;  // 0 while the page is closed
static int wrong;      // how many wrong ones there were

void pc_close(void) {
    code = 0;
    print("The page is closed. To open it again, type: pc\n");
}

void pc_open(void) {
    const char *problem = files_problem() ? files_problem() : network_problem();
    if (problem) {
        print(problem);
        return;
    }
    if (!code) {
        wrong = 0;
        code = 100000 + secure_random() % 900000;
    }
    print("Open this page on your PC or phone: ");
    network_print_website();
    print("/pc\nIt asks for this code: ");
    print_number(code);
    print("\nIt stays open until RYGAN restarts, or until you type: pc off\n");
}

static uint64_t number_in(const char *request, const char *name) {
    const char *text = line_in(request, name);
    uint64_t number = 0;
    for (; text && *text >= '0' && *text <= '9' && number < 1ull << 40; text++)
        number = number * 10 + *text - '0';
    return number;
}

// Returns why this request gets nothing, or NULL.
static const char *check(const char *request) {
    if (!code)
        return "This page is closed. To open it, type pc in RYGAN's terminal.\n";
    if (number_in(request, "code:") == code)
        return NULL;
    // Other websites can make your browser ask as well, but not with this line. So that doesn't count.
    if (!line_in(request, "code:") || ++wrong < TRIES)
        return "That isn't the code. Type pc in RYGAN's terminal to see it.\n";
    code = 0;
    return "There were too many wrong codes. Type pc in RYGAN's terminal to get a new one.\n";
}

static char *add_line(char *to, uint64_t number, const char *name) {
    char text[21] = { 0 };
    const char *start = digits(text + 20, number, 10);
    memcpy(to, start, strlen(start));
    to += strlen(start);
    *to++ = ' ';
    memcpy(to, name, strlen(name));
    to += strlen(name);
    *to++ = '\n';
    return to;
}

// Sends how big a new file can be, and then what's in a folder.
static void send_list(struct connection *c, const char *request, const char *folder) {
    struct item *items = memory_take(FILES * sizeof *items);
    const size_t count = items ? folder_list(folder, items) : 0;
    uint8_t *block = items ? memory_take(WEB_HEADER + (count + 1) * (NAME_ROOM + 24)) : NULL;
    if (block) {
        uint64_t files, room = (uint64_t)disk_sectors * SECTOR - files_size(&files), most = memory_left / 2;
        char *start = (char *)block + WEB_HEADER, *end = add_line(start, most < room ? most : room, "");
        for (size_t i = 0; i < count; i++)
            end = add_line(end, items[i].size, items[i].name);
        web_answer(c, request, "200 OK", "text/plain; charset=utf-8", block, end - start);
    } else {
        tcp_answer(c, NULL, NULL, 0);
    }
    if (items)
        memory_give_back(items);
}

// Reads what comes after the header. Returns NULL if it doesn't arrive, or if there isn't enough memory for it.
static char *receive(struct connection *c, size_t size) {
    uint8_t *data = memory_take(size + 1);
    for (size_t at = 0, more; data && at < size; at += more) {
        if (tcp_read(c, data + at, size - at, &more) != TCP_GOES_ON) {
            memory_give_back(data);
            return NULL;
        }
        if (!more)
            job_sleep(1);
    }
    return (char *)data;
}

static uint32_t checksum(const uint8_t *data, size_t size) {  // the one that ZIP files have, CRC-32
    static uint32_t steps[256];
    for (uint32_t i = 0; !steps[255] && i < 256; i++) {
        uint32_t step = i;
        for (int bit = 0; bit < 8; bit++)
            step = step >> 1 ^ (step & 1 ? 0xedb88320 : 0);
        steps[i] = step;
    }
    uint32_t sum = -1;
    for (size_t i = 0; i < size; i++)
        sum = sum >> 8 ^ steps[(uint8_t)(sum ^ data[i])];
    return ~sum;
}

// Sends all of your files as one ZIP file, without making them smaller. What's in the trash, older versions, RYGAN itself and your
// logins stay out of it. The end only comes if everything before it did, and the page looks for that.
// shortcut: each file has to fit into the memory and all of them into 4 GB, do it piece by piece when someone's don't
static void send_backup(struct connection *c, const char *request) {
    enum { START = 30, ENTRY = 46, END = 22 };      // how long each of these is
    static const uint8_t start[6] = { 'P', 'K', 3, 4, 20 }, entry[8] = { 'P', 'K', 1, 2, 20, 0, 20 }, end[10] = { 'P', 'K', 5, 6 };
    static const char header[] = "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nConnection: close\r\n\r\n";
    uint64_t count, at = 0;
    if (files_size(&count) >> 32) {
        web_answer_text(c, request, "400 Bad Request", "text/plain", "These are more than 4 GB, and that's too much for a ZIP file.\n");
        return;
    }
    uint8_t *list = memory_take(FILES * (ENTRY + NAME_ROOM) + END), *to = list;
    char name[NAME_ROOM];
    int works = list && tcp_write(c, (const uint8_t *)header, sizeof header - 1);
    count = 0;
    for (size_t place = 0; works && files_next(&place, name);) {
        if (begins(name, OWN) || same(name, SETTINGS "cookies"))
            continue;
        const uint32_t length = strlen(name), when = clock_for_zip(file_changed(name));
        uint8_t *data = NULL;
        size_t size;
        const char *problem = NULL;
        for (int tries = 0; tries < 3 && (!data || problem); tries++) {  // someone may make it bigger in between
            if (data)
                memory_give_back(data);
            file_load(name, NULL, 0, &size);
            const size_t room = (size + SECTOR - 1) / SECTOR * SECTOR;
            data = memory_take(START + NAME_ROOM + room);
            problem = data ? file_load(name, data + START + NAME_ROOM, room, &size) : NULL;
        }
        if (data && !problem) {
            uint8_t *const first = data + NAME_ROOM - length;  // the name and the file come right behind this
            const uint32_t facts[4] = { when, checksum(data + START + NAME_ROOM, size), size, size }, from = at;
            const uint16_t is_utf8 = 1 << 11, name_size = length;
            memcpy(first, start, sizeof start);
            memcpy(first + 6, &is_utf8, 2);
            memcpy(first + 10, facts, sizeof facts);
            memcpy(first + 26, &name_size, 2);
            memcpy(first + START, name, length);
            memcpy(to, entry, sizeof entry);
            memcpy(to + 8, &is_utf8, 2);
            memcpy(to + 12, facts, sizeof facts);
            memcpy(to + 28, &name_size, 2);
            memcpy(to + 42, &from, 4);
            memcpy(to + ENTRY, name, length);
            to += ENTRY + length;
            at += START + length + size;
            count++;
            works = tcp_write(c, first, START + length + size);
        } else {
            works = 0;
        }
        if (data)
            memory_give_back(data);
    }
    if (!works) {
        if (list)
            memory_give_back(list);
        tcp_close(c);
        return;
    }
    const uint32_t list_size = to - list, list_at = at;
    const uint16_t both[2] = { count, count };
    memcpy(to, end, sizeof end);
    memcpy(to + 8, both, 4);
    memcpy(to + 12, &list_size, 4);
    memcpy(to + 16, &list_at, 4);
    tcp_answer(c, list, list, list_size + END);
}

void pc_answer(struct connection *c, const char *request) {
    if (!starts(request, "post ")) {
        web_answer_text(c, request, "200 OK", "text/html; charset=utf-8", page);
        return;
    }
    const char *problem = check(request), *status = "400 Bad Request";
    if (problem) {
        web_answer_text(c, request, "403 Forbidden", "text/plain", problem);
        return;
    }
    char name[NAME_ROOM] = "";
    const char *what = line_in(request, "do:"), *from = line_in(request, "name:");
    size_t length = 0;
    while (from && (uint8_t)from[length] >= ' ' && length < NAME_ROOM)
        length++;
    if (length < NAME_ROOM)
        memcpy(name, from, length);
    const size_t size = number_in(request, "content-length:");
    char *data = receive(c, size);
    if (!what || !data) {
        if (data)
            memory_give_back(data);
        tcp_answer(c, NULL, NULL, 0);
        return;
    }
    editor_save();  // so that your PC gets the newest text, or the editor doesn't put its own in place of the new file
    if (starts(what, "list")) {
        send_list(c, request, name);
    } else if (starts(what, "backup")) {
        send_backup(c, request);
    } else if (starts(what, "load") && file_exists(name)) {
        web_answer_file(c, request, "application/octet-stream", name);
    } else {
        const int replaces = starts(what, "replace");
        if (length >= NAME_ROOM) {
            problem = "That name is too long.\n";
        } else if (!replaces && !starts(what, "save")) {
            problem = "There is no file with that name.\n";
        } else if (!replaces && file_exists(name)) {
            problem = "There already is a file with that name.\n";
            status = "409 Conflict";
        } else {
            problem = (replaces ? file_replace : file_save)(name, data, size);
        }
        web_answer_text(c, request, problem ? status : "200 OK", "text/plain", problem ? problem : "Saved.\n");
    }
    memory_give_back(data);
}
