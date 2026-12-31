#!/bin/sh
# Use the stock host's serial worker, completion queue and shared mutex.
# The source fragments stay in a temporary file on the build machine.
set -eu
: "${SDK:?Set SDK to the extracted CFW SDK directory}"
host="${1:?Pass the stock CFW 0.12.5 source directory}/src/app/host.c"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '
/^#define JOBS /p
/^static struct { CfwJobFn work, done;/,/^int cfw_job_cancelled(/{
    /^int cfw_job_cancelled(/!p
}
/^static pthread_mutex_t app_lock /,/^void cfw_unlock(/p
/^static void finish_jobs(void)/,/^}/p
' "$host" > "$tmp/host_jobs.h"
cd "$(dirname "$0")/.."
clang ${TSAN:+-fsanitize=thread -g} -O2 -std=gnu11 -DLV_CONF_INCLUDE_SIMPLE \
    -I"$tmp" -I"$SDK/include" -Iapp/src tests/dispatch.c -pthread -o "$tmp/dispatch"
"$tmp/dispatch"
