#!/bin/sh
# Boots two RYGANs in the same network. They find each other, chat, send a file and play a game to its end. Someone else in there
# tells them nonsense.
. ./test-tools.sh
iso=${iso:-rygan.iso}
one=$log two=$log.two port=$((20000 + $$ % 10000)) store=$(mktemp -d)
cp build/store/* "$store/"
cp "$log.disk" "$two.disk"
mkfifo "$log.in1" "$log.in2"
python3 -c '
import functools, http.server, sys
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' "$store" > "$log.1" 2> /dev/null &
trap 'kill $(jobs -p) 2> /dev/null; rm -rf "$store" "$one" "$one".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.1")"

# A switch: what's for one computer only goes to that one. Otherwise, QEMU's own router would answer in place of the second VM. Each
# one sends to the switch's port, and gets its packets at the next ones.
python3 -c '
import socket, sys
port, places = int(sys.argv[1]), {}
switch = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
switch.bind(("127.0.0.1", port))
while True:
    try:
        packet, (_, source) = switch.recvfrom(2000)
    except ConnectionError:  # one of them has not started yet
        continue
    places[packet[6:12]] = source
    for to in range(port + 1, port + 4):
        if to != source and places.get(packet[:6], to) == to:
            switch.sendto(packet, ("127.0.0.1", to))' $port &
plug() {  # which of the ports
    echo "socket,udp=127.0.0.1:$port,localaddr=127.0.0.1:$((port + $1))"
}
qemu-system-x86_64 -M none -display none -netdev user,id=home,hostfwd=tcp:127.0.0.1:$port-10.0.2.15:80 -netdev "$(plug 3),id=plug" \
    -netdev hubport,id=h1,hubid=1,netdev=home -netdev hubport,id=h2,hubid=1,netdev=plug &
vm -netdev "$(plug 1),id=card" -device e1000,netdev=card,mac=52:54:00:00:00:01 < "$one.in1" &
exec 3> "$one.in1"
saw 1 "^Network: on" && sleep 3  # so that it gets the first address
(log=$two && vm -netdev "$(plug 2),id=card" -device e1000,netdev=card,mac=52:54:00:00:00:02 < "$one.in2") &
exec 4> "$one.in2"

first() {
    log=$one && "$@" >&3
}
second() {
    log=$two && "$@" >&4
}
both() {
    first "$@" && second "$@"
}

# Sends packets that say they come from someone who tells everyone its name: the address and what it says.
shout() {
    python3 -c '
import socket, struct, sys
def total(data):
    number = sum(struct.unpack("!%dH" % (len(data) // 2), data))
    number = (number & 0xffff) + (number >> 16)
    return ~(number + (number >> 16)) & 0xffff
out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
source, text = socket.inet_aton(sys.argv[2]), eval(sys.argv[3])
udp = struct.pack("!4H", 7469, 7469, 8 + len(text), 0) + text
ip = struct.pack("!BBHHHBBH4s4s", 69, 0, 20 + len(udp), 0, 0, 64, 17, 0, source, b"\xff" * 4)
ip = ip[:10] + struct.pack("!H", total(ip)) + ip[12:]
out.sendto(b"\xff" * 6 + b"\x52\x54\x00\x00\x00\x99\x08\x00" + ip + udp, ("127.0.0.1", int(sys.argv[1])))' $port "$1" "$2"
}

# Clicks on this character in the window of Chat.
at() {
    click $((112 + 8 * $1)) $((120 + 16 * $2))
}

stranger() {
    [ "$(curl -s -m 20 -o /dev/null -w '%{http_code}' -H "rygan: $1" "http://127.0.0.1:$port/rygan")" = 403 ] && return
    echo "FAILED: a stranger may say $1" >&2
    return 1
}

test_all() {
    both saw 1 "^Type help" && sleep 5 && both app 1 &&
        first line "write store-address $address" && first saw 1 "^Saved in store-address" &&
        second line "write store-address $address" && second saw 1 "^Saved in store-address" &&
        shout 10.0.2.77 'b"RYGAN 1 "' && shout 10.0.2.77 'b"RYGAN 1 \x1b[2J"' && shout 192.168.9.9 'b"RYGAN 1 outside"' &&
        shout 10.0.2.78 'b"RYGAN 2 later"' && shout 10.0.2.79 'b"RYGAN 1 " + b"long" * 300' && shout 10.0.2.15 'b"RYGAN 1 myself"' &&
        first line "name kitchen" && first saw 1 "^This RYGAN's name is kitchen" && sleep 1 &&
        first line "network" && first saw 1 "^Other RYGAN: RYGAN-2 (10.0.2.16)" && first saw 1 "^Other RYGAN: longlonglonglonglon (10.0.2.79)" &&
        second line "network" && second saw 1 "^Other RYGAN: kitchen (10.0.2.15)" &&
        stranger "chat hello" && stranger "take 1" &&
        first line "install chat" && first saw 1 "type: run chat" && second line "write secret private" && second saw 1 "^Saved in secret" &&
        first line "write photo cheese" && first saw 1 "^Saved in photo" &&
        first line "chat" && first saw 1 "^Chat$" && sleep 2 && first at 3 2 && first line "hello there" &&
        first saw 1 "^chat hello there$" && second saw 1 "^chat hello there$" && sleep 1.5 && second echo "screendump $one.news" &&
        second click 1100 788 && second saw 1 "^To read that, type: install chat" && second line "install chat" && second saw 1 "type: run chat" &&
        second click 1100 788 && second saw 1 "^Chat$" && sleep 2 && second line "hi kitchen" && first saw 1 "^chat hi kitchen$" &&
        first line "/send" && sleep 1 && first echo "screendump $one.choose" && sleep 0.5 && first press down down down down down ret && second saw 1 "^file 1 7 photo$" && sleep 1 &&
        second echo "screendump $one.file" && sleep 0.5 && second at 30 23 && second saw 1 "^Saved as downloads/photo.$" &&
        second line "/play" && first saw 1 "^game$" && second saw 1 "^game$" && sleep 1 &&
        first at 57 7 && second saw 1 "^game 1$" && sleep 0.5 && first at 57 7 && second at 61 7 && first saw 1 "^game 12$" && sleep 0.5 &&
        first at 57 7 && second saw 1 "^game 121$" && sleep 0.5 && second press left right tab && first saw 1 "^game 1212$" && sleep 0.5 &&
        first at 57 7 && second saw 1 "^game 12121$" && sleep 0.5 && second at 61 7 && first saw 1 "^game 121212$" && sleep 0.5 &&
        first at 57 7 && second saw 1 "^game 1212121$" && sleep 1 && second at 61 7 && sleep 1 &&
        first echo "screendump $one.won" && second echo "screendump $one.lost" && sleep 1 &&
        second press alt-x && second app 1 && second line "read downloads/photo" && second saw 1 "^cheese$" &&
        first line "one more" && second saw 1 "^chat one more$" && second echo quit && first line "anyone" && first saw 1 "^That didn't arrive" 30
}
test_all
result=$?
[ -z "$pictures" ] || cp "$one".news "$one".choose "$one".file "$one".won "$one".lost "$pictures/"
both echo quit 2> /dev/null
if [ $result != 0 ] || grep -q "^game 12121212" "$one" "$two" || grep -q "outside\|myself\|later" "$one"; then
    echo "FAILED. The logs:"
    cat "$one" "$two"
    exit 1
fi
echo "Two RYGANs find each other, chat, send a file and play a game, and don't listen to strangers."
