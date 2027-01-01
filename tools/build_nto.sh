#!/bin/sh
# Native SH-4 binutils. A separate build tree avoids paths with spaces in GNU make.
set -eu
archive=${1:?Usage: build_nto.sh binutils-2.43.1.tar.xz /absolute/install/prefix}
prefix=${2:?Need a new absolute install directory}
case "$prefix" in *[!A-Za-z0-9/._-]*|/|'') echo "Choose a simple path without spaces" >&2; exit 1;; /*) ;; *) exit 1;; esac
test ! -e "$prefix" || { echo "$prefix already exists" >&2; exit 1; }
python3 - "$archive" <<'PY'
import hashlib, sys
with open(sys.argv[1], 'rb') as f:
    if hashlib.sha256(f.read()).hexdigest() != '13f74202a3c4c51118b797a39ea4200d3f6cfbe224da6d1d95bb938480132dfd':
        sys.exit('Expected the GNU binutils 2.43.1 .tar.xz release')
PY
tmp=$(mktemp -d /tmp/sport-nto.XXXXXXXX)
trap 'rm -rf "$tmp"' EXIT
tar -xf "$archive" -C "$tmp"
mkdir "$tmp/out"
cd "$tmp/out"
export LC_ALL=C
../binutils-2.43.1/configure --prefix="$prefix" --target=sh-unknown-nto \
    --disable-nls --disable-werror --disable-multilib --disable-gprofng \
    --disable-sim --disable-gdb --disable-shared --with-system-zlib \
    --without-zstd --disable-libctf --disable-gold --disable-gprof
make -j"${JOBS:-6}" MAKEINFO=true all-binutils all-gas all-ld
make MAKEINFO=true install-binutils install-gas install-ld
"$prefix/bin/sh-unknown-nto-ld" -V | grep -w shlelf_nto
