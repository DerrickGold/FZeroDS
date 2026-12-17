#!/bin/sh
# Compare real generated callees with their guarded replacements on the host.
set -eu
if [ ! . -ef "$(dirname "$0")/.." ]; then
    echo "Run this script from the FZeroDS project root." >&2
    exit 2
fi
if [ ! -f build/gen/dispatch_v2.c ] || [ ! -x build/tools/v2regen ] || [ ! -x build/tools/prepare ]; then
    echo "Run make first to generate the game code." >&2
    exit 1
fi
mkdir -p build/.nds-tmp
tmp=$(mktemp -d "$PWD/build/.nds-tmp/fz-hle.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' INT TERM HUP
# This fixture invokes all CPU widths, even ones absent from the game's
# static trace. Compare the hooks to the ordinary, unpruned implementation
# including cached P and the precise last-block marker. Leave the cartridge
# and its own generated sources untouched.
if ! (build/tools/prepare "$ROM" "$tmp" &&
      sh tools/regen.sh "$tmp/gen" -fno-promote-state -fno-drop-unreached &&
      cmake -S tests/hle -B "$tmp" -DFZERO_GENERATED_DIR="$tmp/gen" &&
      cmake --build "$tmp" --parallel "${JOBS:-4}") > "$tmp/log" 2>&1; then
    tail -n 24 "$tmp/log" >&2
    exit 1
fi
"$tmp/check_hle"

# Also compile the cartridge sources themselves, with host-only counters.
if [ -f build/gen/promoted00_v2.c ]; then
    if ! (cmake -S tests/hle -B "$tmp/cartridge" -DFZERO_CHECK_PROMOTED=ON &&
          cmake --build "$tmp/cartridge" --parallel "${JOBS:-4}") > "$tmp/cartridge.log" 2>&1; then
        tail -n 24 "$tmp/cartridge.log" >&2
        exit 1
    fi
    "$tmp/cartridge/check_hle"
fi
