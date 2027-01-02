#!/bin/sh
# Lets RYGAN build all of itself. What it builds has to work, and to build exactly the same RYGAN again. After that, RYGAN goes
# back to the one from the CD.
. ./test-tools.sh
truncate -s 256M "$log.disk"
version=$(sed -n 's/^#define VERSION "\(.*\)"$/\1/p' kernel/kernel.h)
{
    saw 1 "^Type help" && sleep 1 && app 1 && line "build all" && saw 1 "^Your RYGAN is ready" 300 && sleep 0.5 &&
        line "reboot" && bios "1  RYGAN $version (yours).*2  RYGAN $version .*3  A CD" && saw 2 "^Type help" && sleep 1 &&
        app 1 &&
        line "write hello.c #include <stdio.h>" && line "write hello.c int main(void) { puts(\"My compiler works.\"); }" &&
        line "compile hello.c" && saw 1 "^Compiled" && line "write hi.ry say 6 * 7" && line "run hi.ry" && saw 1 "^42$" &&
        leave && app 1 && line "browse http://10.0.2.2:1/" && saw 1 "^That didn't work" &&
        press alt-x && sleep 0.5 && app 1 && line "build all" && saw 1 "^It's exactly the same RYGAN" 300 &&
        line "build undo" && saw 1 "^Done" && line "reboot" && bios "1  RYGAN $version  *3  A CD" && saw 3 "^Type help" &&
        sleep 1 && app 1 && line "build undo" && saw 1 "^You haven't built" && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -boot order=cd
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "RYGAN can't build all of itself."
echo "RYGAN builds all of itself, and what it builds makes exactly the same RYGAN again."
