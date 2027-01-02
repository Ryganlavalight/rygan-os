# What the tests have in common: a VM without a window, and ways to use its mouse and keyboard.
log=$(mktemp)
trap 'rm -f "$log" "$log".*' EXIT
truncate -s 8M "$log.disk"

# QEMU only moves the exact mouse for commands in JSON, so sed puts the simple ones into JSON as well. With uefi=1, the VM has UEFI
# in place of a BIOS.
vm() {
    sed -u -e '1i {"execute": "qmp_capabilities"}' \
        -e '/^{/!s/.*/{"execute": "human-monitor-command", "arguments": {"command-line": "&"}}/' |
        qemu-system-x86_64 -m 512 -cdrom "${iso:-rygan.iso}" -boot d -drive file="$log.disk",format=raw -display none \
            ${uefi:+-bios /usr/share/ovmf/OVMF.fd} "$@" \
            -serial file:"$log" -qmp stdio > /dev/null
}

# Waits until something is in the log this many times, up to a minute or as long as the third word says. A program may write
# behind the prompt or between its > and the space, so both are left out.
saw() {
    for i in $(seq $((5 * ${3:-60}))); do
        [ "$(sed 's/^> *//; s/^ \([^ ]\)/\1/' "$log" | grep -c "$2")" -ge "$1" ] && return
        sleep 0.2
    done
    echo "FAILED: the log doesn't have \"$2\" $1 times" >&2
    return 1
}

# Waits until this is on the BIOS's text screen. There, a byte with the color, 7, is behind every character.
bios() {
    for i in $(seq 150); do
        echo "pmemsave 0xb8000 4000 \\\"$log.bios\\\"" && sleep 0.2
        tr -d '\007' < "$log.bios" | grep -q "$1" && return
    done
    echo "FAILED: the BIOS's screen doesn't have \"$1\"" >&2
    return 1
}

failed() {
    echo "FAILED. $1 The log:"
    cat "$log"
    exit 1
}

new=$(sed -n 's/^#define VERSION "\(.*\)"$/\1/p' kernel/kernel.h)

# Copies a disk or a CD. The version on it gets another number, which has to be as long as its own. A disk also forgets which CD
# that version came from.
renumber() {  # from, to, the number
    python3 -c '
import sys
data, (new, other) = open(sys.argv[1], "rb").read(), (text.encode() for text in sys.argv[3:])
data = data[:336] + data[336:384].replace(new, other) + data[384:504] + bytes(4) + data[508:]
for text in b"rygan/", b"RYGAN ", b"code/":
    data = data.replace(text + new, text + other)
open(sys.argv[2], "wb").write(data)' "$1" "$2" "$new" "$3"
}

# Turns the version on the disk into an older one from another CD: it gets zeros in its number.
make_old() {
    old=$(echo "$new" | tr 0-9 0)
    renumber "$log.disk" "$log.disk" "$old"
    : > "$log"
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

# Closes a program's window with Esc. If the program has just ended, that only works a moment later.
leave() {
    sleep 0.3 && press esc && sleep 0.5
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

# Turns the mouse wheel this many steps, up or down.
wheel() {
    for i in $(seq $2); do
        for down in true false; do
            echo "{\"execute\": \"input-send-event\", \"arguments\": {\"events\": [" \
                "{\"type\": \"btn\", \"data\": {\"button\": \"wheel-$1\", \"down\": $down}}]}}"
        done
    done
    sleep 0.3
}

click() {
    drag $1 $2 $1 $2
}

# Clicks on the app in this line of the menu.
app() {
    click 60 788 && click 60 $((594 + 24 * $1))
}

# Double-clicks on this icon of the desktop. 1 to 7 are the apps, and the programs come after them.
icon() {
    click 48 $((84 * $1 - 54)) && click 48 $((84 * $1 - 54))
}

# Types these letters.
letters() {
    echo "$1" | sed 's/./&\n/g' | while IFS= read -r key; do
        case $key in
            "") ;;
            " ") press spc ;;
            /) press slash ;;
            .) press dot ;;
            :) press shift-semicolon ;;
            -) press minus ;;
            +) press shift-equal ;;
            "*") press shift-8 ;;
            "(") press shift-9 ;;
            ")") press shift-0 ;;
            "<") press shift-comma ;;
            ">") press shift-dot ;;
            "{") press shift-bracket_left ;;
            "}") press shift-bracket_right ;;
            "[") press bracket_left ;;
            "]") press bracket_right ;;
            "#") press shift-3 ;;
            "%") press shift-5 ;;
            "!") press shift-1 ;;
            "?") press shift-slash ;;
            "=") press equal ;;
            ",") press comma ;;
            ";") press semicolon ;;
            '"') press shift-apostrophe ;;
            "'") press apostrophe ;;
            "|") press shift-backslash ;;
            "\\") press backslash ;;
            "&") press shift-7 ;;
            "$") press shift-4 ;;
            "_") press shift-minus ;;
            "@") press shift-2 ;;
            "~") press shift-grave_accent ;;
            [[:upper:]]) press "shift-$(echo "$key" | tr A-Z a-z)" ;;
            *) press "$key" ;;
        esac
    done
}

# Types a line, and then Enter.
line() {
    letters "$1" && press ret
}
