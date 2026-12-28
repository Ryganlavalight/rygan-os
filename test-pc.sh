#!/bin/sh
# Boots RYGAN with a network card, and sends files to its website and gets them back like a browser on your PC does.
. ./test-tools.sh
mine=$(mktemp -d)
trap 'rm -rf "$mine" "$log" "$log".*' EXIT
truncate -s 16M "$log.disk"
web=$((20000 + $$ % 10000))
head -c 3000000 /dev/urandom > "$mine/big"
echo "from the PC" > "$mine/note"
echo "café" > "$mine/special"
echo "int main(void) { return 1; }" > "$mine/old.c"
printf '#include <stdio.h>\r\n\r\nint main(void) {\r\n\tputs("Hello from my PC");\r\n}\r\n' > "$mine/hello.c"

# Asks the page for something, and checks the status and the text of its answer.
ask() {  # the code, what to do, the name on RYGAN, the file to send, the status and the text
    [ "$(curl -s -m 20 -o "$mine/answer" -w '%{http_code}' -H Expect: -H "code: $1" -H "do: $2" -H "name: $3" \
        --data-binary "@$4" "http://127.0.0.1:$web/pc")" = "$5" ] && grep -aq "$6" "$mine/answer" && return
    echo "FAILED: the page doesn't answer $5 \"$6\" to $2 $3, but:" >&2
    head -c 300 "$mine/answer" >&2
    return 1
}

# Types pc, and reads the code from RYGAN's screen.
open_page() {  # how many times it was typed, with this one
    line "pc" && saw $1 "^It asks for this code: " && code=$(sed -n 's/^It asks for this code: //p' "$log" | tail -n 1)
}

{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        ask 123456 list / /dev/null 403 "page is closed" && open_page 1 && old=$code &&
        curl -s -m 20 "http://127.0.0.1:$web/pc" | grep -q "<title>RYGAN</title>" &&
        ask $code save code/hello.c "$mine/old.c" 200 Saved && ask $code save CODE/hello.c "$mine/hello.c" 409 "already is a file" &&
        ask 111111 replace code/hello.c "$mine/hello.c" 403 "isn't the code" &&
        ask $code load code/hello.c /dev/null 200 "" && cmp "$mine/answer" "$mine/old.c" &&
        ask $code replace code/hello.c "$mine/hello.c" 200 Saved &&
        ask $code save code/hello.c/more "$mine/note" 400 "folders is a file" && ask $code load nothing /dev/null 400 "no file" &&
        ask $code save code/big "$mine/big" 200 Saved && ask $code load code/big /dev/null 200 "" && cmp "$mine/answer" "$mine/big" &&
        ask $code list code/ /dev/null 200 "^3000000 big$" &&
        line "compile code/hello.c" && saw 1 "^Compiled" && line "run hello" && saw 1 "^Hello from my PC$" &&
        sleep 0.3 && press esc && sleep 0.5 && line "edit note" && sleep 0.5 && letters "fresh" && sleep 0.5 &&
        ask $code load note /dev/null 200 "^fresh$" && ask $code replace note "$mine/note" 200 Saved && sleep 0.5 &&
        letters "x" && sleep 0.5 && ask $code load note /dev/null 200 "^from .*PC" && grep -q x "$mine/answer" && app 1 &&
        ask $code save special "$mine/special" 200 Saved && line "edit special" && saw 1 "^edit special$" && sleep 1 &&
        press end backspace e && sleep 0.5 && ask $code load special /dev/null 200 "^cafe$" && app 1 &&
        for i in 2 3 4 5 6 7 8 9; do ask 111111 list / /dev/null 403 "isn't the code" || exit; done &&
        ask 111111 list / /dev/null 403 "too many wrong codes" && ask $code list / /dev/null 403 "page is closed" &&
        open_page 2 && ask $old list / /dev/null 403 "isn't the code" && ask $code list code/ /dev/null 200 "hello.c$" &&
        line "pc off" && saw 1 "^The page is closed" && ask $code list / /dev/null 403 "page is closed" &&
        line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80

if [ "$(tail -n 1 "$log")" != "> shutdown" ]; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi
echo "RYGAN gets files from a PC and gives them back, but only to someone who knows its code."
