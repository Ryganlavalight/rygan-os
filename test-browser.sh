#!/bin/sh
# Boots RYGAN with a small website on this computer, and looks at it with RYGAN's browser.
. ./test-tools.sh
python3 -c '
import base64, http.server, struct, time, zlib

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
pages = {
    "/": """<!DOCTYPE html><title>
        First p&aacute;ge </title><script>document.write("<title>WRONG</title>")</script><style>p { color: red }</style>
        <h1>First page</h1><p><a href="folder/../second?x=1&amp;y=2">Second <b>page</b></a></p>
        <img src="/yellow.png" width=100 height=100><img src=blue.jpg width=100 height=100><img src="red.gif" width="100" height="100">
        <blockquote><img src="/yellow.png" width=2000 height=2000></blockquote>""",
    "/second": """<title>Second page</title><p><a href="#the%20end">To the end</a><p>""" + "a line<br>" * 100
        + """<p id="the end"><img src="yellow.png" width="100" height="100"></p>""" + "another line<br>" * 100,
    "/menus": """<title>Menus page</title><nav>one</nav><div><nav>two</nav></div>
        <div class="mw-collapsed"><div class="mw-collapsible-content"><img src="red.gif" width="100" height="100"></div></div>
        <p><img src="yellow.png" width="100" height="100"><table><tr><td><div style="position: absolute">a name on a map</div>
        <table><tr><td><div>left</div><td><div>right</div></table><td><img src="yellow.png" width="100" height="100"></table>""",
    "/hostile": """<title>Hostile page</title><img src=huge.png><img src=half.jpg><img src=loop><img src=file:///x><img src="
        "red.gif width=99999999 height=99999999><img src=yellow.png width=1000%>""" + "<table><tr><td colspan=999 rowspan=999>" * 300
        + "<ul><li>" * 300 + "</b></table></p>" * 300 + "&#999999999;&#0;&nothing;<a href=" + "x" * 9000 + ">x</a><div style=float:right>" * 300,
    "/again": "<title>Second try</title>",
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
        else:
            self.answer(404, "text/html", b"<title>Not here</title>")
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Site)
print(server.server_port, flush=True)
server.serve_forever()' > "$log.1" 2> "$log.2" &
server=$!
trap 'kill $server; rm -f "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
site="10.0.2.2:$(cat "$log.1")"

# Whether the dot at this place on the screen has about this color: 1 or 0 for red, green and blue.
dot() {
    mouse 5 5 false && sleep 0.5 && echo "screendump $log.3" && sleep 0.5
    python3 -c '
import sys
name, x, y, color = sys.argv[1:]
data = open(name, "rb").read()[-1280 * 800 * 3:]
at = (int(y) * 1280 + int(x)) * 3
found = "".join(str(value // 128) for value in data[at:at + 3])
if found != color:
    sys.exit(f"FAILED: the dot at {x} {y} is {found}, not {color}")' "$log.3" "$@"
}

# How much memory is free, the last time that someone typed mem.
free() {
    grep -a "MB free.$" "$log" | tail -n 1
}

# The first click is between two words of a link. The second page gets copied, and its first line goes to the terminal.
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 2 && app 1 && line "mem" && saw 1 "MB, .*MB free.$" && free > "$log.4" &&
        line "browse $site" && saw 1 "^First page$" && line "$site" && saw 2 "^First page$" && sleep 1 &&
        dot 174 236 110 && dot 274 236 001 && dot 374 236 100 && dot 374 400 110 &&
        click 176 166 && saw 1 "^Second page$" && dot 222 154 000 &&
        press ctrl-a ctrl-c alt-1 && sleep 0.5 && letters "say " && press ctrl-v ret && saw 1 "^To the end$" && press alt-4 &&
        sleep 0.5 && click 150 114 && dot 222 154 110 &&
        mouse 500 400 false && wheel down 3 && dot 222 154 000 && press backspace && sleep 0.5 && click 150 114 &&
        dot 222 154 110 && press backspace && press backspace && saw 3 "^First page$" && dot 174 236 110 &&
        press backspace && saw 2 "^Browser$" &&
        line "$site/menus" && saw 1 "^Menus page$" && dot 174 140 110 && dot 250 300 110 && dot 335 300 110 &&
        click 220 114 && dot 174 140 000 &&
        line "$site/hostile" && saw 1 "^Hostile page$" && sleep 1 &&
        line "$site/slow" && sleep 1 && press esc && line "$site/nothing" && saw 1 "^Not here$" &&
        line "$site/again" && saw 1 "^Second try$" &&
        line "$site/text" && saw 1 "^http://$site/text$" && line "$site/file" && saw 1 "^A file$" &&
        line "$site/blue.jpg" && saw 1 "^http://$site/blue.jpg$" && dot 130 110 001 &&
        line "10.0.2.2:1" && saw 1 "^That didn't work$" &&
        line "$site/busy" && sleep 3 && click 935 43 && sleep 0.5 && app 4 && saw 3 "^Browser$" && click 935 43 && sleep 0.5 &&
        line "mem" && sleep 1 && line "uptime" && saw 1 "running for" && free > "$log.5"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000

if ! grep -q "running for" "$log" || grep -q "WRONG" "$log" || ! cmp "$log.4" "$log.5"; then
    echo "FAILED. The log:"
    cat "$log" "$log.2"
    exit 1
fi
echo "RYGAN's browser shows pages with links and pictures, and nasty pages can't break it."
