#!/bin/sh
# Boots RYGAN with a disk from before RYGAN 2.2, types a program in the editor, and compiles it and runs it from there. Then
# it uses an app with buttons.
. ./test-tools.sh
mine=$(mktemp -d)
trap 'rm -rf "$mine" "$log" "$log".*' EXIT
mkdir "$mine/code"
echo "this is mine" > "$mine/hello"
head -c 700000 /dev/urandom > "$mine/big"
cp programs/guess.c compiler/calculator.c "$mine/"
cat > "$mine/code/part.h" <<'END'
#define TIMES 3ll
const char *more(void);
END
cat > "$mine/code/more.c" <<'END'
#include "part.h"
const char *more(void) {
    return "more";
}
END
cat > "$mine/code/check.c" <<'END'
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "part.h"

static int compare(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

int main(int count, char **words) {
    int numbers[] = { 5, 3, 9, 1 };
    char text[100] = "";
    qsort(numbers, 4, sizeof *numbers, compare);
    FILE *file = fopen(words[1], "w");
    fprintf(file, "%d %d %.2f %lld\n", numbers[0], numbers[3], sqrt(2), TIMES * 10000000000 / 7);
    fclose(file);
    file = fopen(words[1], "r");
    fgets(text, sizeof text, file);
    printf("%s, %s and %s", time(NULL) > 1700000000 && !fopen("hello", "r") ? "right" : "WRONG", more(), text);
}
END

# Writes the disk as RYGAN did it back then, and compares it with these files again at the end.
python3 -c '
import os, struct, sys
folder, disk = sys.argv[1:]
label = b"This disk belongs to the operating system RYGAN and has files on it, version 1.\n"
entries, data = b"", b""
for path, _, names in os.walk(folder):
    for name in names:
        file = os.path.join(path, name)
        content = open(file, "rb").read()
        entries += struct.pack("<48sQQ", os.path.relpath(file, folder).encode(), len(content), 33 + len(data) // 512)
        data += content + bytes(-len(content) % 512)
open(disk, "wb").write(label.ljust(512, b"\0") + entries.ljust(32 * 512, b"\0") + data.ljust(16 << 20, b"\0"))' "$mine" "$log.disk"

# Clicks on this button of the calculator. The first ones are at 0, 0.
calculator() {
    click $((136 + 64 * $1)) $((200 + 64 * $2))
}

picture() {
    mouse 9 9 false && sleep 0.3 && echo "screendump $log.$1" && sleep 0.5
}

# The program is typed into a new file with the name hello.c, and at first without the ; in line 5. The editor has to go to
# where that belongs, and later to a mistake in a file that isn't open. QEMU needs a few seconds for all these keys. In between,
# the calculator gets 7 * 6 with the mouse, is cleared, gets 42 from the keyboard, and opens again from the Apps menu.
{
    saw 1 "^Disk: 16 MB, 7 files.$" && saw 1 "^Type help" && sleep 1 &&
        app 2 && click 240 432 && sleep 0.2 && line "hello.c" && sleep 0.5 &&
        line "#include <stdio.h>" && line "int main(void) {" && line "char name[50];" && line 'printf("your name? ");' &&
        line 'scanf("%49s", name) // 49 letters' && line 'printf("hello %s!", name);' && line "}" && sleep 7 &&
        press f5 && saw 1 "^Copying the folder compiler/" && saw 1 "^hello.c:5: error: ';' expected" && sleep 0.5 &&
        echo "screendump $log.colors" && sleep 0.5 && press semicolon f5 && saw 1 "^your name? " && line "rygan" &&
        saw 1 "hello rygan!$" && press esc && sleep 0.5 && app 1 &&
        line "run calculator.c" && saw 1 "^Calculator$" && sleep 0.5 &&
        calculator 0 1 && calculator 3 2 && calculator 2 2 && calculator 2 4 && picture 1 &&
        calculator 0 0 && picture 2 && letters 42 && picture 3 && click 348 92 && picture 4 &&
        app -1 && saw 2 "^Calculator$" && sleep 0.5 && press esc && sleep 0.5 &&
        app 1 && line "read hello" && saw 1 "^this is mine$" &&
        line "write broken.c int main(void) { return 3" && line "write broken.c }" && line "run broken.c" &&
        saw 1 "^broken.c:1: error" && sleep 0.5 && press semicolon f5 && saw 2 "^This program has ended" &&
        sleep 0.3 && press esc && sleep 0.5 && app 1 && line "run code/check.c" && saw 1 "unresolved reference to 'more'" &&
        line "compile code/check.c code/more.c" && saw 1 "^Compiled" && line "run check result" &&
        saw 1 "^right, more and 1 9 1.41 4285714285$" && sleep 0.3 && press esc && sleep 0.5 &&
        line "compile guess.c" && saw 2 "^Compiled" &&
        line "run guess" && saw 1 "^I'm thinking" && sleep 0.3 && press esc && sleep 0.5 &&
        line "write compiler/include/stdio.h nonsense" && line "compile hello.c" && saw 2 "^Copying the" && saw 3 "^Compiled" &&
        echo "eject -f ide1-cd0" && line "compile hello.c" && saw 4 "^Compiled" &&
        line "delete compiler/tcc" && saw 1 "^Deleted.$" && line "compile hello.c" && saw 1 "^RYGAN's CD isn't in the drive" &&
        echo "change ide1-cd0 rygan.iso" && line "compile hello.c" && saw 3 "^Copying the" && saw 5 "^Compiled" &&
        line "reboot" && saw 1 "^Disk: 16 MB, [2-9][0-9]* files.$" && saw 2 "^Type help" && sleep 1 &&
        app 1 && line "read result" && saw 1 "^1 9 1.41 4285714285$" && line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm

if ! python3 -c '
import os, struct, sys
folder, disk = sys.argv[1:]
data = open(disk, "rb").read()
start, = struct.unpack("<Q", data[496:504])
files = {}
for i in range(4096):
    name, size, at, changed = struct.unpack("<104sQQQ", data[start * 512 + i * 128:start * 512 + i * 128 + 128])
    files[name.rstrip(b"\0").decode()] = data[at * 512:at * 512 + size]
for path, _, names in os.walk(folder):
    for name in names:
        file = os.path.join(path, name)
        if files.get(os.path.relpath(file, folder)) != open(file, "rb").read():
            sys.exit(f"FAILED: {file} is not on the disk any more as it was")' "$mine" "$log.disk" ||
    [ "$(tail -n 1 "$log")" != "> shutdown" ] || grep -q "WRONG" "$log"; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi
# Words of the language, functions, texts and numbers, the line with the mistake, and what's wrong there
[ "$(cksum < "$log.1")" = "$(cksum < "$log.3")" ] && [ "$(cksum < "$log.1")" != "$(cksum < "$log.2")" ] &&
    ! cmp -s "$log.3" "$log.4" || { echo "FAILED: 7 * 6 isn't 42 in the calculator"; exit 1; }
for color in '\x55\x88\xff' '\x44\xcc\xcc' '\x44\xcc\x44' '\xcc\xcc\x44' '\x55\x11\x11' '\xff\x55\x55'; do
    LC_ALL=C grep -aqP "$color" "$log.colors" || { echo "FAILED: the color $color isn't in the editor"; exit 1; }
done
echo "RYGAN compiles programs that you write on it, and gives old disks room for more files without losing any."
