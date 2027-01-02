#!/bin/sh
# Tests Ry, RYGAN's own language: first on this computer, then on RYGAN with its lessons, windows, buttons and files.
. ./test-tools.sh
ry() {  # from, and then what the program gets
    from=$1
    shift
    build/compiler/tcc -Bbuild/compiler build/compiler/lib/start.o -static -Wall -Werror=implicit-function-declaration -o "$log.program" "$from" &&
        chmod +x "$log.program" && "$log.program" "$@"
}
ry test-ry/words.ry "$log.diary" 2>&1 < /dev/null | sed "s|^$log.diary$|diary|" > "$log.words"
diff test-ry/words.txt "$log.words" || failed "Ry doesn't do what it should."
[ "$(ulimit -v 60000; ry test-ry/memory.ry)" = "600 600000, [number 600000]" ] || failed "A program in Ry fills up the memory."
python3 test-ry/mistakes.py || exit 1
python3 test-ry/nonsense.py 1000 test-ry/words.ry compiler/learn/*.ry || exit 1

python3 -c '
import functools, http.server
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory="test-ry"))
print(server.server_port, flush=True)
server.serve_forever()' > "$log.port" 2> /dev/null &
server=$!
trap 'kill $server; rm -f "$log" "$log".*' EXIT
while [ ! -s "$log.port" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.port")"

picture() {
    mouse 9 9 false && sleep 0.5 && echo "screendump $log.$1" && sleep 0.5
}

# The counter of lesson 5 goes up with a key, and then to the same number with its buttons.
{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "learn" && saw 1 "^The lessons are .* learn/1-hello.ry$" && sleep 1 && echo "screendump $log.colors" && press f5 &&
        saw 1 "your name" && line "dan" && saw 1 "^Nice to meet you, dan.$" && saw 1 "were you born" && line "1990" &&
        saw 1 "^In 2050, you turn 60.$" && saw 1 "^This program has ended" && leave && app 1 &&
        line "learn 9" && saw 1 "^There's no lesson with that number" &&
        line "learn 5" && saw 1 "5-counter.ry$" && sleep 1 && press f5 && saw 1 "^Counter$" && sleep 1 && picture 0 &&
        press up && sleep 0.5 && picture 1 && click 223 247 && picture 2 && click 171 183 && click 171 183 && click 284 183 &&
        picture 3 && press alt-x && sleep 0.5 && app 1 &&
        line "get $address/window.ry" && saw 1 "in window.ry.$" && line "get $address/diary.ry" && saw 1 "in diary.ry.$" &&
        line "run window.ry diary" && saw 1 "^Who" && line "dan" && sleep 1 && press a && sleep 1 && picture 4 && press a && sleep 1 &&
        app 1 && line "run diary.ry diary" && saw 1 "^after: a 30 6 1, more$" && saw 2 "^This program has ended" && leave && app 1 &&
        line "run diary.ry" && saw 1 "^before: nothing$" && saw 1 "^diary.ry, line 3: I can't write into diary" && leave && app 1 &&
        line "write bad.ry sya 5" && line "run bad.ry" && saw 1 "^bad.ry:1: error: There's no sya here. Did you mean say" && sleep 1 && app 1 &&
        line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "Ry doesn't work on RYGAN."
same() {  # above the taskbar, where the clock is
    cmp -s -n $((776 * 1280 * 3)) "$log.$1" "$log.$2"
}
same 0 2 && same 1 3 && ! same 0 1 || { echo "FAILED: the counter in lesson 5 doesn't count right"; exit 1; }
# A comment, a text and a function in the editor, and the red message in the window
for color in colors:'\x77\x77\x77' colors:'\x44\xcc\x44' colors:'\x44\xcc\xcc' 4:'\xff\x55\x55'; do
    LC_ALL=C grep -aqP "${color#*:}" "$log.${color%%:*}" || { echo "FAILED: the color ${color#*:} isn't there"; exit 1; }
done
echo "Ry works: its words, its lessons, its windows, and what it says about mistakes."
