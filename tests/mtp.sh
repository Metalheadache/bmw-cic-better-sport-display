#!/bin/sh
# Standalone, with the target OS calls replaced by in-memory implementations.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
version=$(sed -n 's/^version=//p' probe/plugin.ini)
test -n "$version"
"${CC:-cc}" -std=c99 -O1 -g -Wall -Wextra -Werror \
    ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer} \
    -pthread -DHOST_THREADS -DPROBE_HOST "-DPROBE_VERSION=\"$version\"" -Iprobe -Itests/mtp \
    probe/qnx.c probe/session.c tests/mtp/mock.c -o "$tmp/mtp"
"$tmp/mtp"
# A successful guard terminates the whole process. Run each blocked OS
# operation in a fresh process and check its exit status from the outside.
for mode in 1 2 3 4 5 6; do
    status=0
    "$tmp/mtp" "$mode" || status=$?
    expected=124
    if [ "$mode" = 6 ]; then expected=0; fi
    if [ "$status" != "$expected" ]; then
        echo "Watchdog case $mode returned $status, expected $expected" >&2
        exit 1
    fi
done
echo "6 threaded watchdog tests passed with a virtual monotonic clock."
