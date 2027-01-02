#!/bin/sh
# Boots RYGAN without a window, deletes and changes files, and gets them back, with commands and in the Files app. Then the page for
# your PC saves all of them in a ZIP file.
. ./test-tools.sh
web=$((20000 + $$ % 10000))

# Clicks on this column and row of the Files app, like in test-files.sh. The second row has the buttons Trash at column 1 and Older
# versions at 9. In the trash, the first row has Get it back at 1, Delete for good at 16, Empty the trash at 34 and Leave at 52.
filer() {
    click $((128 + 8 * $1)) $((416 + 16 * $2)) && sleep 0.4
}

backup() {
    code=$(sed -n 's/^It asks for this code: //p' "$log" | tail -n 1)
    curl -s -m 60 -X POST -H "code: $code" -H "do: backup" -o "$log.zip" "http://127.0.0.1:$web/pc" && python3 -I -c '
import sys, zipfile
zip = zipfile.ZipFile(sys.argv[1])
assert zip.testzip() is None
names = zip.namelist()
assert zip.read("shopping") == b"milk\n" and zip.read("web/index.html") == b"hello\n", names
assert "snake (program)" in names and not [name for name in names if "trash/" in name or "older/" in name or name.startswith("rygan/")], names
assert zip.getinfo("shopping").date_time[:2] == (2027, 3), zip.getinfo("shopping").date_time' "$log.zip"
}

{
    saw 1 "^Type help" && sleep 1 && app 1 && line "timezone central" && line "write shopping milk" && line "write web/index.html hello" &&
        line "trash" && saw 1 "^The trash is empty" && line "delete shopping" && saw 1 "^Deleted.$" && saw 1 "^To get it back" &&
        line "trash" && saw 1 "^ *1  Mar 14, 3:3[0-9] AM  *shopping$" && line "restore shopping" && saw 1 "^shopping is back" &&
        line "read shopping" && saw 1 "^milk$" &&
        app 2 && filer 1 7 && filer 55 1 && filer 1 19 && app 1 && line "read shopping" && saw 1 "^There is no file" &&
        app 2 && filer 1 2 && echo "screendump $log.trash" && filer 1 3 && filer 1 1 && app 1 && line "read shopping" && saw 2 "^milk$" &&
        line "edit shopping" && sleep 1 && press ctrl-a && letters "oops" && sleep 3 && app 1 && line "read shopping" && saw 1 "^oops$" &&
        line "older shopping" && saw 1 "^ *1  Mar 14, 3:3[0-9] AM  *5 bytes" && app 2 && filer 9 2 && echo "screendump $log.older" && filer 1 3 && filer 1 1 &&
        app 1 && line "read shopping" && saw 3 "^milk$" && line "older shopping 1" && saw 1 "^That version is back" &&
        line "read shopping" && saw 2 "^oops$" && line "older shopping 1" && line "read shopping" && saw 4 "^milk$" &&
        line "delete web/index.html" && line "trash empty" && saw 1 "^The trash is empty now" && line "trash" && saw 2 "^The trash is empty.$" &&
        line "write web/index.html hello" && line "pc" && saw 1 "^It asks for this code" && backup && line "say all done" && saw 1 "^all done$"
    echo quit 2> /dev/null
} | vm -rtc base=2027-03-14T08:30:00 -nic user,model=e1000,hostfwd=tcp:127.0.0.1:$web-:80

grep -q "^all done$" "$log" || failed "The trash or the backup doesn't work."
[ ! "$1" ] || cp "$log.trash" "$log.older" "$log" "$1"
echo "RYGAN gets deleted files and older versions back, and saves all files on a PC."
