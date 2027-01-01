#!/bin/sh
# Boots RYGAN with a network card, downloads from a web server on this computer and looks at RYGAN's own website.
. ./test-tools.sh
site=$(mktemp -d)
answer="$site/answer"
# Our own authority for this test. It vouches for some websites, but not for "stranger". The VM gets a copy of RYGAN that
# trusts it too.
certificate() {  # its name, the computer it is for, the kind of key and who vouches for it
    openssl req -x509 -newkey $3 -nodes -keyout "$site/$1.key" -out "$site/$1.crt" -days 30 -subj "/CN=$1" \
        -addext "subjectAltName=DNS:$2" $4 2> "$log.2" || cat "$log.2" >&2
}
certificate root root rsa:2048
certificate good 10.0.2.2 "ec -pkeyopt ec_paramgen_curve:P-256" "-CA $site/root.crt -CAkey $site/root.key -addext basicConstraints=critical,CA:FALSE"
certificate other example.com rsa:2048 "-CA $site/root.crt -CAkey $site/root.key -addext basicConstraints=critical,CA:FALSE"
certificate stranger 10.0.2.2 rsa:2048
cp -a . "$site/rygan"
python3 roots.py "$site/root.crt" > "$site/rygan/kernel/roots.h"
make -C "$site/rygan" rygan.iso > "$log.2" 2>&1 || cat "$log.2"
iso="$site/rygan/rygan.iso"

python3 -c '
import http.server, functools, ssl, sys, threading
class Site(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/moved":
            self.send_response(302)
            self.send_header("Location", "folder/../page?" + "x" * 1500)
            self.send_header("Content-Length", "0")
            return self.end_headers()
        if self.path == "/early":  # first a short answer that only says that the real one comes soon
            self.wfile.write(b"HTTP/1.1 103 Early Hints\r\n\r\n" * 3)
            self.path = "/page"
        if self.path in ("/pieces", "/nonsense"):  # the answer comes in pieces, with the size of each one before it
            self.send_response(200)
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            size = 0xabc if self.path == "/pieces" else -5
            for i in range(300):
                self.wfile.write(b"%x; more\r\n%s" % (size, bytes(65 + (i + j) % 26 for j in range(0xabc))) + b"\r\n")
            return self.wfile.write(b"0\r\n\r\nthis is not a part of it")
        if self.path in ("/loop", "/downgrade"):
            self.send_response(302)
            self.send_header("Location", "/loop" if self.path == "/loop" else "http://10.0.2.2/")
            self.send_header("Content-Length", "0")
            return self.end_headers()
        if self.path == "/cut":  # does not say how long it is, and nobody says that it ends here
            self.send_response(200)
            self.end_headers()
            return self.wfile.write(b"half")
        if self.path == "/ended":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"whole")
            self.wfile.flush()
            return self.connection.unwrap()
        if self.path != "/broken":
            return super().do_GET()
        self.send_response(200)
        self.send_header("Content-Length", "1000")
        self.end_headers()
        self.wfile.write(b"half")
ports = []
for name in (None, "good", "other", "stranger"):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Site, directory=sys.argv[1]))
    if name:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(f"{sys.argv[1]}/{name}.crt", f"{sys.argv[1]}/{name}.key")
        server.socket = context.wrap_socket(server.socket, server_side=True)
    ports.append(server.server_port)
    threading.Thread(target=server.serve_forever).start()
print(*ports, flush=True)' "$site" > "$log.1" 2> /dev/null &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
read -r port good other stranger < "$log.1"
web=$((20000 + $$ % 10000))

head -c 3000000 /dev/urandom > "$site/big.png"
python3 -c 'print(*("".join(chr(65 + (i + j) % 26) for j in range(0xabc)) for i in range(300)), sep="", end="")' > "$site/pieces"
cp build/programs/oops "$site/crasher"
echo "a short page" > "$site/page"
: > "$site/empty"
# A store with a newer snake than the one on the ISO, and with one program that isn't what its list says.
mkdir "$site/store"
cp build/store/* "$site/store/"
echo "newer" >> "$site/store/snake"
sed -i "s/^.* snake /$(sha256sum < "$site/store/snake" | cut -c -64) snake /; s/^.* life /$(sha256sum < "$site/page" | cut -c -64) life /" \
    "$site/store/list"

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
        line "get $address/early early" && saw 1 "^Saved 13 bytes in early.$" &&
        line "read page" && saw 1 "^a short page$" &&
        line "get $address/page" && saw 1 "^You already have a file" &&
        line "get $address/nothing" && saw 1 "^The website answered: 404" &&
        line "get $address/broken" && saw 1 "^The connection broke before" &&
        line "get http://10.0.2.2:1/" && saw 1 "^That computer doesn't answer" &&
        line "get $address/moved moved" && saw 1 "^Saved 13 bytes in moved.$" &&
        line "get $address/loop" && saw 1 "gave up" &&
        line "get https://10.0.2.2:$good/page secret" && saw 1 "^Saved 13 bytes in secret.$" &&
        line "get https://10.0.2.2:$good/big.png safe" && saw 1 "^Saved 3000000 bytes in safe.$" &&
        line "get https://10.0.2.2:$good/ended ended" && saw 1 "^Saved 5 bytes in ended.$" &&
        line "get https://10.0.2.2:$good/pieces pieces" && saw 1 "^Saved 824400 bytes in pieces.$" &&
        line "copy pieces web/pieces" && saw 1 "^Copied.$" && page /pieces 200 "" && cmp "$answer" "$site/pieces" &&
        page "/%70ie%63es" 200 "" && page "/%70ie%63" 404 "no page" &&
        line "get $address/empty web/empty" && saw 1 "^Saved 0 bytes in web/empty.$" && [ "$(curl -s -m 20 -w '%{http_code}' "http://127.0.0.1:$web/empty")" = 200 ] &&
        line "get $address/nonsense" && saw 1 "answer makes no sense" &&
        line "get https://10.0.2.2:$good/cut cut" && saw 2 "^The connection broke before" &&
        line "get https://10.0.2.2:$good/downgrade" && saw 1 "without encryption, so RYGAN stopped" &&
        line "get https://10.0.2.2:$other/page x" && saw 1 "^This isn't the website that you typed" &&
        line "get https://10.0.2.2:$stranger/page x" && saw 1 "^Nobody that RYGAN trusts" &&
        line "get https://10.0.2.2:$port/page x" && saw 1 "can't agree on how to encrypt" &&
        line "get $address/big.png web/big.png" && saw 1 "^Saved 3000000 bytes in web/big.png.$" &&
        line "install $address/crasher" && saw 1 "^Installed. To start it, type: run crasher$" &&
        line "run crasher" && saw 1 "^crasher crashed. It used memory" && leave &&
        line "write store-address https://10.0.2.2:$good/store" && saw 1 "^Saved in store-address" &&
        line "store" && saw 1 "^guess                 Find the number" && saw 1 "^oops      installed   Crashes on purpose" &&
        saw 1 "^snake     update      Eat the apples" &&
        line "install guess" && saw 1 "^Installed. To start it, type: run guess$" &&
        line "run guess" && saw 1 "^I'm thinking of a number" && line "0" && saw 1 "^It's higher" && press esc && sleep 1 &&
        line "install chrome" && saw 1 "^The store has no program with that name" &&
        line "install life" && saw 1 "^This isn't the program from the list" &&
        line "update" && saw 1 "^Updated snake.$" && line "update" && saw 1 "^You have the newest programs.$" &&
        line "remove guess" && saw 1 "^Removed.$" && line "run guess" && saw 1 "^There is no program with that name" &&
        line "remove guess" && saw 2 "^There is no program with that name" && line "install oops" && saw 1 "type: run oops$" &&
        { sleep 5 | python3 -c "
import socket, sys
s = socket.create_connection(('127.0.0.1', $web))
sys.stdin.read()" & } && page / 200 "Hello from RYGAN" &&
        page /page 404 "no page" && page "/../page" 404 "no page" && page /big.png 200 "" && cmp "$answer" "$site/big.png" &&
        for i in 1 2 3 4 5 6 7 8; do curl -s -m 30 -o "$answer$i" "http://127.0.0.1:$web/big.png" & done && sleep 8 &&
        for i in 1 2 3 4 5 6 7 8; do cmp "$answer$i" "$site/big.png" || exit; done &&
        line "write web/index.html <h1>mine</h1>" && saw 1 "^Saved in web/index.html.$" && page / 200 "<h1>mine</h1>" &&
        line "files web" && saw 1 "bytes  index.html$" && line "mem" && saw 2 "MB free" &&
        line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80

if [ "$(tail -n 1 "$log")" != "> shutdown" ]; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi
echo "RYGAN gets on the network, downloads files, installs programs from its store and shows its website."
