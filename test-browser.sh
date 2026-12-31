#!/bin/sh
# Boots RYGAN with a small website on this computer, and looks at it with RYGAN's browser.
. ./test-tools.sh
python3 -c '
import base64, gzip, http.server, json, struct, time, zlib

def part(name, data):
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

def png(color, wide=8, high=8):
    dots = zlib.compress((b"\0" + bytes(color) * 8) * 8)
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", wide, high, 8, 2, 0, 0, 0)) + part(b"IDAT", dots) + part(b"IEND", b"")

jpeg = base64.b64decode(
    "/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAA0JCgsKCA0LCgsODg0PEyAVExISEyccHhcgLikxMC4pLSwzOko+MzZGNywtQFdBRkxOUlNSMj5aYVpQYEpRUk//2wBD"
    "AQ4ODhMREyYVFSZPNS01T09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT0//wgARCAAQABADASIAAhEBAxEB/8QAFQAB"
    "AQAAAAAAAAAAAAAAAAAAAAX/xAAVAQEBAAAAAAAAAAAAAAAAAAADBv/aAAwDAQACEAMQAAABgCkH/8QAFBABAAAAAAAAAAAAAAAAAAAAIP/aAAgBAQABBQIf/8QA"
    "FBEBAAAAAAAAAAAAAAAAAAAAAP/aAAgBAwEBPwF//8QAFBEBAAAAAAAAAAAAAAAAAAAAAP/aAAgBAgEBPwF//8QAFBABAAAAAAAAAAAAAAAAAAAAIP/aAAgBAQAG"
    "PwIf/8QAFBABAAAAAAAAAAAAAAAAAAAAIP/aAAgBAQABPyEf/9oADAMBAAIAAwAAABD7/8QAFBEBAAAAAAAAAAAAAAAAAAAAAP/aAAgBAwEBPxB//8QAFBEBAAAA"
    "AAAAAAAAAAAAAAAAAP/aAAgBAgEBPxB//8QAFBABAAAAAAAAAAAAAAAAAAAAIP/aAAgBAQABPxAf/9k=")
gif = base64.b64decode("R0lGODdhAQABAIEAAP8AAAAAAAAAAAAAACwAAAAAAQABAAAIBAABBAQAOw==")
webp = base64.b64decode("UklGRhwAAABXRUJQVlA4TBAAAAAvB8ABAAfQ/+h//wMR0f8A")
svg = b"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10"><path d="M0 0h10v10z" fill="#f0f"/><circle cx="2" cy="8" r="2"/></svg>"""
places = "".join(f"img:nth-of-type({i + 1}) {{ left: {100 + 150 * i}px }}" for i in range(5))
pages = {
    "/": """<!DOCTYPE html><title>
        First p&aacute;ge </title><link rel=stylesheet href=style.css>
        <script>document.write("<title>WRONG</title>")</script><style>a { color: red }</style>
        <a href="folder/../second?x=1&amp;y=2">Second <b>page</b></a>
        <img src="/yellow.png"><img src=blue.jpg><img src="red.gif"><img src="cyan.webp"><img src="purple.svg">
        <p>The mouse goes here</p><label for=on>Menu</label><input type=checkbox id=on><nav></nav>""",
    "/style.css": """@import "more.css"; body { margin: 0 } a, img, p, label, nav { position: absolute; margin: 0 }
        a { left: 100px; top: 100px; font: 16px sans-serif } img { top: 200px; width: 100px; height: 100px }
        p { left: 100px; top: 400px; width: 200px; height: 60px; background: #00f } p:hover { background: #0f0 }
        label { left: 400px; top: 400px } nav { display: none; right: 0; top: 400px; width: 25%; height: 60px; background: #ff0 }
        :checked + nav { display: block } @media (max-width: 1000px) { body { background: #f0f } }""" + places,
    "/more.css": "@import \"style.css\"; input { display: none }",
    "/second": """<title>Second page</title><style>body { font: 16px/20px sans-serif } b { position: fixed; right: 0; top: 0;
        width: 50px; height: 50px; background: red }</style><b></b><p><a href="#the%20end">To the end</a><p>""" + "a line<br>" * 100
        + """<p id="the end"><img src="yellow.png" width="100" height="100"></p>""" + "another line<br>" * 100,
    "/hostile": """<title>Hostile page</title><img src=huge.png><img src=half.jpg><img src=loop><img src=file:///x>
        <img src=red.gif width=99999999 height=99999999><img src=yellow.png width=1000%><style>@import url(style.css);
        * { width: calc(""" + "(" * 9000 + "1px" + "; margin: -1e30px; font-size: 1e30px; --a: var(--b) var(--b); --b: var(--a) var(--a) }"
        + " >" * 9000 + "a {</style>" + "<table><tr><td colspan=999 rowspan=999>" * 300 + "<ul><li>" * 300 + "</b></table></p>" * 300
        + "&#999999999;&#0;&nothing;<a href=" + "x" * 9000 + ">x</a><div style=float:right>" * 300 + "<svg>" * 300,
    "/login": """<title>Log in</title><form method=post><input name=user autofocus><p><input name=password type=password><p><select name=for>
        <option>Today<option value=always>All days</select><p><label><input type=checkbox name=sure>Sure</label><p><button name=go>Go</button></form>""",
    "/again": "<title>Second try</title>",
    "/scripts": """<title>Scripts</title><style>button, input { position: fixed; left: 100px; top: 100px; width: 200px; height: 50px }
        input { top: 200px }</style><button>Click</button><script>
        document.querySelector("button").onclick = event => document.title = `Clicked at ${event.offsetX > 0}`;
        document.body.oninput = event => document.title = `Typed ${event.target.value}`;
        document.cookie = "mine=1";
        const home = fetch(`http://127.0.0.1:${location.port}/ask`, { mode: "no-cors" }).then(() => "open", () => "safe");
        fetch("/ask", { method: "PUT", headers: { "X-Word": "very" }, body: "fine" }).then(answer => answer.json()).then(async all => {
            localStorage.visits = Number(localStorage.visits || 0) + 1;
            document.body.insertAdjacentHTML("beforeend", "<input autofocus>");
            document.title = `Visit ${localStorage.visits} is ${all.word} with ${all.cookie}, home is ${await home}`;
        });</script>""",
    "/endless": "<title>Endless page</title><script>for (;;);</script>",
    "/busy": "<title>Busy page</title>" + "<div style=float:right>x" * 200000,
}

class Site(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    has_time = False
    def answer(self, status, kind, data, *more):
        self.send_response(status)
        for name, value in ("Content-Type", kind), ("Content-Length", str(len(data))), *more:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(data)
    def do_GET(self):
        if self.path == "/slow":
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<title>WRONG</title>")
            time.sleep(60)
        elif self.path == "/again" and not Site.has_time:
            Site.has_time = True
            self.answer(429, "text/html", b"<title>WRONG</title>", ("Retry-After", "1"))
        elif self.path in ("/second?x=1&y=2", "/loop"):
            self.answer(302, "text/html", b"", ("Location", "second" if self.path != "/loop" else "loop"))
        elif self.path.endswith(".css"):
            assert "gzip" in self.headers["Accept-Encoding"]
            self.answer(200, "text/css", gzip.compress(pages[self.path].encode()), ("Content-Encoding", "gzip"))
        elif self.path == "/home":
            knows_you = self.headers["Cookie"] == "session=7f3a"
            self.answer(200, "text/html", b"<title>Hello Ada</title>" if knows_you else b"<title>Who are you</title>")
        elif self.path in pages:
            self.answer(200, "text/html; charset=utf-8", pages[self.path].encode())
        elif self.path == "/text":
            self.answer(200, "text/plain", b"<title>WRONG</title>")
        elif self.path == "/file":
            self.answer(200, "application/zip", b"PK")
        elif self.path == "/yellow.png":
            self.answer(200, "image/png", png((255, 255, 0)))
        elif self.path == "/huge.png":
            self.answer(200, "image/png", png((255, 0, 0), 65000, 65000))
        elif self.path in ("/blue.jpg", "/half.jpg"):
            self.answer(200, "image/jpeg", jpeg if self.path == "/blue.jpg" else jpeg[:300])
        elif self.path == "/red.gif":
            self.answer(200, "image/gif", gif)
        elif self.path == "/cyan.webp":
            self.answer(200, "image/webp", webp)
        elif self.path == "/purple.svg":
            self.answer(200, "image/svg+xml", svg)
        else:
            self.answer(404, "text/html", b"<title>Not here</title>")
    def do_PUT(self):
        word = self.headers["X-Word"] + " " + self.rfile.read(int(self.headers["Content-Length"])).decode()
        self.answer(200, "application/json", json.dumps({"word": word, "cookie": self.headers["Cookie"]}).encode())
    def do_POST(self):
        data, host = self.rfile.read(int(self.headers["Content-Length"])), "http://" + self.headers["Host"]
        if (data, self.headers["Origin"]) == (b"user=Ada+B&password=p%2Fw&for=always&sure=on&go=", host):
            self.answer(303, "text/html", b"", ("Location", "home"), ("Set-Cookie", "session=7f3a; Max-Age=999; HttpOnly; SameSite=Strict"))
        else:
            self.answer(403, "text/html", b"<title>WRONG</title>" + data)
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Site)
print(server.server_port, flush=True)
server.serve_forever()' > "$log.1" 2> "$log.2" &
server=$!
trap 'kill $server; rm -f "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
site="203.0.113.2:$(cat "$log.1")"  # as if it was on the internet, so that this computer's own address stands for one at home

# Whether the dot at this place on the screen has about this color: 1 or 0 for red, green and blue. A slow browser gets time.
dot() {
    for try in 1 2 3 4 5 6 7 8; do
        sleep 0.5 && echo "screendump $log.3" && sleep 0.5
        found=$(python3 -c '
import sys
name, x, y = sys.argv[1:]
data = open(name, "rb").read()[-1280 * 800 * 3:]
at = (int(y) * 1280 + int(x)) * 3
print("".join(str(value // 128) for value in data[at:at + 3]))' "$log.3" "$1" "$2")
        [ "$found" = "$3" ] && return
    done
    echo "FAILED: the dot at $1 $2 is $found, not $3" >&2
    return 1
}

# How much memory is free, the last time that someone typed mem.
free() {
    grep -a "MB free.$" "$log" | tail -n 1
}

# The page starts at 0 56 on the screen, or at 101 103 when the window is smaller. The browser's first window is only there
# because RYGAN keeps the browser in memory from then on. The second page gets copied, and its first line goes to the terminal.
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 2 && app 4 && saw 1 "^Browser$" && click 1260 12 && sleep 0.5 &&
        app 1 && line "mem" && saw 1 "MB, .*MB free.$" && free > "$log.4" &&
        line "browse $site" && saw 1 "^First páge$" && line "$site" && saw 2 "^First páge$" && sleep 1 &&
        dot 150 306 110 && dot 300 306 001 && dot 450 306 100 && dot 600 306 011 && dot 780 270 101 && dot 720 330 000 &&
        mouse 150 480 false && dot 280 470 010 && mouse 5 5 false && dot 280 470 001 &&
        dot 1100 480 111 && click 410 465 && dot 1100 480 110 &&
        click 1228 12 && sleep 0.5 && dot 800 700 101 && dot 800 530 110 && click 882 58 && sleep 0.5 && dot 800 700 111 &&
        click 155 165 && saw 1 "^Second page$" && dot 60 300 111 && dot 1260 70 100 &&
        press ctrl-a ctrl-c alt-1 && sleep 0.5 && letters "say " && press ctrl-v ret && saw 1 "^To the end$" && press alt-4 &&
        sleep 0.5 && click 30 82 && dot 60 80 110 && dot 1260 70 100 &&
        mouse 500 400 false && wheel down 3 && dot 60 80 111 && press backspace && sleep 0.5 && click 30 82 &&
        dot 60 80 110 && press backspace && press backspace && saw 3 "^First páge$" && dot 150 306 110 &&
        click 60 40 && saw 2 "^Second page$" && press backspace && saw 4 "^First páge$" && press f5 && saw 5 "^First páge$" &&
        press backspace && saw 2 "^Browser$" &&
        line "$site/hostile" && saw 1 "^Hostile page$" && sleep 1 &&
        line "$site/slow" && sleep 1 && press esc && line "$site/nothing" && saw 1 "^Not here$" &&
        line "$site/again" && saw 1 "^Second try$" &&
        line "$site/text" && saw 1 "^http://$site/text$" && line "$site/file" && saw 1 "^A file$" &&
        line "$site/blue.jpg" && saw 1 "^http://$site/blue.jpg$" && dot 640 64 001 &&
        line "203.0.113.2:1" && saw 1 "^That didn't work$" &&
        line "$site/home" && saw 1 "^Who are you$" && line "$site/login" && saw 1 "^Log in$" && sleep 1 &&
        letters "Ada X" && press backspace && letters "B" && press tab && letters "p/w" && press tab a tab spc ret && saw 1 "^Hello Ada$" &&
        click 1260 12 && sleep 0.5 && line "browse $site/home" && saw 2 "^Hello Ada$" && click 1260 12 && sleep 0.5 &&
        line "delete settings/cookies" && line "browse $site/home" && saw 2 "^Who are you$" &&
        line "$site/scripts" && saw 1 "^Visit 1 is very fine with mine=1, home is safe$" && sleep 1 && letters "hi" && saw 1 "^Typed hi$" &&
        click 200 180 && saw 1 "^Clicked at true$" && press ctrl-l && line "$site/endless" && saw 1 "^Endless page$" && sleep 11 &&
        line "$site/scripts" && saw 1 "^Visit 2 is very fine with mine=1, home is safe$" && sleep 1 && press ctrl-l &&
        line "$site/busy" && sleep 3 && click 1260 12 && sleep 0.5 && app 4 && saw 3 "^Browser$" && click 1260 12 && sleep 0.5 &&
        line "mem" && sleep 1 && line "uptime" && saw 1 "running for" && free > "$log.5"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000,net=203.0.113.0/24

if ! grep -q "running for" "$log" || grep -q "WRONG" "$log" || ! cmp "$log.4" "$log.5"; then
    echo "FAILED. The log:"
    cat "$log" "$log.2"
    exit 1
fi
echo "RYGAN's browser shows pages with styles, pictures and menus, runs scripts, logs in to a website, and nasty pages can't break it."
