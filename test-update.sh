#!/bin/sh
# Lets RYGAN get its next version over the internet, while the CD with this one stays in the drive. What's broken or not newer has
# to leave everything as it is. All of that happens twice at the same time: in a VM with a BIOS, and in one with UEFI.
. ./test-tools.sh
site=$(mktemp -d)
next=$(echo "$new" | tr 0-9 9)
mkdir "$site/good" "$site/broken" "$site/same"
renumber rygan.iso "$site/good/rygan-$next.iso" "$next"
echo "$(sha256sum < "$site/good/rygan-$next.iso" | cut -c -64) $next What's new in it" | tee "$site/broken/rygan" > "$site/good/rygan"
head -c 3000000 "$site/good/rygan-$next.iso" > "$site/broken/rygan-$next.iso"
sed "s/ $next / $new /" "$site/good/rygan" > "$site/same/rygan"
python3 -u -m http.server 0 --bind 127.0.0.1 --directory "$site" > "$site/log" 2>&1 &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while ! grep -q port "$site/log"; do sleep 0.1; done
address=http://10.0.2.2:$(sed -n 's/.* port \([0-9]*\) .*/\1/p' "$site/log")

try() {
    truncate -s 256M "$log.disk"
    {
        saw 1 "^RYGAN $new is on the disk now" && saw 1 "^Type help" && sleep 1 && app 1 && line "write mine this has to stay" &&
            line "update $address/nowhere" && saw 1 "^The website answered: 404" &&
            line "update $address/same" && saw 1 "^You have the newest RYGAN, $new.$" &&
            line "update $address/broken" && saw 1 "^There's a new RYGAN, $next: What's new in it$" && saw 1 "^It has 2 MB.$" &&
            saw 1 "has changed on the way" && line "mem" && saw 2 "MB free" && line "disk" && saw 1 "^Disk: " &&
            line "update $address/good" && saw 1 "^RYGAN $next is on the disk now" && line "reboot" &&
            saw 1 "^Hello from RYGAN $next" && saw 2 "^Type help" && sleep 1 && app 1 && line "read mine" && saw 1 "^this has to stay$" &&
            line "files rygan" && saw 1 "folder  $new/$" && line "shutdown" && sleep 3
        echo quit 2> /dev/null
    } | vm -boot order=cd -nic user,model=e1000
    [ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] && [ "$(grep -c "^Hello from" "$log")" = 2 ] && [ "$(grep -c "^Copying" "$log")" = 2 ] ||
        failed "RYGAN doesn't get its next version${uefi:+ with UEFI}."
}
(log="$log.uefi"; uefi=1; : > "$log"; try) &
try
wait $! || exit 1
echo "RYGAN gets its next version over the internet, also with the old CD in the drive, and refuses what's broken."
