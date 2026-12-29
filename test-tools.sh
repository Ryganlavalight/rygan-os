# What the tests have in common: a VM without a window, and ways to use its mouse and keyboard.
log=$(mktemp)
trap 'rm -f "$log" "$log".*' EXIT
truncate -s 8M "$log.disk"

# QEMU only moves the exact mouse for commands in JSON, so sed puts the simple ones into JSON as well.
vm() {
    sed -u -e '1i {"execute": "qmp_capabilities"}' \
        -e '/^{/!s/.*/{"execute": "human-monitor-command", "arguments": {"command-line": "&"}}/' |
        qemu-system-x86_64 -m 512 -cdrom "${iso:-rygan.iso}" -boot d -drive file="$log.disk",format=raw -display none "$@" \
            -serial file:"$log" -qmp stdio > /dev/null
}

# Waits up to 30 seconds until something is in the log this many times. A program may write behind the prompt, so that's
# left out.
saw() {
    for i in $(seq 150); do
        [ "$(sed 's/^> //' "$log" | grep -c "$2")" -ge "$1" ] && return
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
    click 60 788 && click 60 $((642 + 24 * $1))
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
            [[:upper:]]) press "shift-$(echo "$key" | tr A-Z a-z)" ;;
            *) press "$key" ;;
        esac
    done
}

# Types a line, and then Enter.
line() {
    letters "$1" && press ret
}
