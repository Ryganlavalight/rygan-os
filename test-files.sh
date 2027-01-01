#!/bin/sh
# Boots RYGAN without a window and works with its files: with the mouse in the Files app and the editor, and with commands.
. ./test-tools.sh

# Clicks on this column and row of the Files app.
filer() {
    click $((128 + 8 * $1)) $((416 + 16 * $2)) && sleep 0.2
}

# 1 is the row with the buttons: New folder at column 1, New file 14, Rename 25, Copy 34, Cut 41, Paste 47 and Delete 55.
# 3 is the first row of the list, and 19 the one that takes an answer. A second click on something opens it. As soon as
# someone types a command, the list also has the folder with RYGAN's settings.
{
    saw 1 "^Type help" && sleep 1 && app 2 && filer 1 1 && press w e b && sleep 0.5 && filer 1 19 && filer 1 3 && filer 1 3 &&
        filer 14 1 && enter i n d e x dot h t m l && sleep 1 &&
        press a b c && sleep 0.3 && drag 752 80 782 80 && press ctrl-c end ctrl-v ctrl-v ctrl-z ctrl-z ret x y z &&
        press shift-left shift-left ctrl-x ctrl-v home q delete && sleep 2 &&
        app 1 && enter r e a d spc w e b slash i n d e x dot h t m l && saw 1 "^abcabcabc$" && saw 1 "^qyz$" &&
        enter w r i t e spc o n e spc f i r s t && saw 1 "^Saved in one" &&
        app 2 && sleep 0.3 && filer 1 3 && filer 1 3 && filer 1 5 && filer 34 1 && filer 1 4 && filer 1 4 && filer 47 1 &&
        filer 25 1 && enter s && sleep 0.5 && app 1 && enter r e a d spc w e b slash o n e s && saw 1 "^first$" &&
        enter c o p y spc w e b spc o l d && saw 1 "^Copied.$" &&
        enter r e n a m e spc o n e spc o l d slash t w o && saw 1 "^Renamed.$" &&
        enter r e a d spc o l d slash t w o && saw 2 "^first$" &&
        enter d e l e t e spc o l d && saw 1 "^That folder isn't empty" &&
        enter r e n a m e spc o l d spc o l d slash i n && saw 1 "^A folder can't go into itself" &&
        enter f o l d e r spc w e b && saw 1 "^There already is" &&
        enter f o l d e r spc o l d slash t w o slash x && saw 1 "^One of these folders is a file" &&
        enter c l e a r && press w r i t e spc p a s t e d spc && sleep 2 && drag 132 80 164 80 && press ctrl-c ctrl-v ret &&
        saw 1 "^Saved in pasted" && enter r e a d spc p a s t e d && saw 1 "^write$" &&
        enter r e n a m e spc p a s t e d spc shift-p a s t e d && saw 2 "^Renamed.$" &&
        app 2 && filer 1 3 && filer 1 3 && filer 1 3 && filer 55 1 && filer 1 19 && sleep 1 &&
        app 1 && enter r e b o o t && saw 2 "^Type help" && sleep 1 &&
        app 1 && enter r e a d spc w e b slash i n d e x dot h t m l && saw 2 "^abcabcabc$" &&
        enter f i l e s && saw 1 "folder  web/$" && saw 1 "bytes  Pasted$"
    echo quit 2> /dev/null
} | vm

# The reboot and the list are the last things that worked, and the folder that was deleted with everything in it is gone.
if ! grep -q "bytes  Pasted$" "$log" || grep -q "folder  old/$" "$log"; then
    echo "FAILED. The log:"
    cat "$log"
    exit 1
fi
echo "RYGAN has folders, and its Files app and its editor work with the mouse and with copy and paste."
