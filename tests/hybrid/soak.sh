#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
: "${CFW:?Set CFW to the 0.12.7 checkout}"
: "${SDK:?Set SDK to the 0.12.0 kit}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
PYTHONPATH=tools python3 - "$CFW" "$tmp" <<'PY'
import sys
from pathlib import Path
from build_hybrid import prepare
prepare(Path(sys.argv[1]).resolve(), Path(sys.argv[2]))
PY
ccflags="-std=gnu99 -O2 ${SANITIZE:+-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all}"
"${CC:-cc}" $ccflags -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -iquote app \
  tests/hybrid/soak_provider.c app/live/*.c app/src/telemetry.c -lm -o "$tmp/provider"
"$tmp/provider"
if [ "$(uname -s)" = Darwin ]; then
    set -- '-Dpthread_condattr_setclock(a,b)=(-1)'
else
    set --
fi
"${CC:-cc}" $ccflags "$@" -I"$tmp/include" -I"$tmp/src" -iquote "$tmp" -Ihybrid -pthread \
  tests/hybrid/soak.c tests/hybrid/soak_dispatch.c -o "$tmp/worker"
"$tmp/worker"
