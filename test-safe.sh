#!/bin/sh
# Turns the power off at every single sector that RYGAN writes while files change, go into the trash and come back, and while the disk
# gets a lock or loses it. The names of disks from older versions can come behind it, and then it takes copies of those, too.
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
truncate -s 3M "$folder/new"
sources=$(for name in symcipher/aes_common symcipher/aes_ct64 symcipher/aes_ct64_enc symcipher/aes_ct64_dec hash/sha2small mac/hmac \
    codec/dec32be codec/enc32be codec/dec32le codec/enc32le; do echo build/bearssl/src/$name.c; done)
gcc -g -O2 -Wall -Wextra -Wno-unused-function -D_GNU_SOURCE -fsanitize=undefined -fno-sanitize-recover -Ibuild/bearssl/inc -Ibuild/bearssl/src \
    -o "$folder/test" test-safe.c $sources && "$folder/test" "$folder/new" "$@"
