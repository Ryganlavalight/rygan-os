#!/bin/sh
# Lets RYGAN build its own kernel with another greeting. If there's a mistake in the code, the editor has to go there, and a
# file that's gone has to come back. The new RYGAN has to start, and to build itself again. With key 2, the one from the CD
# starts.
. ./test-tools.sh
truncate -s 128M "$log.disk"
version=$(sed -n 's/^#define VERSION "\(.*\)"$/\1/p' kernel/kernel.h)
header=code/$version/kernel/program.h
{
    saw 1 "^Type help" && sleep 1 && app 1 && line "build" && saw 1 "^RYGAN's code is in the folder" && sleep 1 &&
        click 897 175 && letters "my own " && press f5 && saw 1 "^Your RYGAN is ready" && sleep 0.5 &&
        line "write $header this is wrong" && line "build" && saw 1 "kernel/program.h:[0-9]*: error: " && sleep 1 &&
        press shift-home delete f5 && saw 2 "^Your RYGAN is ready" && sleep 0.5 && line "delete $header" && line "build" &&
        saw 2 "^RYGAN's code is in the folder" && sleep 1 && press f5 && saw 3 "^Your RYGAN is ready" && sleep 0.5 &&
        line "reboot" && bios "1  RYGAN $version (yours).*2  RYGAN $version .*3  A CD" &&
        saw 1 "^my own Hello from RYGAN $version" && saw 2 "^Type help" && sleep 1 && app 1 &&
        line "write hello.c int main(void) { return 0; }" && line "compile hello.c" && saw 1 "^Compiled" &&
        line "browse http://10.0.2.2:1/" && saw 1 "^That didn't work" && press alt-x && sleep 0.5 && app 1 &&
        line "build" && saw 4 "^Your RYGAN is ready" && line "reboot" && bios "1  RYGAN $version (yours)" && press 2 &&
        saw 2 "^Hello from RYGAN $version" && saw 3 "^Type help" && sleep 1 && app 1 && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -boot order=cd
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "RYGAN can't build itself."

# When a newer version comes from a CD, your own one becomes number 2. It can still build itself, and then the newer one stays.
make_old
{
    saw 1 "^RYGAN restarts now" && bios "1  RYGAN $new .*2  RYGAN $old (yours)" && press 2 &&
        saw 2 "^my own Hello from RYGAN $old" && saw 1 "^Type help" && sleep 1 && app 1 && line "build" &&
        saw 1 "^Your RYGAN is ready" && line "reboot" && bios "1  RYGAN $old (yours).*2  RYGAN $new " && press 2 &&
        saw 1 "^Hello from RYGAN $new" && saw 2 "^Type help" && sleep 1 && app 1 && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -boot order=cd
[ "$(tail -n 1 "$log" | sed 's/^> //')" = "shutdown" ] || failed "RYGAN's own build doesn't get along with a newer version."
echo "RYGAN builds itself, starts its own build and keeps the one from the CD."
