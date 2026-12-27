#!/bin/sh
# Boots RYGAN with a store on this computer, and runs programs: several at once, some that others wrote, and a nasty one.
. ./test-tools.sh
site=$(mktemp -d)
cp build/store/* "$site/"
musl-gcc -static -no-pie -O2 -s -o "$site/test" test-program.c -lm || exit 1
head -c 5000 "$site/test" > "$site/damaged"
cat > "$site/hello.lua" <<'END'
print("hello from " .. _VERSION, 1 / 4, #arg)
local file = io.open("private")
print(file and "WRONG" or "private stays private")
print("your name?")
print("hello " .. io.read())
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

# Waits until the keys are typed and goes back to the terminal, which is the first one on the taskbar.
terminal() {
    sleep 2 && click 200 788 && sleep 0.3
}

# How much memory is free, the last time that someone typed mem.
free() {
    grep -a "MB free.$" "$log" | tail -n 1
}

{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "write store-address $address" && saw 1 "^Saved in store-address" &&
        line "write private secret" && saw 1 "^Saved in private" &&
        line "install lua" && saw 1 "type: run lua$" && line "install life" && saw 1 "type: run life$" &&
        line "install $address/test" && saw 1 "type: run test$" && line "install $address/damaged" && saw 1 "type: run damaged$" &&
        line "get $address/hello.lua" && saw 1 "in hello.lua.$" && line "mem" && saw 1 "MB, .*MB free.$" && sleep 1 && free > "$log.2" &&
        line "run lua hello.lua" && saw 1 "hello from Lua 5.4  *0.25  *0$" && saw 1 "^private stays private" && saw 1 "^your name" &&
        line "rygaan" && press backspace && saw 1 "^hello rygaan" && saw 1 "^This program has ended" && press esc && sleep 0.5 &&
        line "run damaged" && saw 1 "^damaged crashed. Its file is damaged" && press esc && sleep 0.5 &&
        line "run test mine" && saw 1 "^red, and the test is done" && saw 1 "^test crashed. It used memory" && press esc && sleep 0.5 &&
        line "run test fetch" && saw 1 "^test crashed. It asked RYGAN for something that doesn't exist" && press esc && sleep 0.5 &&
        line "read mine" && saw 1 "^three$" && line "read private" && saw 1 "^secret$" &&
        line "run test calculate 2" && terminal && line "run test calculate 3" && terminal && line "run life" && terminal &&
        line "run snake" && sleep 1 && mouse 9 9 false && sleep 0.3 && echo "screendump $log.3" && sleep 0.3 && terminal &&
        line "run lua" && saw 1 "^Too many programs" && saw 1 "calculated right with 2" && saw 1 "calculated right with 3" &&
        echo "screendump $log.4" && sleep 0.3 &&
        for i in 1 2 3 4; do click 330 788 && sleep 0.2 && press esc && sleep 0.5; done && line "run lua" && saw 1 "^Lua 5.4" &&
        line "while true do end" && sleep 1 && press ctrl-c && sleep 0.5 && line "mem" && sleep 1 && line "uptime" && saw 1 "running for" && free > "$log.5"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000

if ! grep -q "running for" "$log" || grep -q "WRONG" "$log" || ! cmp "$log.2" "$log.5" || cmp -s "$log.3" "$log.4"; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi
echo "RYGAN runs several programs at once, also those that others wrote, and keeps them away from what isn't theirs."
