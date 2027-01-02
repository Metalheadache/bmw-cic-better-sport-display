#!/bin/sh
# Use the release client path with a simulated CFW queue, clock and mailbox.
set -eu
cd "$(dirname "$0")/../.."
: "${SDK:?set SDK to the stock CFW SDK}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=gnu99 -O2 -Wall -Wextra -Werror -Wno-unused-function \
    ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer} \
    -DSPORT_LINK_TEST -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -iquote app \
    tests/companion/client.c app/live/*.c app/src/telemetry.c -lm -o "$tmp/client"
"$tmp/client"
