#!/bin/sh
# Turns the power off at every single sector that RYGAN writes while files change, go into the trash and come back. The names of
# disks from older versions can come behind it, and then it takes copies of those, too.
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
truncate -s 8M "$folder/new"
gcc -g -O2 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -o "$folder/test" test-safe.c && ASAN_OPTIONS=detect_leaks=0 "$folder/test" "$folder/new" "$@"
