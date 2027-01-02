#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
: "${SDK:?set SDK to the stock CFW 0.12.7 kit}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
set -- "${1:-}" tests/companion/transport.c companion/transport.c app/live/profile.c
runner=$1
shift
"${CC:-cc}" -std=gnu99 -O2 -Wall -Wextra -Werror \
    ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer} \
    -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" "$@" app/live/definitions.c -lm -o "$tmp/transport"
"$tmp/transport"
echo 'Mocked companion QNX channel and transport passed.'
if [ -n "$runner" ]; then
    sim=tests/mtp/sim
    cross=${SH_CC:-sh4-linux-gnu-gcc}
    "$cross" -m4 -ml -Wa,--isa=sh4 -O2 -ffreestanding -fno-pic -fno-pie \
        -fno-builtin -fno-stack-protector -fno-unwind-tables -ffunction-sections \
        -fdata-sections -nostdlib -nostdinc -static -no-pie -DMTP_SIM \
        -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -isystem "$SDK/include-app/libc" \
        -isystem "$("$cross" -print-file-name=include)" -Wl,-T,"$sim/bare.ld" \
        -Wl,--build-id=none,--gc-sections "$sim/start.S" -x c "$sim/support.h" "$@" \
        -lgcc -o "$tmp/transport.elf"
    "$runner" "$tmp/transport.elf"
    echo 'Mocked companion transport passed in SH-4 instruction simulation.'
fi
