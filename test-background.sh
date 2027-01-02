#!/bin/sh
# Boots RYGAN and runs programs without a window: right away, every minute, at a time and when it starts.
. ./test-tools.sh
site=$(mktemp -d)
cp build/store/* "$site/"
cat > "$site/log.py" <<'END'
import sys, time
with open(sys.argv[1], "a") as file:
    file.write("log at %02d:%02d\n" % time.localtime()[3:5])
print("logged", repr(sys.stdin.read()))
END
cat > "$site/forever.c" <<'END'
#include <stdio.h>
#include <unistd.h>
int main(int count, char **words) {
    FILE *file = fopen(words[1], "w");
    fputs("half a line", file);
    fflush(file);
    for (int i = 1;; i++) {
        printf("round %d\n", i);
        sleep(1);
    }
}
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
truncate -s 64M "$log.disk"

# Waits until this file is there, because its program has started at its time.
wait_for() {
    for i in $(seq 60); do
        line "count $1" && sleep 3 && grep -q "^1 line, 3 words" "$log" && return
    done
    return 1
}

{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "timezone central" && line "write store-address $address" && saw 1 "^Saved in store-address" &&
        line "install python" && saw 1 "type: run python$" &&
        for name in log.py forever.c; do line "get $address/$name" && saw 1 "in $name.$" || exit; done &&
        line "compile forever.c" && saw 1 "^Compiled" &&
        line "background python log.py diary" && saw 1 "goes into the file output/python-log.py-diary$" && sleep 3 &&
        line "read output/python-log.py-diary" && saw 1 "^logged ''$" && line "read diary" && saw 1 "^log at 11:5[0-9]$" &&
        line "background nothing" && saw 1 "^There is no program with that name" &&
        line "schedule" && saw 1 "^RYGAN doesn't start anything by itself yet" &&
        line "schedule 25:00 python log.py diary" && saw 1 "^Type when, and then the program" &&
        line "schedule 1min python log.py minutes" && saw 1 "^From now on, RYGAN starts that by itself" &&
        line "schedule 12:00pm python log.py noon" && line "schedule 12:00am python log.py night" &&
        line "schedule start forever kept" && line "schedule hour python log.py hours" && line "schedule 1min python log.py never" &&
        saw 6 "^From now on" && line "schedule remove 6" && saw 1 "^Removed.$" && line "schedule" && saw 1 "^5  hour python log.py hours$" &&
        line "background forever kept" && saw 2 "goes into the file output/forever-kept$" && sleep 1 &&
        line "background forever kept" && saw 1 "^It's still running" &&
        for name in snake snake snake snake; do line "run $name" && sleep 1 && app 1 || exit; done &&
        line "running" && saw 1 "^forever kept  no window" && saw 4 "^snake  *Alt+" && line "stop snake" && sleep 1 &&
        wait_for noon && sleep 12 && line "read output/forever-kept" && saw 1 "^round 20$" &&
        line "stop forever" && sleep 1 && line "read kept" && saw 1 "^half a line" &&
        line "read minutes" && saw 1 "^log at 11:5[0-9]$" && line "read noon" && line "read hours" && saw 3 "^log at 12:00$" &&
        line "read night" && sleep 1 &&
        line "background forever kept2" && sleep 1 && line "reboot" && saw 2 "^Type help" && sleep 4 && app 1 &&
        line "read kept2" && saw 2 "^half a line" && line "running" && saw 2 "^forever kept  no window" &&
        line "shutdown" && sleep 4
    echo quit 2> /dev/null
} | vm -nic user,model=e1000 -rtc base=2027-07-04T16:57:30

[ "$(tail -n 1 "$log")" = "> shutdown" ] || failed
echo "RYGAN runs programs without a window, starts them by itself and keeps what they print."
