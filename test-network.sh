#!/bin/sh
# Boots RYGAN with a network card, downloads from a web server on this computer and looks at RYGAN's own website.
. ./test-tools.sh
site=$(mktemp -d)
answer="$site/answer"
python3 -c '
import http.server, functools, sys
class Site(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/broken":
            return super().do_GET()
        self.send_response(200)
        self.send_header("Content-Length", "1000")
        self.end_headers()
        self.wfile.write(b"half")
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Site, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' "$site" > "$log.1" 2> /dev/null &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
port=$(cat "$log.1")
web=$((20000 + $$ % 10000))

head -c 3000000 /dev/urandom > "$site/big.png"
cp build/programs/oops "$site/crasher"
echo "a short page" > "$site/page"

# Types a line, and then Enter.
line() {
    echo "$1" | sed 's/./&\n/g' | while IFS= read -r key; do
        case $key in
            "") ;;
            " ") press spc ;;
            /) press slash ;;
            .) press dot ;;
            :) press shift-semicolon ;;
            "<") press shift-comma ;;
            ">") press shift-dot ;;
            *) press "$key" ;;
        esac
    done
    press ret
}

# Whether RYGAN's website has this page, with this status and this text in it.
page() {
    [ "$(curl -s -m 20 -o "$answer" -w '%{http_code}' "http://127.0.0.1:$web$1")" = "$2" ] && grep -aq "$3" "$answer" && return
    echo "FAILED: http://127.0.0.1:$web$1 isn't what it should be" >&2
    return 1
}

# The first curl gets to RYGAN while another connection is open that never asks for anything.
address="http://10.0.2.2:$port"
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "network" && saw 1 "^Address:     10.0.2.15$" &&
        line "ping 10.0.2.2" && saw 1 "^10.0.2.2 answered" &&
        line "get $address/page" && saw 1 "^Saved 13 bytes in page.$" &&
        line "read page" && saw 1 "^a short page$" &&
        line "get $address/page" && saw 1 "^You already have a file" &&
        line "get $address/nothing" && saw 1 "^The website answered: 404" &&
        line "get $address/broken" && saw 1 "^The connection broke before" &&
        line "get http://10.0.2.2:1/" && saw 1 "^That computer doesn't answer" &&
        line "get https://example.com" && saw 1 "can't open https" &&
        line "get $address/big.png web/big.png" && saw 1 "^Saved 3000000 bytes in web/big.png.$" &&
        line "install $address/crasher" && saw 1 "^Installed. To start it, type: run crasher$" &&
        line "run crasher" && saw 1 "^crasher crashed. It used memory" &&
        { sleep 5 | python3 -c "
import socket, sys
s = socket.create_connection(('127.0.0.1', $web))
sys.stdin.read()" & } && page / 200 "Hello from RYGAN" &&
        page /page 404 "no page" && page "/../page" 404 "no page" && page /big.png 200 "" && cmp "$answer" "$site/big.png" &&
        for i in 1 2 3 4 5 6 7 8; do curl -s -m 30 -o "$answer$i" "http://127.0.0.1:$web/big.png" & done && sleep 8 &&
        for i in 1 2 3 4 5 6 7 8; do cmp "$answer$i" "$site/big.png" || exit; done &&
        line "write web/index.html <h1>mine</h1>" && saw 1 "^Saved in web/index.html.$" && page / 200 "<h1>mine</h1>" &&
        line "files" && saw 1 "web/index.html$" && line "mem" && saw 2 "MB free" &&
        line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80

if [ "$(tail -n 1 "$log")" != "> shutdown" ]; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi
echo "RYGAN gets on the network, downloads files, installs programs and shows its website."
