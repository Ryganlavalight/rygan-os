#!/bin/sh
# Lets RYGAN make a CD and downloads it from its website. A new VM has to start from that CD, move to its own disk and make a
# CD, too. Both have to be exactly the same, apart from the times in them. And a PC with UEFI has to start from that as a USB stick.
. ./test-tools.sh
web=$((10000 + $$ % 20000))
version=$(sed -n 's/^#define VERSION "\(.*\)"$/\1/p' kernel/kernel.h)

make_cd() {  # and saves it with this name
    line "build cd" && saw 1 "^http://.*/my-rygan.iso" 300 && sleep 0.5 &&
        curl -s -S -m 60 -o "$1" "http://127.0.0.1:$web/my-rygan.iso" && line "shutdown" && sleep 3
}

# The first one also has a file of ours, next to the code.
: > "$log.disk" && truncate -s 256M "$log.disk"
{
    saw 1 "^Type help" && sleep 1 && app 1 && line "write code/$version/mine this is mine" && make_cd "$log.iso1"
    echo quit 2> /dev/null
} | vm -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80
[ -s "$log.iso1" ] || failed "RYGAN can't make a CD."

: > "$log" && : > "$log.disk" && truncate -s 256M "$log.disk"
iso="$log.iso1"
{
    saw 1 "^RYGAN $version is on the disk now" && saw 1 "^Type help" && sleep 1 && app 1 && echo "eject -f ide1-cd0" &&
        line "reboot" && saw 2 "^Type help" && sleep 1 && app 1 && line "read rygan/$version/code/mine" &&
        saw 1 "^this is mine" && make_cd "$log.iso2"
    echo quit 2> /dev/null
} | vm -boot order=cd -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80
[ -s "$log.iso2" ] || failed "RYGAN doesn't work from the CD that RYGAN has made."

python3 - "$log.iso1" "$log.iso2" <<'END' || failed "The two CDs aren't the same."
import struct, sys
def read(name):
    data = bytearray(open(name, "rb").read())
    start = next(at for at in range(0, len(data), 2048) if data.startswith(b"This disk belongs to", at + 384))
    at = start + struct.unpack("<Q", data[start + 496:start + 504])[0] * 512  # the list of files
    for file in range(at, at + 4096 * 128, 128):
        data[file + 120:file + 128] = bytes(8)  # when it has changed
    return data
one, two = map(read, sys.argv[1:])
sys.exit(one != two)
END
: > "$log" && truncate -s 0 "$log.disk" && truncate -s 8M "$log.disk"
{
    saw 1 "^Your files are only in the memory" && saw 1 "^Type help"
    echo quit
} | uefi=1 iso=null-co:// vm -cpu max,-hypervisor -device qemu-xhci -device usb-storage,drive=stick \
    -drive if=none,id=stick,format=raw,readonly=on,file="$log.iso2"
grep -q "^Type help" "$log" || failed "A PC with UEFI doesn't start from the CD that RYGAN has made."
echo "RYGAN makes a CD that starts a new VM and a PC with UEFI, and that VM makes exactly the same CD again."
