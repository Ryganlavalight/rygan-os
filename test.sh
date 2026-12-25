#!/bin/sh
# Boots RYGAN without a window, types commands on its keyboard and checks the answers in its log from the serial port.
log=$(mktemp)
trap 'rm -f "$log" "$log.1" "$log.2"' EXIT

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

# The VM has 512 MB. The first mem has a typo in the middle, and the second one comes from the up arrow.
{
    saw 1 "^Memory: 5[01][0-9] MB, 5[01][0-9] MB free. Self-test passed.$" && saw 1 "^Type help" &&
        enter h e l p && saw 1 "^shutdown  turns the VM off$" &&
        enter m x m left backspace e && saw 1 "MB free.$" &&
        enter up && saw 2 "MB free.$" &&
        enter spc shift-w h a t && saw 1 "doesn't know \"What\"" &&
        sleep 1 && enter u p t i m e && saw 1 "running for 0:0[0-9]:0*[1-9]" &&
        enter b u s y && saw 1 "^Working" && echo "screendump $log.1" && sleep 1 && echo "screendump $log.2" && saw 1 "^Done" &&
        enter c l e a r && enter r e b o o t && saw 2 "^Type help" &&
        enter c r a s h && saw 1 "It ran out of stack space" && saw 1 "stop and start" &&
        echo system_reset && saw 3 "^Type help" &&
        enter s h u t d o w n && sleep 3
    echo quit 2> /dev/null
} | qemu-system-x86_64 -m 512 -cdrom rygan.iso -display none -serial file:"$log" -monitor stdio > /dev/null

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
echo "RYGAN boots, tests its memory, obeys its commands and does several things at once."
