#!/bin/sh
# Installs Doom, starts a level, moves, shoots, saves the game and goes on with it after a restart of Doom.
. ./test-tools.sh
truncate -s 256M "$log.disk"
python3 -c '
import functools, http.server, sys
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' build/programs > "$log.1" 2> /dev/null &
server=$!
trap 'kill $server; rm -f "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.1")"

shot() {
    echo "screendump $log.$1" && sleep 0.5
}

# Presses these keys as fast as people can. Doom only looks at them 35 times a second.
slowly() {
    for key in "$@"; do
        echo "sendkey $key 50" && sleep 0.2
    done
}

# It starts a new game with the first one of everything that the menu offers. Its third line loads, the fourth one saves and the last one
# quits. The menu remembers where you were.
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "install $address/doom" && saw 1 "type: run doom$" && line "run doom" && saw 1 "^Freedoom: Phase 1$" && sleep 3 && shot 2 &&
        slowly esc ret ret ret && sleep 5 && shot 3 && echo "sendkey up 1500" && sleep 2 && echo "sendkey ctrl 300" && sleep 2 &&
        slowly esc down down down ret ret m y spc g a m e ret && sleep 4 && shot 4 &&
        slowly esc down down ret y && sleep 2 && app 1 && line "files saves/doom" && saw 1 "doomsav0.dsg" && saw 1 "bytes  default.cfg" &&
        line "run doom" && saw 2 "^Freedoom: Phase 1$" && sleep 3 && slowly esc down down ret ret && sleep 5 && shot 5 && echo "sendkey ctrl 300" && sleep 2 && shot 6 && press alt-x && sleep 0.5 && app 1 && line "run doom nothing.wad" && saw 1 "nothing.wad' not found" &&
        leave && app 1 && line "uptime" && saw 1 "running for"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000 -audiodev wav,id=sound,path="$log.wav" -device intel-hda -device hda-output,audiodev=sound
[ -n "$KEEP" ] && mkdir -p "$KEEP" && cp "$log" "$log".[23456w]* "$KEEP"
grep -q "running for" "$log" || failed "Doom doesn't work."

# The window is at the same place each time. The title is red, the level is somewhere else after walking, and the saved game goes on
# right there, with a shot less after another one. There has to be sound all the time.
python3 - "$log" <<'END' || failed "Doom doesn't show or play what it should."
import array, sys
def picture(number, left=120, top=120, right=740, bottom=580):
    kind, size, _, dots = open(f"{sys.argv[1]}.{number}", "rb").read().split(b"\n", 3)
    return [dots[3 * (y * 1280 + x):][:3] for y in range(top, bottom, 7) for x in range(left, right, 7)]
def difference(one, two):
    return sum(abs(a - b) for x, y in zip(one, two) for a, b in zip(x, y)) / len(one) / 3
title, start, saved, loaded = map(picture, (2, 3, 4, 5))
print("walked:", difference(start, saved), "loaded:", difference(saved, loaded))
assert sum(red > green + blue for red, green, blue in title) > len(title) / 2, "the title isn't red"
assert difference(start, saved) > 15 and difference(saved, loaded) < 8, "the saved game isn't where it was"
ammo = [picture(number, 110, 517, 196, 565) for number in (4, 5, 6)]
assert ammo[0] == ammo[1] != ammo[2], "it doesn't shoot any more, or has another number of shots left"
data = open(f"{sys.argv[1]}.wav", "rb").read()[44:]
samples = array.array("h", data[:len(data) // 4 * 4])
seconds = [max(map(abs, samples[at:at + 88200])) for at in range(0, len(samples) - 88200, 88200)]
print("loudest in each second:", seconds)
assert sum(loud > 500 for loud in seconds) > 15, "there isn't enough sound"
END
echo "Doom starts a level, plays sound and music, and goes on with a saved game."
