#!/bin/sh
# Boots RYGAN with a sound card, plays songs from the Files app and a program's own sound, and checks what the card has played.
. ./test-tools.sh
truncate -s 64M "$log.disk"
site=$(mktemp -d)
cp test-sounds/* "$site/"
head -c 3000 /dev/urandom > "$site/broken.mp3"
musl-gcc -static -no-pie -O2 -s -o "$site/note" test-sound.c -lm || exit 1
python3 - "$site/a.wav" <<'END'
import math, struct, sys, wave
with wave.open(sys.argv[1], "wb") as song:  # the note A, only on the left
    song.setparams((2, 2, 44100, 0, "NONE", ""))
    song.writeframes(b"".join(struct.pack("<hh", int(8000 * math.sin(i * 2 * math.pi * 440 / 44100)), 0) for i in range(2 * 44100)))
END
python3 -c '
import functools, http.server, sys
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' "$site" > "$log.1" 2> /dev/null &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.1")"

# First, a song and the program's note at the same time. Then the song's folder goes on with the next one, which is an MP3 file, and
# with the last one. After that, a file that isn't a song. Files is the second app in the menu.
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        for name in a.wav b.mp3 c.flac; do line "get $address/$name songs/$name" && saw 1 "in songs/$name.$" || exit; done &&
        line "get $address/broken.mp3 broken.mp3" && saw 1 "in broken.mp3.$" && line "write songs/b-text no song" &&
        line "install $address/note" && saw 1 "type: run note$" &&
        line "open songs/a.wav" && saw 1 "^a.wav$" && app 1 && line "run note" && saw 1 "^there is a sound card$" &&
        saw 1 "^b.mp3$" && saw 1 "^c.flac$" && saw 1 "^the note is over$" && saw 1 "^note crashed. It used memory" && sleep 2 &&
        echo "screendump $log.2" && sleep 0.5 && press esc && sleep 1 && line "open broken.mp3" && saw 1 "^broken.mp3$" && sleep 1 &&
        echo "screendump $log.3" && sleep 0.5 && press esc && sleep 0.5 && app 1 &&
        line "background note" && sleep 8 && line "read output/note" && saw 2 "^the note is over$" && line "uptime" && saw 1 "running for"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000 -audiodev wav,id=sound,path="$log.wav" -device "${card:-intel-hda}" -device "${codec:-hda-output},audiodev=sound"
[ -n "$KEEP" ] && mkdir -p "$KEEP" && cp "$log" "$log".[123w]* "$KEEP"
grep -q "running for" "$log" && ! grep -q "WRONG" "$log" || failed "RYGAN can't play the songs."

# For each tenth of a second and each side, how strong the notes are that should be there. A note that stutters isn't a clear one.
python3 - "$log.wav" <<'END' || failed "RYGAN plays something else."
import array, math, sys
data = open(sys.argv[1], "rb").read()[44:]  # the size at its start is missing if QEMU didn't get to its end
samples = array.array("h", data[:len(data) // 4 * 4])
SIZE, NOTES = 4410, {0: (440, 880, 1320), 1: (880, 1320, 3000)}
found = {}
for side, notes in NOTES.items():
    for start in range(side, len(samples) - 2 * SIZE, 2 * SIZE):
        part = samples[start:start + 2 * SIZE:2]
        power = sum(x * x for x in part) / SIZE
        if power < 1000:
            continue
        clear = 0
        for note in notes:
            a = sum(x * math.cos(i * 2 * math.pi * note / 44100) for i, x in enumerate(part))
            b = sum(x * math.sin(i * 2 * math.pi * note / 44100) for i, x in enumerate(part))
            strength = 2 * (a * a + b * b) / SIZE ** 2
            clear += strength
            if strength > power / 10:
                found[side, note] = found.get((side, note), 0) + 1
        found[side, "clear"] = found.get((side, "clear"), 0) + (clear > 0.97 * power)
        found[side, "all"] = found.get((side, "all"), 0) + 1
print(found)
for side, note, least, most in (0, 440, 19, 21), (0, 880, 14, 17), (0, 1320, 9, 12), (1, 880, 14, 17), (1, 1320, 9, 12), (1, 3000, 78, 83):  # that one plays twice
    assert least <= found.get((side, note), 0) <= most, f"the note {note} on side {side}"
assert (1, 440) not in found
for side in 0, 1:  # where a note starts or ends in the middle of such a part, it isn't clear
    assert found[side, "clear"] >= found[side, "all"] - 8, "these notes aren't clear"
END
echo "RYGAN plays songs, several sounds at once, and every note is the right one."
