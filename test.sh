#!/bin/sh
# Boots RYGAN without a window, uses its mouse and keyboard and checks the answers in its log from the serial port. At the
# end, it boots our own bootloader.
log=$(mktemp)
trap 'rm -f "$log" "$log".[1-9] "$log.disk" "$log.copy"' EXIT
truncate -s 8M "$log.disk"

# QEMU only moves the exact mouse for commands in JSON, so sed puts the simple ones into JSON as well.
vm() {
    sed -u -e '1i {"execute": "qmp_capabilities"}' \
        -e '/^{/!s/.*/{"execute": "human-monitor-command", "arguments": {"command-line": "&"}}/' |
        qemu-system-x86_64 -m 512 -cdrom rygan.iso -boot d -drive file="$log.disk",format=raw -display none \
            -serial file:"$log" -qmp stdio > /dev/null
}

# Waits up to 30 seconds until something is in the log this many times.
saw() {
    for i in $(seq 150); do
        [ "$(grep -c "$2" "$log")" -ge "$1" ] && return
        sleep 0.2
    done
    echo "FAILED: the log doesn't have \"$2\" $1 times" >&2
    return 1
}

# Presses these keys.
press() {
    for key in "$@"; do
        echo "sendkey $key 20"
    done
}

# Presses these keys, and then Enter.
enter() {
    press "$@" ret
}

# Moves the mouse to this place on the 1280x800 screen, with its button up (false) or down (true).
mouse() {
    echo "{\"execute\": \"input-send-event\", \"arguments\": {\"events\": [" \
        "{\"type\": \"abs\", \"data\": {\"axis\": \"x\", \"value\": $(($1 * 32768 / 1280 + 1))}}," \
        "{\"type\": \"abs\", \"data\": {\"axis\": \"y\", \"value\": $(($2 * 32768 / 800 + 1))}}," \
        "{\"type\": \"btn\", \"data\": {\"button\": \"left\", \"down\": $3}}]}}"
}

# Drags from one place to another.
drag() {
    mouse $1 $2 false && mouse $1 $2 true && mouse $3 $4 true && mouse $3 $4 false && sleep 0.3
}

click() {
    drag $1 $2 $1 $2
}

# Clicks on the app in this line of the menu.
app() {
    click 60 788 && click 60 $((690 + 24 * $1))
}

picture() {
    mouse 9 9 false && sleep 0.3 && echo "screendump $log.$1" && sleep 0.5
}

# The VM has 512 MB. The first mem has a typo in the middle, and the second one comes from the up arrow. The two files
# on the empty disk are the programs. QEMU takes a moment to type, so there is a sleep before the click that goes from
# Notes back to the terminal. Without anyone at the keyboard, the snake runs into the wall after 5 seconds. At the end,
# the terminal's window is dragged away and back, and then closed.
{
    saw 1 "^Memory: 5[01][0-9] MB, [45][0-9][0-9] MB free. Self-test passed.$" && saw 1 "^Disk: 8 MB, 2 files.$" &&
        saw 1 "^Type help" && sleep 1 && picture 1 && app 1 && picture 2 &&
        enter h e l p && saw 1 "^shutdown  turns the VM off$" &&
        enter m x m left backspace e && saw 2 "MB free" &&
        enter up && saw 3 "MB free" &&
        enter spc shift-w h a t && saw 1 "doesn't know \"What\"" &&
        enter u p t i m e && saw 1 "running for 0:0[0-9]:0*[1-9]" &&
        enter r u n spc o o p s && saw 1 "^oops crashed. It used memory" &&
        app 3 && app 1 && enter b u s y && saw 1 "^Working" && picture 3 && sleep 1 && picture 4 && saw 1 "^Done" &&
        enter w r i t e spc l i s t spc m i l k && saw 1 "^Saved in list.$" &&
        enter w r i t e spc l i s t spc e g g s && saw 2 "^Saved in list.$" &&
        app 2 && enter j a m && press u p t i m e && sleep 1 && app 1 &&
        enter r e b o o t && saw 1 "^Disk: 8 MB, 4 files.$" && saw 2 "^Type help" && sleep 1 && app 1 &&
        enter r e a d spc l i s t && saw 1 "^milk$" && saw 1 "^eggs$" &&
        enter r e a d spc n o t e s && saw 1 "^jam$" && saw 1 "^uptime$" &&
        enter d e l e t e spc l i s t && saw 1 "^Deleted.$" &&
        enter r u n spc s n a k e && saw 1 "^Game over" && press esc && sleep 1 &&
        picture 5 && drag 300 50 500 250 && picture 6 && drag 500 250 300 50 && picture 7 &&
        click 680 50 && picture 8 && app 1 &&
        enter c r a s h && saw 1 "It ran out of stack space" && saw 1 "stop and start" &&
        echo system_reset && saw 1 "^Disk: 8 MB, 3 files.$" && saw 3 "^Type help" && sleep 1 && app 1 &&
        enter s h u t d o w n && sleep 3
    echo quit 2> /dev/null
} | vm

# If the VM is still on a second after that last command, RYGAN adds a line.
if [ "$(tail -n 1 "$log")" != "> shutdown" ]; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi

# Whether two pictures are the same above the taskbar, where the clock is.
same() {
    cmp -s -n $((776 * 1280 * 3)) "$log.$1" "$log.$2"
}

# In 1 and 8 there is no window. 3 and 4 show the system monitor while a command kept the processor busy. The window is at
# one place in 5 and 7, and at another one in 6.
if ! same 1 8 || same 1 2 || same 3 4 || same 5 6 || ! same 5 7; then
    echo "FAILED. The desktop doesn't look right."
    exit 1
fi

# A disk with something else on it, just before the end of its first MB, has to stay exactly as it is.
rm "$log.disk"
truncate -s 1000K "$log.disk"
echo "something else" >> "$log.disk"
truncate -s 8M "$log.disk"
cp "$log.disk" "$log.copy"
: > "$log"
{
    saw 1 "^Type help"
    echo quit
} | vm
if ! saw 1 "^Disk: 8 MB, but something else is on it" || ! cmp "$log.disk" "$log.copy"; then
    echo "FAILED. RYGAN didn't leave the other disk alone."
    exit 1
fi
echo "RYGAN boots to its desktop, opens its apps, obeys its commands, does several things at once and keeps its files."

# Our own bootloader, up to the text that asks for a key. The BIOS's text screen has a byte with the colour, 7, behind every
# character. This VM has 128 MB of memory, and the BIOS keeps a bit of it.
text_is_right() {
    tr -d '\007' < "$log.9" | grep -q "this line comes from there.* has 127 MB of memory.*Press a key"
}

# One key switches on the graphics, and the next one takes the processor to 64-bit mode. On the way there, its 32-bit mode
# paints the last of the 1280 x 800 dots green. Only the 64-bit mode writes in white.
picture_is_right() {
    [ "$(sed -n 2p "$log.8")" = "1280 800" ] && [ "$(tail -c 3 "$log.8" | od -An -tx1)" = " 00 ff 00" ] \
        && LC_ALL=C grep -qaP '\xff\xff\xff' "$log.8"
}

# Sends the VM commands, again and again for up to 30 seconds, until something is right.
until_right() {
    for i in $(seq 150); do
        $1 && return
        echo "$2" && sleep 0.2
    done
}

# It has to start as a hard disk, too: from a CD, the BIOS loads a bit more than the first 512 bytes.
for disk in "-cdrom bootloader.iso" "-drive file=build/bootloader/floppy.img,format=raw"; do
    : > "$log.8"
    : > "$log.9"
    {
        until_right text_is_right "pmemsave 0xb8000 4000 \"$log.9\""
        until_right picture_is_right "sendkey spc
            screendump \"$log.8\""
        echo quit
    } | qemu-system-x86_64 $disk -display none -monitor stdio > /dev/null
    if ! text_is_right || ! picture_is_right; then
        echo "FAILED. Our own bootloader doesn't start with $disk."
        exit 1
    fi
done
echo "Our own bootloader starts from a CD and from a hard disk, counts the memory, switches on the graphics and reaches 64-bit mode."
