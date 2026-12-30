#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${SDK:?Set SDK to the extracted CFW SDK directory}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for unit in app/src/damage.c app/src/render.c app/vendor/plutovg-*.c; do
    clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -Os -std=gnu99 -ffreestanding -nostdinc \
        -isystem "$SDK/include-app/libc" -isystem "$(clang -print-resource-dir)/include" \
        -Iapp -Iapp/src -I"$SDK/include" -DLV_CONF_INCLUDE_SIMPLE \
        -Dmalloc=monitor_malloc -Dcalloc=monitor_calloc -Drealloc=monitor_realloc -Dfree=monitor_free \
        -c "$unit" -o "$tmp/$(basename "$unit").o"
done
clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -O2 -std=gnu99 -Iapp/src \
    tests/load.c tests/files.c "$tmp"/*.o -lm -o "$tmp/probe"
"$tmp/probe"
