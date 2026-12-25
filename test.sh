#!/bin/sh
# Boots RYGAN without a window, types commands on its keyboard and checks the answers in its log from the serial port.
log=$(mktemp)
trap 'rm -f "$log" "$log".[1-5] "$log.disk" "$log.copy"' EXIT
truncate -s 8M "$log.disk"

vm() {
    qemu-system-x86_64 -m 512 -cdrom rygan.iso -boot d -drive file="$log.disk",format=raw -display none \
        -serial file:"$log" -monitor stdio > /dev/null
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

# Presses these keys, and then Enter.
enter() {
    for key in "$@" ret; do
        echo "sendkey $key 20"
    done
}

# The VM has 512 MB. The first mem has a typo in the middle, and the second one comes from the up arrow. The two files
# on the empty disk are the programs. Without anyone at the keyboard, the snake runs into the wall after 5 seconds.
# QEMU can press a button of the exact mouse, but not move it. The first press tells RYGAN that it's in the top left corner.
{
    saw 1 "^Memory: 5[01][0-9] MB, 5[01][0-9] MB free. Self-test passed.$" && saw 1 "^Disk: 8 MB, 2 files.$" &&
        saw 1 "^Type help" &&
        enter h e l p && saw 1 "^shutdown  turns the VM off$" &&
        enter m x m left backspace e && saw 1 "MB free.$" &&
        enter up && saw 2 "MB free.$" &&
        enter spc shift-w h a t && saw 1 "doesn't know \"What\"" &&
        sleep 1 && enter u p t i m e && saw 1 "running for 0:0[0-9]:0*[1-9]" &&
        enter r u n spc o o p s && saw 1 "^oops crashed. It used memory" &&
        enter b u s y && saw 1 "^Working" && echo "screendump $log.1" && sleep 1 && echo "screendump $log.2" && saw 1 "^Done" &&
        enter w r i t e spc n o t e spc m i l k && saw 1 "^Saved in note.$" &&
        enter w r i t e spc n o t e spc e g g s && saw 2 "^Saved in note.$" &&
        enter w r i t e spc l i s t spc j a m && saw 1 "^Saved in list.$" &&
        enter c l e a r && enter r e b o o t && saw 1 "^Disk: 8 MB, 4 files.$" && saw 2 "^Type help" &&
        enter r e a d spc n o t e && saw 1 "^milk$" && saw 1 "^eggs$" &&
        enter d e l e t e spc n o t e && saw 1 "^Deleted.$" &&
        enter r u n spc s n a k e && saw 1 "^Game over" && echo "sendkey esc" &&
        enter d e s k t o p && sleep 1 && echo "screendump $log.3" && echo "mouse_button 1" && sleep 1 &&
        echo "screendump $log.4" && sleep 1 && echo "screendump $log.5" && echo "sendkey esc" &&
        enter u p t i m e && saw 2 "running for" &&
        enter c r a s h && saw 1 "It ran out of stack space" && saw 1 "stop and start" &&
        echo system_reset && saw 1 "^Disk: 8 MB, 3 files.$" && saw 3 "^Type help" &&
        enter s h u t d o w n && sleep 3
    echo quit 2> /dev/null
} | vm

# If the VM is still on a second after that last command, RYGAN adds a line.
if [ "$(tail -n 1 "$log")" != "> shutdown" ]; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi

# These two pictures were taken while a command kept the processor busy.
cmp -s "$log.1" "$log.2"
if [ $? != 1 ]; then  # 1 means that they aren't the same
    echo "FAILED. The counter stopped while RYGAN was busy."
    exit 1
fi

# The pointer has to move between the first two pictures of the desktop, and nothing else may change afterwards.
if cmp -s "$log.3" "$log.4" || ! cmp "$log.4" "$log.5"; then
    echo "FAILED. The desktop isn't right."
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
echo "RYGAN boots, tests its memory, obeys its commands, does several things at once, keeps its files, runs programs and has a desktop."
