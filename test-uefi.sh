#!/bin/sh
# Starts RYGAN on PCs with UEFI in place of a BIOS. The first one is a VM: RYGAN has to move to its disk, and find it again the next
# time, also if the version on there is an older one. The second one is like a real PC: it starts from a USB stick, its mouse has
# USB, and so does its keyboard, which someone plugs in later. And RYGAN has to leave its disk alone.
. ./test-tools.sh
uefi=1
truncate -s 128M "$log.disk"

{
    saw 1 "^RYGAN .* is on the disk now" && saw 1 "^Type help" && sleep 1 && app 1 && line "write mine this is mine" && sleep 0.5 &&
        line "reboot" && saw 1 "^2  RYGAN .* from the CD or USB stick" && saw 2 "^Type help" && sleep 1 && app 1 &&
        line "read mine" && saw 1 "^this is mine" && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "RYGAN doesn't work on a VM with UEFI."

make_old
{
    saw 1 "^2  RYGAN $old" && press 1 && saw 1 "^RYGAN $new is on the disk now" && saw 1 "^Hello from RYGAN $new" &&
        saw 1 "^Type help" && sleep 1 && app 1 && line "reboot" && saw 2 "^2  RYGAN $old" && press 2 &&
        saw 1 "^Hello from RYGAN $old" && saw 2 "^Type help" && sleep 1 && app 1 && line "read mine" && saw 1 "^this is mine"
    echo quit
} | vm
grep -q "^this is mine" "$log" || failed "RYGAN doesn't start the version that's picked."

: > "$log" && : > "$log.disk" && truncate -s 8M "$log.disk"
double_click() {  # on the icon of the terminal. This mouse only tells how far it moves, and that counts twice if it's fast
    echo "mouse_move -2000 -2000" && sleep 0.3 && echo "mouse_move 24 15" && sleep 0.3 &&
        for button in 1 0 1 0; do echo "mouse_button $button" && sleep 0.1; done
}
{
    saw 1 "^Your files are only in the memory" && saw 1 "^RYGAN can't find a keyboard" && saw 1 "^Screen: 1920 x 1080 dots" &&
        saw 1 " USB hub" && saw 1 " USB mouse" && echo "device_add usb-kbd,id=keys,bus=usb.0,port=1.2" && sleep 2 &&
        press alt-x && sleep 0.5 && double_click && line "hardware" && saw 1 " USB keyboard" &&
        echo "device_del keys" && sleep 1 && echo "device_add usb-kbd,id=keys,bus=usb.0,port=1.3" && sleep 1.5 &&
        line "say it works" && saw 1 "^it works" && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | iso=null-co:// vm -cpu max,-hypervisor -machine pc,vmport=off,i8042=off -vga none -device VGA,vgamem_mb=8 -device qemu-xhci,id=usb \
    -device usb-hub,bus=usb.0,port=1 -device usb-mouse,bus=usb.0,port=2 -device usb-storage,bus=usb.0,port=3,drive=stick \
    -drive if=none,id=stick,format=raw,readonly=on,file=rygan.iso
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "RYGAN doesn't work on a PC that only has USB."
[ "$(tr -d '\0' < "$log.disk" | wc -c)" = 0 ] || failed "RYGAN has written on a real PC's disk."
echo "RYGAN starts with UEFI from a CD, its disk and a USB stick, and works with a USB keyboard and a USB mouse."
