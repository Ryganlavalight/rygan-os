#!/bin/sh
# Opens the Linux window, runs a script of commands in there that compares what they print with what Linux prints, and tries what
# the keys and the X of the window do. The files have to be there after a restart. All of it once with a BIOS and once with UEFI.
. ./test-tools.sh
site=$(mktemp -d)
cat > "$site/all.sh" <<'END'
is() { [ "$2" = "$3" ] && good=$((good + 1)) || printf '\nWRONG: %s: %s\n' "$1" "$2"; }
mkdir /root/work; cd /root/work || exit
printf 'b 2\na 10\nc 1\n' > list
is pipe "$(sort list | cut -d' ' -f1 | tr '\n' ,)" "a,b,c,"
is numbers "$(seq 1 20000 | sort -rn | head -1; seq 1 20000 | awk '{s += $1} END {print s}')" "20000
200010000"
is endless "$(yes | head -3 | wc -l)" 3
is long "$(ls -l list | awk '{print $1, $2, $3, $4, $5}')" "-rw-r--r-- 1 root root 13"
ln -s list short; ln list twin; is links "$(readlink short) $(stat -c %h list) $(cat short | wc -l)" "list 2 3"
chmod 640 list; is rights "$(stat -c %A list)" "-rw-r-----"
echo 'echo ran $1' > run; ./run 2> wrong; is denied "$? $(cat wrong | grep -c denied)" "126 1"; chmod +x run; is script "$(./run well)" "ran well"
touch -d '2020-02-03 04:05:06' list; is time "$(date -u -r list +%F.%T)" 2020-02-03.04:05:06
mkdir -p a/b; mv run a/b; is tree "$(find a | sort | tr '\n' ' ')" "a a/b a/b/run "; rmdir a 2> /dev/null; is full $? 1
tar cf all.tar a list && mkdir copy && tar xf all.tar -C copy && is tar "$(cmp list copy/list && diff -r a copy/a && echo same)" same
dd if=/dev/urandom of=big bs=1M count=20 2> /dev/null; gzip -c big | gunzip | cmp - big; is big "$? $(stat -c %s big)" "0 20971520"
sh -c 'exit 7'; is result $? 7; sh -c 'kill -TERM $$' > /dev/null; is signal $? 143
is trap "$(sh -c 'trap "echo got it; exit" USR1; kill -USR1 $$; sleep 5')" "got it"
sleep 30 & kill $!; wait $!; is background $? 143
(sleep 1; echo late > later) & wait; is wait "$(cat later)" late
mkfifo pipe; echo through > pipe & is fifo "$(cat pipe)" through
(echo > /nothing/here) 2> /dev/null; is missing $? 1; rm -rf /root/work/a; is removed "$(ls -d a 2> /dev/null)" ""
echo gone > open; exec 3< open; rm open; is unlinked "$(cat <&3)" gone; exec 3<&-
is proc "$(cat /proc/self/comm) $(readlink /proc/self/exe) $(readlink /proc/self/cwd)" "cat /bin/busybox /root/work"
is system "$(uname -sm) $(id -u) $(tty)" "Linux x86_64 0 /dev/tty1"
is outside "$(ls /../../ | grep -c '^secret$')$(cat /../secret ../../../secret 2> /dev/null)" 0
is internet "$(wget -qO - $1/hello)" "hello from your PC"
echo "question" | nc -l -p 4000 > answer & sleep 1; is server "$(echo reply | nc 127.0.0.1 4000)" question; wait; is client "$(cat answer)" reply
ping -c 1 -W 5 10.0.2.2 > /dev/null; is ping $? 0
rm big; sync; printf '\n%s answers were right.\n' $good
END
echo "hello from your PC" > "$site/hello"
python3 -c '
import functools, http.server, sys
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' "$site" > "$log.1" 2> /dev/null &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.1")"

web=$((20000 + $$ % 10000))

# Asks the page for files from your PC for something, with a file. The answer goes into another one.
pc() {
    curl -s -m 60 -H Expect: -H "code: $(sed -n 's/^It asks for this code: //p' "$log" | tail -n 1)" -H "do: $1" -H "name: $2" --data-binary "@$3" -o "$4" \
        "http://127.0.0.1:$web/pc"
}

# Gets a backup of all files and puts the Linux folder back.
back_up() {
    pc backup "" /dev/null "$log.zip" && unzip -q -o -d "$site/back" "$log.zip"
}
put_back() {
    for part in "$site"/back/linux/part-*; do
        pc replace "linux/${part##*/}" "$part" "$log.answer" && grep -q "^Saved" "$log.answer" || return
    done
}

for uefi in "" 1; do
    rm -f "$log.disk" && truncate -s 256M "$log.disk" && : > "$log"
    {
        saw 1 "^Network: on" && saw 1 "^Type help" && sleep 2 && app 1 && line "write secret mine" && saw 1 "^Saved in secret" && app 7 && saw 1 "^window, type exit" && sleep 1 &&
            line "wget -q $address/all.sh; sh all.sh $address" && saw 1 "answers were right" && sleep 1 &&
            line "sleep 1000" && sleep 1 && press ctrl-c && sleep 1 && line 'echo stopped: $?' && saw 1 "^stopped: 130$" &&
            line "sleep 1000" && sleep 1 && press ctrl-z && saw 1 "Stopped" && sleep 0.5 && line "fg" && sleep 1 && press ctrl-c && sleep 1 &&
            line "vi note" && sleep 1 && press i && letters "from vi" && press esc && sleep 1 && line ":wq" && sleep 1 &&
            line "cat no*" && saw 1 "^from vi$" &&
            line "stty size" && saw 1 "^25 80$" && press alt-up && sleep 1 && line "stty size" && saw 1 "^46 158$" && press alt-down && sleep 1 &&
            line "trap 'echo saved > saved; exit' HUP; while :; do sleep 1; done" && sleep 8 && click 737 91 && sleep 4 &&
            app 7 && saw 2 "^window, type exit" && app 7 && saw 3 "^window, type exit" && sleep 1 && line "exit" && sleep 1 &&
            line "cat saved" && saw 1 "^saved$" && app 1 && line "read linux/root/saved" && saw 2 "^saved$" &&
            line "pc" && saw 1 "^It asks for this code" && ! back_up 2> /dev/null && grep -q "^Close the Linux window" "$log.zip" &&
            press alt-6 && sleep 0.5 && line "exit" && sleep 2 && back_up && app 7 && saw 4 "^window, type exit" && sleep 1 &&
            line "rm note; exit" && sleep 2 && put_back &&
            app 1 && line "reboot" && saw 2 "^Type help" && sleep 2 && app 7 && saw 5 "^window, type exit" && sleep 1 &&
            line "cat no* work/later" && saw 1 "^late$"
        echo quit
    } | vm -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80
    grep -q "^29 answers were right" "$log" && [ "$(tail -n 2 "$log" | head -n 1)" = "late" ] && ! grep -q "WRONG" "$log" || failed
done
echo "Linux's programs work in their window, with a BIOS and with UEFI, and only see their own folder."
