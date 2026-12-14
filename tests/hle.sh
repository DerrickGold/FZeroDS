#!/bin/sh
# Compare real generated callees with their guarded replacements on the host.
set -eu
if [ ! -f build/gen/dispatch_v2.c ]; then
    echo "Run make first to generate the game code." >&2
    exit 1
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/fz-hle.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' INT TERM HUP
if ! (cmake -S tests/hle -B "$tmp" && cmake --build "$tmp" --parallel "${JOBS:-4}") > "$tmp/log" 2>&1; then
    tail -n 24 "$tmp/log" >&2
    exit 1
fi
"$tmp/check_hle"
