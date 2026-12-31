#!/bin/sh
# Compares where RYGAN's browser puts the parts of some pages with where Chromium puts them.
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
fonts=build/fonts/usr/share/fonts/truetype
printf '%s\n' test-pages.c browser/files.S $(ls browser/*.c | grep -v 'main.c\|engine.c') | xargs -P 4 -I {} sh -c 'gcc -O1 -Wall -Wextra -isystem build \
    -isystem build/webp/src -isystem build/brotli/c/include -isystem build/engine -isystem build/bearssl/inc -Wa,-Ibrowser -Wa,-I"$1"/liberation -Wa,-I"$1"/dejavu -c -o "$0/$(basename {}).o" {}' "$folder" "$fonts" &&
    gcc -no-pie -o "$folder/test" "$folder"/*.o build/webp/webp.a build/brotli/brotli.a build/engine/engine.a build/bearssl/bearssl.a -lm && "$folder/test" test-pages/*.html || exit 1
echo "RYGAN's browser puts everything where Chromium does."
