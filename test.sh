#!/bin/sh
# Boots RYGAN without a window, types commands on its keyboard and checks the answers in its log from the serial port.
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

# Presses these keys, and then Enter.
enter() {
    for key in "$@" ret; do
        echo "sendkey $key 20"
    done
}

# Moves the mouse to this place on the 1280x800 screen, with its button up (false) or down (true).
mouse() {
    echo "{\"execute\": \"input-send-event\", \"arguments\": {\"events\": [" \
        "{\"type\": \"abs\", \"data\": {\"axis\": \"x\", \"value\": $(($1 * 32768 / 1280 + 1))}}," \
        "{\"type\": \"abs\", \"data\": {\"axis\": \"y\", \"value\": $(($2 * 32768 / 800 + 1))}}," \
        "{\"type\": \"btn\", \"data\": {\"button\": \"left\", \"down\": $3}}]}}"
}

# Drags from one place to another (or just clicks, if they're the same). Then the mouse goes to a corner, for a picture.
drag() {
    mouse $1 $2 false && mouse $1 $2 true && mouse $3 $4 true && mouse $3 $4 false && mouse 9 9 false
    sleep 0.5 && echo "screendump $log.$5" && sleep 0.5
}

# The VM has 512 MB. The first mem has a typo in the middle, and the second one comes from the up arrow. The two files
# on the empty disk are the programs. Without anyone at the keyboard, the snake runs into the wall after 5 seconds.
# On the desktop, window 2 is in front of window 1. This brings 1 to the front, then 2 again. It drags 2 away and back,
# opens window 3 and closes it.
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
        enter d e s k t o p && sleep 1 && drag 900 600 900 600 3 && drag 300 250 300 250 4 && drag 900 600 900 600 5 &&
        drag 600 330 700 430 6 && drag 700 430 600 330 7 && drag 200 700 200 700 8 && drag 450 496 450 496 9 &&
        echo "sendkey esc" &&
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

# Each of these steps on the desktop has to change the picture, and the next one has to change it back.
for step in 4 6 8; do
    if cmp -s "$log.3" "$log.$step" || ! cmp "$log.3" "$log.$((step + 1))"; then
        echo "FAILED. The desktop isn't right, in picture $step or $((step + 1))."
        exit 1
    fi
done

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
echo "RYGAN boots, tests its memory, obeys its commands, does several things at once, keeps its files, runs programs and has windows."
