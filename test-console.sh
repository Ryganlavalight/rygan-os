#!/bin/sh
# Boots RYGAN and runs programs that fill their window: one that shows keys and draws with codes, and nano.
. ./test-tools.sh
site=$(mktemp -d)
cp build/store/list build/store/nano "$site/"
musl-gcc -static -no-pie -O2 -s -o "$site/test" test-program.c -lm || exit 1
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
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 3 && letters "from the editor" && press ctrl-a ctrl-c && sleep 2 && app 1 &&
        line "write store-address $address" && saw 1 "^Saved in store-address" && line "write private secret" && saw 1 "^Saved in private" &&
        line "install nano" && saw 1 "type: run nano$" && line "install $address/test" && saw 1 "type: run test$" &&
        line "run test keys" && sleep 1 && press a up home delete ctrl-x ctrl-c alt-u ctrl-slash backspace ret esc shift-left q &&
        saw 1 "97 27 91 65 27 91 49 126 27 91 51 126 24 3 27 117 31 127 13 27 27 91 68 113" && sleep 0.5 &&
        line "run test draw" && saw 1 "^lastx" && sleep 0.5 && echo "screendump $log.2" && press a && saw 2 "^lastx" && sleep 0.5 &&
        echo "screendump $log.3" && sleep 0.3 && press a && sleep 0.5 &&
        line "run test small" && saw 1 "^lasty" && sleep 0.5 && echo "screendump $log.4" && press a && saw 2 "^lasty" && sleep 0.5 &&
        echo "screendump $log.5" && sleep 0.3 && press a && sleep 0.5 &&
        line "run test close closed" && saw 1 "^This program has ended" && sleep 0.2 && leave && line "read closed" && saw 1 "^written$" &&
        line "run nano hello" && saw 1 "GNU nano" && line "first line" && press ctrl-shift-v ctrl-o ret && saw 1 "Wrote 2 lines" &&
        press ctrl-o && letters "2" && press ret && saw 1 "DIFFERENT NAME" && press y && saw 2 "Wrote 2 lines" && press ctrl-x && sleep 0.5 &&
        line "read hello" && saw 1 "^first line$" && saw 1 "^from the editor$" && line "read hello2" && saw 2 "^from the editor$" &&
        line "nano" && saw 1 "New Buffer" && letters "without a name" && press ctrl-o && letters "letter" && press ret && saw 1 "Wrote 1 line" &&
        press ctrl-x && sleep 0.5 && line "read letter" && saw 1 "^without a name$" && line "uptime" && saw 1 "running for"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000

grep -q "running for" "$log" && ! grep -q "WRONG" "$log" || failed "Something went wrong."
# The first 776 rows are everything above the taskbar with its clock.
cmp -n $((776 * 1280 * 3)) "$log.2" "$log.3" && cmp -n $((776 * 1280 * 3)) "$log.4" "$log.5" || failed "Two pictures aren't the same."
echo "RYGAN's windows work like Linux's console, and nano writes files in one."
