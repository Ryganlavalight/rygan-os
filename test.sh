#!/bin/sh
# Boots RYGAN without a window, uses its mouse and keyboard and checks the answers in its log from the serial port. At the
# end, it boots our own bootloader.
. ./test-tools.sh

picture() {
    mouse 9 9 false && sleep 0.3 && echo "screendump $log.$1" && sleep 0.5
}

# The VM has 512 MB. The first mem has a typo in the middle, and the second one comes from the up arrow. The two files
# on the empty disk are the programs, and one that's removed doesn't come back. QEMU takes a moment to type, so there is a sleep before the click that goes from
# the editor back to the terminal. Without anyone at the keyboard, the snake runs into the wall after 5 seconds. At the end,
# the terminal's window is dragged away and back, and then closed.
{
    saw 1 "^Memory: 5[01][0-9] MB, [45][0-9][0-9] MB free. Self-test passed.$" && saw 1 "^Disk: 8 MB, 2 files.$" &&
        saw 1 "^Type help" && sleep 1 && picture 1 && app 1 && picture 2 &&
        enter h e l p && saw 1 "^shutdown  turns the VM off$" &&
        enter m x m left backspace e && saw 2 "MB free" &&
        enter up && saw 3 "MB free" &&
        enter spc shift-w h a t && saw 1 "doesn't know \"What\"" &&
        enter u p t i m e && saw 1 "running for 0:0[0-9]:0*[1-9]" &&
        enter r u n spc o o p s && saw 1 "^oops crashed. It used memory" && press esc && sleep 0.5 &&
        enter r e m o v e spc o o p s && saw 1 "^Removed.$" &&
        app 4 && app 1 && enter b u s y && saw 1 "^Working" && picture 3 && sleep 1 && picture 4 && saw 1 "^Done" &&
        enter w r i t e spc l i s t spc m i l k && saw 1 "^Saved in list.$" &&
        enter w r i t e spc l i s t spc e g g s && saw 2 "^Saved in list.$" &&
        app 3 && enter j a m && press u p t i m e && sleep 1 && app 1 &&
        enter r e b o o t && saw 1 "^Disk: 8 MB, 3 files.$" && saw 2 "^Type help" && sleep 1 && app 1 &&
        enter r e a d spc l i s t && saw 1 "^milk$" && saw 1 "^eggs$" &&
        enter r e a d spc n o t e s && saw 1 "^jam$" && saw 1 "^uptime$" &&
        enter d e l e t e spc l i s t && saw 1 "^Deleted.$" &&
        enter r u n spc s n a k e && saw 1 "^Game over" && press esc && sleep 1 &&
        picture 5 && drag 300 50 500 250 && picture 6 && drag 500 250 300 50 && picture 7 &&
        click 680 50 && picture 8 && app 1 &&
        enter h e l p && enter h e l p && enter m e m && sleep 0.5 && picture a && press pgup && picture b && press pgdn &&
        picture c && mouse 300 200 false && wheel up 4 && picture d && press x backspace && picture e &&
        for i in $(seq 32); do enter h e l p; done && saw 35 "^crash     " && sleep 0.5 && press $(yes pgup | head -n 30) && sleep 2 && picture f &&
        press pgup && picture g && press pgdn && picture h &&
        enter c r a s h && saw 1 "It ran out of stack space" && saw 1 "stop and start" &&
        echo system_reset && saw 2 "^Disk: 8 MB, 2 files.$" && saw 3 "^Type help" && sleep 1 && app 1 &&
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

# The terminal shows older text in b, d, f and g, and the newest in the others. f and g are both at the oldest text.
if same a b || ! same a c || same a d || ! same a e || same f a || ! same f g || same g h; then
    echo "FAILED. The terminal doesn't scroll right."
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

# Our own bootloader has to start RYGAN, too. It counts the memory first, and the BIOS keeps a bit of the 512 MB. The BIOS's
# text screen has a byte with the colour, 7, behind every character.
text_is_right() {
    tr -d '\007' < "$log.9" | grep -q "this line comes from there.* has 511 MB of memory.*press a key"
}

# Boots from this CD, or from another disk in QEMU's options. RYGAN's desktop has to look like in picture 1, with Limine.
own_bootloader() {
    rm "$log.disk"
    truncate -s 8M "$log.disk"
    : > "$log"
    : > "$log.9"
    {
        for i in $(seq 150); do
            text_is_right && break
            echo "pmemsave 0xb8000 4000 \\\"$log.9\\\"" && sleep 0.2
        done
        saw 1 "^Memory: 511 MB, [45][0-9][0-9] MB free. Self-test passed.$" && saw 1 "^Disk: 8 MB, 2 files.$" &&
            saw 1 "^Type help" && sleep 1 && picture 2 && app 1 &&
            enter r u n spc o o p s && saw 1 "^oops crashed. It used memory" && press esc && sleep 0.5 &&
            enter c r a s h && saw 1 "It ran out of stack space"
        echo quit
    } | iso=$1 vm $2
    if ! text_is_right || ! same 1 2 || ! grep -q "It ran out of stack space" "$log"; then
        echo "FAILED. Our own bootloader doesn't start RYGAN with $*. The log:"
        cat "$log"
        exit 1
    fi
}
own_bootloader bootloader.iso
# From a CD, the BIOS loads a bit more than the first 512 bytes. So the bootloader has to start from a hard disk, too.
own_bootloader rygan.iso "-drive file=build/bootloader/cd/floppy.img,format=raw,snapshot=on,if=none,id=boot
    -device ide-hd,drive=boot,bus=ide.0,unit=1,bootindex=1"
echo "Our own bootloader starts RYGAN, too, from a CD and from a hard disk."
