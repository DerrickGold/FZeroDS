#!/bin/sh
set -eu
tmp=$(mktemp -d "${TMPDIR:-/tmp}/fz-save.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -Iport port/save.c tests/save.c -o "$tmp/check"
(cd "$tmp" && ./check)
