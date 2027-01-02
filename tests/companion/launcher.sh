#!/bin/sh
# Export CFW to the stock 0.12.7 source tree. Optionally pass sh-elf-run.
set -eu
cd "$(dirname "$0")/../.."
: "${CFW:?Set CFW to stock 0.12.7 source}"
version=$(sed -n 's/^version=//p' companion/plugin.ini)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
host() {
    "${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra -Werror -pthread \
        ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all} \
        "-DLINK_VERSION=\"$version\"" -I"$CFW/include" -I"$CFW/src" "$@"
}
host tests/companion/launcher_mock.c -o "$tmp/mock"
"$tmp/mock"
host tests/companion/launcher_process.c "$CFW/src/runtime/modules.c" \
    "$CFW/src/runtime/plugin_ini.c" -o "$tmp/process"
"$tmp/process"
echo "Sport Link lifecycle and stock CFW process tests passed"
if [ "$#" -ge 1 ]; then
    sim=tests/mtp/sim
    cc=${SH_CC:-sh4-linux-gnu-gcc}
    "$cc" -m4 -ml -Wa,--isa=sh4 -O2 -ffreestanding -std=gnu11 -Wall -Wextra -Werror \
        -fno-pic -fno-pie -fno-builtin -fno-stack-protector -fno-unwind-tables \
        -nostdlib -nostdinc -static -no-pie -Dmain=run_tests "-DLINK_VERSION=\"$version\"" \
        -I"$CFW/include" -isystem "$("$cc" -print-file-name=include)" \
        -Wl,-T,"$sim/bare.ld" -Wl,--build-id=none -include "$sim/support.h" \
        "$sim/start.S" tests/companion/launcher_mock.c -lgcc -o "$tmp/mock.elf"
    "$1" "$tmp/mock.elf"
    echo "Sport Link lifecycle tests passed on simulated SH-4"
fi
