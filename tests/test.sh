#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${SDK:?Set SDK to the extracted CFW SDK directory}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
check() {
    name=$1
    shift
    "${CC:-cc}" -std=gnu99 ${SANITIZE:+-fsanitize=address,undefined -fno-omit-frame-pointer} -O2 -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -iquote app \
        "tests/$name.c" "$@" -lm -o "$tmp/$name"
    "$tmp/$name"
}
check identity
check profile_import app/live/profile.c app/live/definitions.c
check bosch app/live/bosch.c
check decoder app/live/*.c app/src/telemetry.c
check turbo app/live/*.c app/src/telemetry.c
check recovery app/live/*.c app/src/telemetry.c
check coverage app/live/*.c app/src/telemetry.c
check road app/live/*.c app/src/telemetry.c
check status app/live/*.c app/src/telemetry.c
