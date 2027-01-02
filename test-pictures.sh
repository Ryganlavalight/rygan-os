#!/bin/sh
# Boots RYGAN and checks the pictures that a program draws, the keys that it sees being held down, and the viewer for photos.
. ./test-tools.sh
truncate -s 64M "$log.disk"
site=$(mktemp -d)
cp test-photos/* "$site/"
# All of them are red on the left and blue on the right, but b.jpg comes from a phone that someone held upright, so red is at the top.
# d.png is too big for the window, and e.png is broken.
python3 - "$site" <<'END'
import struct, sys, zlib
def png(name, wide, high):
    part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    row = b"\0" + b"\xdc\x14\x14" * (wide // 2) + b"\x14\x14\xdc" * (wide // 2)
    open(sys.argv[1] + name, "wb").write(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", wide, high, 8, 2, 0, 0, 0))
        + part(b"IDAT", zlib.compress(row * high, 1)) + part(b"IEND", b""))
png("/a.png", 200, 100)
png("/d.png", 4000, 3000)
open(sys.argv[1] + "/e.png", "wb").write(open(sys.argv[1] + "/d.png", "rb").read()[:60] + bytes(3000))
END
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

# Waits for the picture with this name, and keeps what the screen shows in this file. A big one takes longer than 1.5 seconds.
shot() {
    saw $3 "^$2$" && sleep ${4:-1.5} && echo "screendump $log.$1" && sleep 0.5
}

# The folder photos is the first thing in the list of the Files app. A second click opens it, or a picture in there.
filer() {
    click $((128 + 8 * $1)) $((416 + 16 * $2)) && sleep 0.5
}
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "install $address/dots" && saw 1 "type: run dots$" && line "run dots" && shot 2 Dots 1 &&
        echo "sendkey ctrl-right 2000" && saw 1 "^both are down$" && saw 1 "^both are up$" && press esc && saw 1 "^Esc came$" && sleep 1 &&
        for name in a.png b.jpg c.webp d.png e.png; do line "get $address/$name photos/$name" && saw 1 "in photos/$name.$" || exit; done &&
        line "write photos/c-text no picture" && sleep 1 && app 2 && filer 1 3 && filer 1 3 && filer 1 4 && filer 1 4 && shot 3 a.png 1 &&
        press right && shot 4 b.jpg 1 && press right && shot 5 c.webp 1 && press right && shot 6 d.png 1 8 &&
        press right && shot 7 e.png 1 && press right left && shot 8 d.png 2 8 && press esc && sleep 0.5 && app 1 && line "uptime" && saw 1 "running for"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000
[ -n "$KEEP" ] && mkdir -p "$KEEP" && cp "$log" "$log".[2345678] "$KEEP"
grep -q "running for" "$log" || failed "The program doesn't get the keys, or the viewer doesn't work."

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

# Where red and blue are on the screen, and how big they are. JPEG changes the colors a little.
python3 - "$log" <<'END' || failed "The viewer doesn't show the photos as they are."
import sys
def parts(number):
    dots = open(f"{sys.argv[1]}.{number}", "rb").read()[-1280 * 800 * 3:]
    boxes = []
    for color in (220, 20, 20), (20, 20, 220):
        places = [(i % 1280, i // 1280) for i in range(1280 * 800) if all(abs(dots[3 * i + c] - color[c]) < 12 for c in range(3))]
        if len(places) < 100:
            return None
        x, y = zip(*places)
        boxes.append((min(x), min(y), max(x) + 1 - min(x), max(y) + 1 - min(y)))
    (x, y, wide, high), (x2, y2, *size) = boxes
    return wide, high, *size, x2 - x, y2 - y
near = lambda found, wanted: found and all(abs(a - b) < 4 for a, b in zip(found, wanted))
for number, wanted in (3, (100, 100, 100, 100, 100, 0)), (4, (100, 100, 100, 100, 0, 100)), (5, (100, 100, 100, 100, 100, 0)), \
                      (6, (440, 660, 440, 660, 440, 0)), (8, (440, 660, 440, 660, 440, 0)):
    print(number, parts(number))
    assert near(parts(number), wanted), wanted
assert parts(7) is None
END
echo "Programs draw pictures and see which keys are held down, and Files shows photos the right way up."
