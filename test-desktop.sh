#!/bin/sh
# Watches how RYGAN starts. Then it makes the terminal narrow and wide again, puts the editor next to the browser, drags icons to
# other places, and looks whether they're still there after a restart. All of that happens twice at the same time: in a VM with a
# BIOS, and in one with UEFI.
. ./test-tools.sh

# Waits until the screen has these colors at these places, such as: shows 28,12=44cc44 5,5=000000. With a ! in place of the =, it
# has to be any other color.
shows() {
    for i in $(seq ${tries:-60}); do
        echo "screendump $log.screen" && sleep ${pause:-0.3}
        python3 -c '
import re, sys
data = open(sys.argv[1], "rb").read()[-1280 * 800 * 3:]
for want in sys.argv[2:]:
    x, y, is_same, color = re.match("([0-9]+),([0-9]+)([=!])(.*)", want).groups()
    at = (int(y) * 1280 + int(x)) * 3
    if (data[at:at + 3].hex() == color) != (is_same == "="):
        sys.exit(1)' "$log.screen" "$@" 2> /dev/null && return
    done
    echo "FAILED: the screen doesn't show $*" >&2
    return 1
}

# Drags like a hand does, with a stop on the way.
slide() {
    mouse $1 $2 false && mouse $1 $2 true && mouse $((($1 + $3) / 2)) $((($2 + $4) / 2)) true && mouse $3 $4 true && sleep 0.3
}
let_go() {
    mouse $1 $2 false && sleep 0.3
}

picture() {
    mouse 1270 700 false && sleep 0.5 && echo "screendump $log.$1" && sleep 0.5
}

# The bars of windows: one at the front, and one behind it. Then an icon of an app, and a dot of RYGAN's name.
front=aaaaaa back=444444 lit=44cc44 name=2e8b2e
try() {
    {
        saw 1 "^Hello from" && pause=0.1 tries=300 shows 28,12!$lit 950,410!000000 && shows 28,12=$lit 950,410=$name &&
            saw 1 "^Type help" && sleep 1 && press alt-x && sleep 0.3 && app 1 && line "help all" && sleep 1 && picture a &&
            slide 757 300 480 300 && let_go 480 300 && picture b && slide 480 300 757 300 && let_go 757 300 && picture c &&
            line "say $(yes abcdefghi | head -n 12 | tr -d '\n')" && saw 1 "^abcdefghiabc" && slide 400 50 0 200 &&
            shows 5,5=$front 635,5=$front 645,5!$front && let_go 0 200 && slide 300 10 500 200 && let_go 500 200 && shows 5,5!$front && press alt-x &&
            press alt-4 && saw 1 "^Opening the browser" && shows 1000,5=$front && sleep 2 && press alt-right && shows 645,5=$front 635,5!$front &&
            app 3 && press h i && slide 800 50 1 300 && let_go 1 300 && shows 5,5=$front 635,5=$front 645,5=$back 700,46!000000 &&
            cp "$log.screen" "$log.both" && press alt-down && shows 5,5!$front && press alt-up && shows 5,5=$front 1270,5=$front &&
            press alt-x && sleep 0.3 && press alt-x && slide 48 198 1000 300 && let_go 1000 300 && slide 48 30 60 130 && let_go 60 130 &&
            shows 991,264=$lit 31,180!$lit 28,12!$lit 28,96=$lit && click 1000 300 && click 1000 300 && press t w o && sleep 2 && app 1 &&
            line "read notes" && saw 1 "^hitwo$" && line "reboot" && saw 2 "^Hello from" && shows 991,264=$lit 31,180!$lit 28,12!$lit 28,96=$lit &&
            saw 2 "^Type help" && sleep 1 && app 1 && line "read settings/icons" && saw 1 "^10 3 Editor$" && line "shutdown" && sleep 3
        echo quit 2> /dev/null
    } | vm
    [ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "The desktop doesn't work${uefi:+ with UEFI}."
    if cmp -s -n $((776 * 1280 * 3)) "$log.a" "$log.b" || ! cmp -s -n $((776 * 1280 * 3)) "$log.a" "$log.c"; then
        failed "The terminal has lost some text."
    fi
}
truncate -s 64M "$log.disk"
cp "$log.disk" "$log.uefi.disk"
(log="$log.uefi"; uefi=1; : > "$log"; try) &
try
wait $! || exit 1
[ -z "$keep" ] || cp "$log.both" "$keep"
echo "RYGAN shows its name, two windows fit side by side, and icons stay where they're dragged."
