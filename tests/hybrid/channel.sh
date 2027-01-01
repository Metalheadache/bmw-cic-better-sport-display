#!/bin/sh
# Exercise the target branch. No network, USB or native channel access.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra -Werror \
    ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer} \
    tests/hybrid/channel.c -o "$tmp/channel"
"$tmp/channel"
if [ "$#" -ge 1 ]; then
    sim=tests/mtp/sim
    for file in string.h stdio.h assert.h; do : > "$tmp/$file"; done
    "${SH_CC:-sh4-linux-gnu-gcc}" -m4 -ml -Wa,--isa=sh4 -O2 -ffreestanding \
        -fno-pic -fno-pie -fno-builtin -fno-stack-protector -fno-unwind-tables \
        -nostdlib -nostdinc -static -no-pie -I"$tmp" -Dmain=run_tests \
        -Wl,-T,"$sim/bare.ld" -Wl,--build-id=none -include "$sim/support.h" \
        "$sim/start.S" tests/hybrid/channel.c -lgcc -o "$tmp/channel.elf"
    "$1" "$tmp/channel.elf"
    echo "Native channel tests passed in the SH-4 instruction simulator."
fi
if [ -n "${CFW:-}" ]; then
    PYTHONPATH=tools python3 - "$CFW" "$tmp" <<'PY'
import sys
from pathlib import Path
from build_hybrid import prepare
prepare(Path(sys.argv[1]).resolve(), Path(sys.argv[2]))
PY
    "${CC:-cc}" -std=gnu99 -O2 -Wall -Wextra -Werror -pthread \
        ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer} \
        -I"$tmp/include" -Ihybrid -iquote "$tmp" \
        tests/hybrid/channel_dispatch.c -o "$tmp/dispatcher"
    "$tmp/dispatcher"
fi
