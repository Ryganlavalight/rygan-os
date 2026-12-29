#!/bin/sh
# Checks which cookies RYGAN keeps, and which website gets them. That decides who is logged in where.
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -o "$folder/test" test-cookies.c && "$folder/test" || exit 1
echo "RYGAN keeps the right cookies, and only the right websites get them."
