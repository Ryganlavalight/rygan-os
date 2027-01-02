#!/bin/sh
# Picks a background, colors and a time zone in the Settings app, and looks at the screen: right away, after a restart, and after
# going back to the usual ones. Files that aren't pictures have to leave everything as it is. All of that happens twice at the
# same time: in a VM with a BIOS, and in one with UEFI.
. ./test-tools.sh
site=$(mktemp -d)
# The picture is wider than the screen. Its left and right edges are red, and those have to be cut off. The rest is blue at the
# top and white at the bottom. The one from a phone lies on its side, and a note in it says which way is up.
python3 -c '
import struct, sys, zlib
def png(name, rows, note=b""):
    part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    head = struct.pack(">IIBBBBB", len(rows[0]) // 3, len(rows), 8, 2, 0, 0, 0)
    open(sys.argv[1] + "/" + name, "wb").write(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", head) + (part(b"eXIf", note) if note else b"")
        + part(b"IDAT", zlib.compress(b"".join(b"\0" + row for row in rows), 1)) + part(b"IEND", b""))
red, blue, white, green = b"\xff\0\0", b"\0\0\xff", b"\xff\xff\xff", b"\0\xff\0"
png("b.png", [red * 300 + (blue if y < 800 else white) * 2560 + red * 300 for y in range(1600)])
png("c.png", [blue * 400 + green * 400] * 1280, b"II*\0\x08\0\0\0\x01\0\x12\x01\x03\0\x01\0\0\0\x06\0\0\0\0\0\0\0")
whole = open(sys.argv[1] + "/b.png", "rb").read()
open(sys.argv[1] + "/a.png", "wb").write(whole[:60] + bytes(300))' "$site"
python3 -u -m http.server 0 --bind 127.0.0.1 --directory "$site" > "$site/log" 2>&1 &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while ! grep -q port "$site/log"; do sleep 0.1; done
address=http://10.0.2.2:$(sed -n 's/.* port \([0-9]*\) .*/\1/p' "$site/log")

# Clicks on this column and row of the Settings app, or of the Files app.
settings() {
    click $((724 + 8 * $1)) $((80 + 16 * $2)) && sleep 0.3
}
filer() {
    click $((128 + 8 * $1)) $((416 + 16 * $2)) && sleep 0.3
}

# Waits until the screen has these colors: near the top, near the bottom, in the bar of the window at the front, and in the icon
# of the terminal. A - is for any color.
shows() {
    for i in $(seq 100); do
        echo "screendump $log.screen" && sleep 0.3
        python3 -c '
import sys
data = open(sys.argv[1], "rb").read()
at = lambda x, y: data[-1280 * 800 * 3:][(y * 1280 + x) * 3:][:3].hex()
found = at(690, 21), at(690, 770), at(1000, 44), at(28, 12)
sys.exit(any(want not in ("-", is_there) for want, is_there in zip(sys.argv[2:], found)))' "$log.screen" "$@" 2> /dev/null && return
    done
    echo "FAILED: the screen doesn't show $*" >&2
    return 1
}

fetch() {
    line "get $address/$1.png $1.png" && saw 1 "^Saved .* in $1.png"
}

# The Files app has the folders rygan and settings in rows 3 and 4. a.png comes after them, then the program ai and the other pictures.
try() {
    {
        saw 1 "^Type help" && sleep 1 && app 1 && fetch a && fetch b && fetch c &&
            app 6 && shows - - aaaaaa 44cc44 && settings 20 1 && filer 1 5 && filer 1 5 && saw 1 "^Opening the browser" && sleep 3 &&
            shows - - aaaaaa 44cc44 && settings 20 1 && filer 1 7 && filer 1 7 && shows 0000ff ffffff aaaaaa 44cc44 &&
            settings 13 5 && settings 24 8 && shows 0000ff ffffff c79ae8 5599ff && settings 3 16 && app 1 && line "time" &&
            saw 1 "^It's .*[AP]M on [A-Z][a-z]*, [A-Z][a-z]* [0-9]*, 20[0-9][0-9].$" && line "read settings/timezone" && saw 1 "^central$" &&
            line "delete b.png" && saw 1 "^Deleted.$" && line "reboot" && saw 2 "^Type help" && sleep 1 && press alt-0 && shows 0000ff ffffff c79ae8 5599ff &&
            cp "$log.screen" "$log.again" && settings 20 1 && filer 1 7 && filer 1 7 && shows 0000ff 00ff00 c79ae8 5599ff &&
            press tab ret && shows - - c79ae8 5599ff && press down ret down right right right right right ret && shows - - aaaaaa 44cc44 &&
            app 1 && line "files settings" && saw 1 "bytes  colors$" && line "shutdown" && sleep 3
        echo quit 2> /dev/null
    } | vm -nic user,model=e1000
    [ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] && ! grep -q "  background$" "$log" || failed "The Settings app doesn't work${uefi:+ with UEFI}."
}
truncate -s 64M "$log.disk"
cp "$log.disk" "$log.uefi.disk"
(log="$log.uefi"; uefi=1; : > "$log"; try) &
try
wait $! || exit 1
echo "RYGAN's desktop gets your own picture, your colors and your time zone, and still has them after a restart."
