#!/bin/sh
# Boots RYGAN and types commands the quick way: with Tab, old lines, shortcuts and Linux's names for them. Then it boots again
# an hour later, when summer time has begun.
. ./test-tools.sh

# The desktop passes Ctrl+C on, so letters that come right after it could be faster.
stop() {
    press ctrl-c && sleep 0.5
}

{
    saw 1 "^Clock: it shows UTC" && saw 1 "^Type help" && sleep 1 && press alt-1 && sleep 0.5 &&
        line "timezone central" && saw 1 "^It's 1:3[0-9] AM here now" &&
        letters "wr" && press tab && line "shopping milk" && saw 1 "^Saved in shopping" &&
        letters "wri" && press tab backspace backspace backspace backspace && line "eggs" && saw 2 "^Saved in shopping" &&
        letters "cat " && press tab ret && saw 1 "^milk$" && saw 1 "^eggs$" &&
        letters "re" && press tab && saw 1 "^read  rename  remove  restore  reboot" && stop &&
        line "calc 3 * (4 + 5.5)" && saw 1 "^28.5$" &&
        line "write job say hello there" && line "write job calc 6*7" && line "do job" && saw 1 "^hello there$" && saw 1 "^42$" &&
        line "mkdir box" && line "cp shopping box/list" && line "grep EGG" && saw 1 "^box/list: eggs$" && saw 1 "^shopping: eggs$" &&
        line "calendar july 2027" && saw 1 "^ *1  2  3$" &&
        line "wait 60" && sleep 1 && stop && line "echo awake" && saw 1 "^awake$" &&
        line "snake" && sleep 1 && press alt-1 && sleep 0.5 && line "ps" && saw 1 "^snake  *Alt+6" &&
        line "stop snake" && saw 1 "^Stopped" && line "running" && saw 1 "^No programs are running" &&
        press alt-3 && sleep 0.5 && letters "from the editor" && press ctrl-a ctrl-c alt-1 && sleep 0.5 &&
        letters "say " && press ctrl-v ret && saw 1 "^from the editor$" &&
        press ctrl-a ctrl-c alt-3 && sleep 0.5 && press ctrl-v && sleep 2 && press alt-1 && sleep 0.5 &&
        line "find here now" && saw 1 "^notes: .* AM here now" &&
        line "say last words" && saw 1 "^last words$" && line "uptime" && saw 1 "running for"
    echo quit 2> /dev/null
} | vm -rtc base=2027-03-14T07:30:00

cp "$log" "$log.1"
: > "$log"
{
    saw 1 "^Type help" && sleep 1 && press alt-1 && sleep 0.5 &&
        line "time" && saw 1 "^It's 3:3[0-9] AM on Sunday, March 14, 2027" && press up up up ret && saw 1 "^last words$" &&
        line "delete settings/history" && saw 1 "^Deleted" && line "history" && line "uptime" && saw 1 "running for"
    echo quit 2> /dev/null
} | vm -rtc base=2027-03-14T08:30:00

# At the end, the history is forgotten.
if ! grep -q "running for" "$log.1" || ! grep -q "running for" "$log" || grep -q "^say last words\|it shows UTC" "$log"; then
    echo "FAILED. The logs:"
    cat "$log.1" "$log"
    exit 1
fi
echo "RYGAN finishes what you type, remembers it, obeys the shortcuts and knows what time it is where you are."
