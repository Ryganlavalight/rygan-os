#!/bin/sh
# Compares where RYGAN's browser puts the parts of some pages with where Chromium puts them, and what the scripts of others say with
# what they say in Chromium, except where RYGAN's browser is meant to be different.
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
fonts=build/fonts/usr/share/fonts/truetype
printf '%s\n' test-pages.c browser/files.S $(ls browser/*.c | grep -v 'main.c\|engine.c') | xargs -P 4 -I {} sh -c 'gcc -O1 -Wall -Wextra -isystem build \
    -isystem build/webp/src -isystem build/brotli/c/include -isystem build/engine -isystem build/bearssl/inc -Wa,-Ibrowser -Wa,-I"$1"/liberation -Wa,-I"$1"/dejavu -Wa,-Ibuild/fonts/twemoji -c -o "$0/$(basename {}).o" {}' "$folder" "$fonts" &&
    gcc -no-pie -Wl,--wrap=page_settle -o "$folder/test" "$folder"/*.o build/webp/webp.a build/brotli/brotli.a build/engine/engine.a build/bearssl/bearssl.a -lm &&
    "$folder/test" test-pages/*.html || exit 1
echo "RYGAN's browser puts everything where Chromium does."
for page in test-scripts/*.html; do basename "$page" .html; done | CONSOLE=1 xargs -P 8 -I {} sh -c '"$0/test" "test-scripts/$1.html" 2>&1 | grep -v "^    at " > "$0/$1.said"
    diff "test-scripts/$1.txt" "$0/$1.said" > "$0/$1.unlike" || { echo "FAILED: test-scripts/$1.html says something else:"; head "$0/$1.unlike"; exit 1; }' "$folder" {} || exit 1
echo "Scripts say what they should."
