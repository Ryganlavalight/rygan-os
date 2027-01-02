#!/bin/sh
# Boots RYGAN and checks the pictures that a program draws and the keys that it sees being held down.
. ./test-tools.sh
truncate -s 64M "$log.disk"
site=$(mktemp -d)
musl-gcc -static -no-pie -O2 -s -o "$site/dots" test-pictures.c || exit 1
python3 -c '
import functools, http.server, sys
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' "$site" > "$log.1" 2> /dev/null &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.1")"

{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "install $address/dots" && saw 1 "type: run dots$" && line "run dots" && saw 1 "^Dots$" && sleep 1 &&
        echo "screendump $log.2" && sleep 0.5 &&
        echo "sendkey ctrl-right 2000" && saw 1 "^both are down$" && saw 1 "^both are up$" && press esc && saw 1 "^Esc came$"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000
[ -n "$KEEP" ] && mkdir -p "$KEEP" && cp "$log" "$log".[23456] "$KEEP"
grep -q "^Esc came" "$log" || failed "The program doesn't get the keys."

python3 - "$log.2" <<'END' || failed "The picture isn't right."
import sys
kind, size, _, dots = open(sys.argv[1], "rb").read().split(b"\n", 3)
wide = int(size.split()[0])
dot = lambda x, y: tuple(dots[3 * (y * wide + x):][:3])
at = [(i % wide, i // wide) for i in range(len(dots) // 3) if dots[3 * i:3 * i + 3] == b"\0\0\x80"]
assert len(at) == 2, at  # the one in the middle, and the one at the lower right. The start of the third is outside of the window
left, top = at[0]
assert all(dot(left + x, top + y) == (x, y, 128) for x in range(100) for y in range(100))
blue = sum(dots[i] == 128 and max(dots[i - 2:i]) < 100 for i in range(2, len(dots), 3))
assert blue == 100 * 100 + 40 * 30 + 10 * 30, blue
END
echo "Programs draw pictures and see which keys are held down."
