#!/bin/sh
# Boots RYGAN with pages that programs make, like the guest book, and uses its terminal from a phone.
. ./test-tools.sh
site=$(mktemp -d)
cp build/store/* "$site/"
cat > "$site/bad.py" <<'END'
import sys
form = sys.stdin.read()
if form == "loop":
    while True: pass
if form == "much":
    for i in range(3000): print("x" * 1000)
if form == "file":
    open("guests")
print("form:", form)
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
web=$((20000 + $$ % 10000))

# Gets a page of RYGAN's website, and checks its status and a text in it. What comes after that goes to curl.
page() {
    path=$1 status=$2 text=$3
    shift 3
    [ "$(curl -s -m 30 -o "$site/answer" -w '%{http_code}' "$@" "http://127.0.0.1:$web$path")" = "$status" ] &&
        { [ -z "$text" ] || grep -aq "$text" "$site/answer"; } && return
    echo "FAILED: $path isn't $status \"$text\", but:" >&2
    head -c 600 "$site/answer" >&2
    return 1
}

# Asks the page with the terminal for something.
phone() {
    page /phone "$2" "$3" -X POST -H "do: $1" -H "code: $code" -H "password: $4" -H "line: $4"
}

{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 && line "write store-address $address" && saw 1 "^Saved in store-address" &&
        for name in python guestbook; do line "install $name" && saw 1 "type: run $name$" || exit; done &&
        line "get $address/bad.py" && saw 1 "in bad.py.$" &&
        line "page phone guestbook guests" && saw 1 "^RYGAN needs that page itself" &&
        line "page guestbook guestbook guests" && saw 1 "^The program makes this page now: http://10.0.2.15/guestbook$" &&
        line "page bad python bad.py" && saw 2 "^The program makes this page" &&
        page /guestbook 200 "<h1>Guest book" && page /guestbook 200 "Thank you" -d "name=Ann+Lee&text=Hi%0D%0A%3Cscript%3E+caf%C3%A9" &&
        grep -q "Ann Lee: Hi &#60;script&#62; café" "$site/answer" &&
        page /guestbook 200 "Thank you" -d "name=Ann+Lee&text=Hi%0D%0A%3Cscript%3E+caf%C3%A9" && page /guestbook 200 "type your name" -d "name=Bob" &&
        curl -s -m 30 -D - "http://127.0.0.1:$web/guestbook" | grep -q "^Content-Security-Policy: sandbox allow-forms" &&
        for i in 1 2 3 4 5 6 7 8; do curl -s -m 60 -d "name=guest$i&text=hello" -o "$log.7" "http://127.0.0.1:$web/guestbook" & done && sleep 12 &&
        line "count guests" && saw 1 "^9 lines" &&
        page "/bad?a=1" 200 "^form: a=1" && page /bad 200 "^form: hi" -d hi && page "/bad?file" 500 "Error" &&
        page "/bad?loop" 500 "took too long" && page "/bad?much" 500 "printed too much" && page /nothing 404 "no page" &&
        page /guestbook 413 "too much" --data-binary "@$site/python" -H Expect: &&
        line "page remove bad" && saw 1 "^Removed.$" && page /bad 404 "no page" &&
        code= && phone open 403 "page is closed" wrong &&
        line "phone" && saw 1 "New password: " && line "short" && saw 1 "^That's too short" &&
        line "phone" && saw 2 "New password: " && line "correct horse" && saw 1 "Once more: " && line "correct horse" &&
        saw 1 "^Open this page on your phone: http://10.0.2.15/phone$" &&
        page /phone 200 "<title>RYGAN's terminal" && phone show 403 "Type the password" && phone open 403 "isn't the password" wrong &&
        phone open 200 "^[0-9a-f]*$" "correct%20horse" && code=$(cat "$site/answer") && [ ${#code} = 32 ] &&
        line "say half" && saw 1 "^half$" && letters "wri" && sleep 1 && phone type 200 "" "say%20100%25%20from%20the%20phone" && sleep 1 && saw 1 "^100% from the phone$" &&
        phone show 200 "^100% from the phone$" && ! grep -q "correct" "$site/answer" && tail -n 1 "$site/answer" | grep -q "^> $" &&
        phone type 200 "" "wait%20500" && sleep 1 && phone stop 200 "" && sleep 1 && phone type 200 "" "say%20awake" && saw 1 "^awake$" &&
        real=$code && code=00000000000000000000000000000000 && phone type 403 "Type the password" "say%20intruder" && code= &&
        for i in 1 2 3 4 5 6 7 8 9 10; do phone open 403 "isn't the password" wrong || exit; done &&
        phone open 403 "Wait a minute" "correct%20horse" && code=$real && phone show 200 "awake" &&
        line "phone off" && saw 1 "^The page is closed" && phone show 403 "page is closed" &&
        line "shutdown" && sleep 4
    echo quit 2> /dev/null
} | vm -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80

[ "$(tail -n 1 "$log")" = "> shutdown" ] && ! grep -q "intruder\|correct horse" "$log" || failed
echo "RYGAN's website runs programs, keeps guests away from the rest and has a terminal for your phone."
