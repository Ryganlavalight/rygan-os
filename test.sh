#!/bin/sh
# Boots RYGAN without a window, types on its keyboard, crashes it, and checks its log from the serial port.
log=$(mktemp)

# Waits up to 30 seconds for something in the log.
saw() {
    for i in $(seq 150); do
        grep -q "$1" "$log" && return 0
        sleep 0.2
    done
    return 1
}

{
    saw "Type something" &&
        echo "sendkey shift-h" && echo "sendkey i" && saw "Hi" &&
        sleep 2 && echo "sendkey esc" && saw "stop and start"
    echo quit
} | qemu-system-x86_64 -m 512 -cdrom rygan.iso -display none -serial file:"$log" -monitor stdio > /dev/null

# The VM gets 512 MB, the time proves that the clock ticks, and Esc fills up the stack.
for expected in "Hello from RYGAN" "Memory: 5[01][0-9] MB" "Self-test passed" "Hi" \
    "crashed after 0:00:0[1-9]" "It ran out of stack space"; do
    if ! grep -q "$expected" "$log"; then
        echo "FAILED: \"$expected\" is missing from the log:"
        cat "$log"
        exit 1
    fi
done
echo "RYGAN boots, tests its memory, types, keeps time and shows its crash screen."
