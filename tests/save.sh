#!/bin/sh
set -eu
if [ ! . -ef "$(dirname "$0")/.." ]; then
    echo "Run this script from the FZeroDS project root." >&2
    exit 2
fi
mkdir -p build/.nds-tmp
tmp=$(mktemp -d "$PWD/build/.nds-tmp/fz-save.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -Iport port/save.c tests/save.c -o "$tmp/check"
(cd "$tmp" && ./check)
