#!/bin/sh
# Lets RYGAN move from its CD to a new disk, and starts it from there without the CD. Then that version gets an older number, so
# RYGAN has to get the one from the CD, keep the older one, and start the one that's picked.
. ./test-tools.sh
truncate -s 64M "$log.disk"

# Waits until this is on the BIOS's text screen. There, a byte with the color, 7, is behind every character.
bios() {
    for i in $(seq 150); do
        echo "pmemsave 0xb8000 4000 \\\"$log.bios\\\"" && sleep 0.2
        tr -d '\007' < "$log.bios" | grep -q "$1" && return
    done
    echo "FAILED: the BIOS's screen doesn't have \"$1\"" >&2
    return 1
}

failed() {
    echo "FAILED. $1 The log:"
    cat "$log"
    exit 1
}

{
    bios "Hello from the first 512 bytes.* 511 MB of memory.*press a key" && saw 1 "^RYGAN .* is on the disk now" &&
        saw 1 "^Type help" && sleep 1 && app 1 && echo "eject -f ide1-cd0" && line "reboot" && bios "1  RYGAN .*3  A CD" &&
        saw 1 "^Disk: 64 MB, 2[0-9]* files.$" && saw 2 "^Type help" && sleep 1 && app 1 &&
        line "delete rygan" && saw 1 "^That's a part of RYGAN" && line "write rygan/x y" && saw 2 "^That's a part of RYGAN" &&
        line "write hello.c int main(void) { return 0; }" && line "compile hello.c" && saw 1 "^Compiled" &&
        letters "edit rygan/" && press tab && line "compiler/include/rygan.h" && sleep 1 && press x && sleep 2 &&
        app 1 && line "edit hello.c" && sleep 1 && letters "/**/" && sleep 2 && app 1 && line "read hello.c" &&
        saw 1 "^/[*][*]/int main" && line "browse http://10.0.2.2:1/" && saw 1 "^That didn't work" && press alt-x && sleep 0.5 && app 1 &&
        line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -boot order=cd
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "RYGAN doesn't start from its disk."

# The older version is the same one with zeros in its number, and it came from another CD.
versions=$(python3 -c '
import re, sys
data = bytearray(open(sys.argv[1], "rb").read())
new = data[344:360].split(b"\0")[0]
old = re.sub(rb"\d", b"0", new)
data[344:344 + len(old)] = old
data[504:508] = bytes(4)
for text in b"rygan/", b"RYGAN ":
    data = data.replace(text + new, text + old)
open(sys.argv[1], "wb").write(data)
print(new.decode(), old.decode())' "$log.disk")
new=${versions% *}
old=${versions#* }
: > "$log"
{
    bios "1  RYGAN $old.*3  A CD" && saw 1 "^RYGAN restarts now" && saw 1 "^Hello from RYGAN $new" &&
        saw 1 "^Type help" && sleep 1 && echo "screendump $log.1" && sleep 0.5 && app 1 &&
        line "reboot" && bios "1  RYGAN $new.*2  RYGAN $old" && press 2 && saw 2 "^Hello from RYGAN $old" && saw 2 "^Type help" &&
        sleep 1 && app 1 && line "compile hello.c" && saw 1 "^Compiled" &&
        line "reboot" && bios "1  RYGAN $new.*2  RYGAN $old" && press 3 && bios "Hello from the first 512 bytes" &&
        saw 2 "^Hello from RYGAN $new" && saw 3 "^Type help" && sleep 1 && echo "screendump $log.2" && sleep 0.5
    echo quit
} | vm -boot order=cd
[ "$(grep -c "^Hello from" "$log")" = 4 ] && [ "$(grep -c "^Copying" "$log")" = 1 ] || failed "RYGAN doesn't start the right version."

# The desktop looks the same from the disk and from the CD, above the taskbar with the clock.
cmp -n $((776 * 1280 * 3)) "$log.1" "$log.2" || failed "The desktop doesn't look the same from the disk and from the CD."
echo "RYGAN moves to its disk, starts without its CD, gets other versions from there and keeps the one before."
