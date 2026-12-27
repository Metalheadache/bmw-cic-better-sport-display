#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${SDK:?Set SDK to the extracted CFW SDK directory}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=gnu99 ${SANITIZE:+-fsanitize=address,undefined -fno-omit-frame-pointer} -O2 -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -iquote app \
    tests/decoder.c app/live/*.c app/src/telemetry.c -lm -o "$tmp/decoder"
"$tmp/decoder"
