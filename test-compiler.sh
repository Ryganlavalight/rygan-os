#!/bin/sh
# Boots RYGAN with a disk from before RYGAN 2.2, types a program in the editor, compiles it and runs it.
. ./test-tools.sh
mine=$(mktemp -d)
trap 'rm -rf "$mine" "$log" "$log".*' EXIT
mkdir "$mine/code"
echo "this is mine" > "$mine/hello"
head -c 700000 /dev/urandom > "$mine/big"
cp programs/guess.c "$mine/"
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

# The program is typed into a new file with the name hello.c, and at first without the ; in line 5. QEMU needs a few seconds
# for all these keys.
{
    saw 1 "^Disk: 16 MB, 6 files.$" && saw 1 "^Type help" && sleep 1 && app 2 && click 240 432 && sleep 0.2 && line "hello.c" && sleep 0.5 &&
        line "#include <stdio.h>" && line "int main(void) {" && line "char name[50];" && line 'printf("your name? ");' &&
        line 'scanf("%49s", name)' && line 'printf("hello %s!", name);' && line "}" && sleep 7 &&
        app 1 && line "compile hello.c" && saw 1 "^Copying the folder compiler/" && saw 1 "^hello.c:6: error: ';' expected" &&
        app 3 && press up up up end semicolon && sleep 1 && app 1 && line "compile hello.c" && saw 1 "^Compiled" &&
        line "run hello" && saw 1 "^your name? " && line "rygan" && saw 1 "hello rygan!$" && press esc && sleep 0.5 &&
        line "read hello" && saw 1 "^this is mine$" &&
        line "compile code/check.c code/more.c" && saw 2 "^Compiled" && line "run check result" &&
        saw 1 "^right, more and 1 9 1.41 4285714285$" && press esc && sleep 0.5 &&
        line "compile guess.c" && saw 3 "^Compiled" && line "run guess" && saw 1 "^I'm thinking" && press esc && sleep 0.5 &&
        line "delete compiler/include/stdio.h" && saw 1 "^Deleted.$" && line "compile hello.c" && saw 2 "^Copying the" && saw 4 "^Compiled" &&
        echo "eject -f ide1-cd0" && line "compile hello.c" && saw 5 "^Compiled" &&
        line "delete compiler/tcc" && saw 2 "^Deleted.$" && line "compile hello.c" && saw 1 "^RYGAN's CD isn't in the drive" &&
        echo "change ide1-cd0 rygan.iso" && line "compile hello.c" && saw 3 "^Copying the" && saw 6 "^Compiled" &&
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
echo "RYGAN compiles programs that you write on it, and gives old disks room for more files without losing any."
