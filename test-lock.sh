#!/bin/sh
# Boots RYGAN without a window and gives the disk a lock. Then it starts a few times, also after the power went off in the middle of
# that, and nobody can read the disk from the outside or without the password. With UEFI, there's another bootloader, so that gets
# the same tests in a second VM.
if [ ! "$bios" ]; then
    bios=1 sh "$0" "$@" & first=$!
    bios=0 sh "$0" && wait $first || exit 1
    echo "RYGAN locks the disk with a password, and nobody can read it without that."
    exit
fi
. ./test-tools.sh
[ $bios = 1 ] || uefi=1

readable() {
    grep -qa "my secret milk" "$log.disk"
}

truncate -s 128M "$log.disk"
{
    saw 1 "^RYGAN .* is on the disk now" && saw 1 "^Type help" && sleep 1 && app 1 && line "write shopping my secret milk" &&
        line "lock off" && saw 1 "^The disk isn't locked" && line "lock" && saw 1 "^New password: " && line "short" &&
        saw 1 "^That's too short" && line "lock" && saw 2 "^New password: " && line "my passwort" && saw 1 "^Once more: " &&
        line "my password" && saw 1 "^Those two weren't the same" && line "lock" && saw 3 "^New password: " &&
        letters "my passwort" && press backspace && line "d" && saw 2 "^Once more: " && line "my password" &&
        saw 1 "RYGAN is locking the disk: " && line "read shopping" && saw 1 "^my secret milk$"
    echo quit 2> /dev/null
} | vm
grep -q "^my secret milk$" "$log" || failed "The disk doesn't get a lock."

# The power went off, so it has to go on.
: > "$log"
{
    saw 1 "^Password: " && line "nonsense" && saw 1 "^That isn't the password" && line "my password" && saw 1 "^Type help" &&
        line "read shopping" && saw 1 "^my secret milk$" && line "write more my secret milk, too" &&
        for i in $(seq 60); do line "lock" && sleep 1 && grep -q "^The disk is locked" "$log" && break; done &&
        line "read more" && saw 1 "^my secret milk, too$" && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm
grep -q "^The disk is locked" "$log" && grep -q "^my secret milk, too$" "$log" || failed "The lock doesn't go on after the power went off."
! readable || failed "Someone can read the locked disk."
! grep -q "my password\|nonsense" "$log" || failed "The password is on the screen."

: > "$log"
{
    saw 1 "^Password: " && line "my password" && saw 1 "^Type help" && line "lock new" && saw 1 "^The password that you have now: " &&
        line "my passwort" && saw 1 "^That isn't the password" && line "lock new" && saw 2 "^The password that you have now: " &&
        line "my password" && saw 1 "^New password: " && line "another one" && saw 1 "^Once more: " && line "another one" &&
        saw 1 "^The disk has a new password now" && line "reboot" && saw 2 "^Password: " && line "my password" &&
        saw 2 "^That isn't the password" && line "another one" && saw 2 "^Type help" && line "read shopping" &&
        saw 1 "^my secret milk$" && line "lock off" && saw 3 "^The password that you have now: " && line "another one" &&
        saw 1 "RYGAN is taking the lock away" &&
        for i in $(seq 60); do line "lock" && sleep 1 && grep -q "RYGAN encrypts the disk" "$log" && break; done && press esc &&
        line "reboot" && saw 3 "^Type help" && sleep 1 && app 1 && line "read more" && saw 1 "^my secret milk, too$"
    echo quit 2> /dev/null
} | vm
grep -q "^my secret milk, too$" "$log" && readable || failed "The password doesn't change, or the lock doesn't go away."
[ ! "$1" ] || cp "$log" "$1"
