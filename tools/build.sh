#!/bin/sh
# The shared platform scripts use build/game and build/arm7-stock relative to cwd.
set -e
if [ ! . -ef "$(dirname "$0")/.." ]; then
    echo "Run this script from the FZeroDS project root." >&2
    exit 2
fi
mode=$1
case "$mode" in
    all|local|capture) check=0 ;;
    smoke|bench|bench-long|bench-drive) check=1 ;;
    *) exit 2 ;;
esac
if [ ! -f snesrecomp-nds/tools/env.sh ] || [ ! -f snesrecomp-go/go.mod ]; then
    echo "Run git submodule update --init --recursive first." >&2
    exit 1
fi
if [ ! -f "$ROM" ]; then
    echo "Missing $ROM. Supply a headerless US revision 0 dump with make ROM=/path/to/f-zero.sfc" >&2
    exit 1
fi
# Keep code generation and layout identical across replay, debug and release.
case "$GUEST_OPT" in O2|O3|'') ;; *) echo "GUEST_OPT must be O2, O3 or empty." >&2; exit 2 ;; esac
case "$DROP_UNREACHED:$FIT" in
    0:0|0:1|1:0|1:1) ;;
    *) echo "DROP_UNREACHED and FIT must each be 0 or 1." >&2; exit 2 ;;
esac
if [ -z "$GUEST_OPT" ] && [ "$DROP_UNREACHED" = 1 ]; then
    echo "Use DROP_UNREACHED=0 when disabling guest state promotion." >&2
    exit 2
fi
case "$JOBS" in ''|0*|*[!0-9]*) echo "JOBS must be a positive integer." >&2; exit 2 ;; esac
. tools/env.sh
output=build/release/FZeroDS.nds
if [ "$mode" = local ]; then
    output=build/debug/FZeroDS.nds
elif [ "$mode" = capture ]; then
    case "${SNESDS_M7_CAPTURE_AB:-0}" in
        0|1) ;;
        *) echo "SNESDS_M7_CAPTURE_AB must be 0 or 1." >&2; exit 2 ;;
    esac
    export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_M7_CAPTURE=1 -DSNESDS_M7_CAPTURE_X=1 -DSNESDS_M7_CAPTURE_AB=${SNESDS_M7_CAPTURE_AB:-0}"
    output=build/debug/FZeroDS-capture.nds
fi
for tool in go arm-none-eabi-gcc arm-none-eabi-g++ arm-none-eabi-nm "$BLOCKSDS/tools/ndstool/ndstool"; do
    command -v "$tool" >/dev/null || { echo "Missing $tool. See README.md." >&2; exit 1; }
done
if [ "$check" = 1 ]; then
    command -v "$MELONDS" >/dev/null || { echo "Set MELONDS to the patched interpreter runner." >&2; exit 1; }
    export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_REPLAY_CHECKPOINT=1"
fi

mkdir -p build/tools
tmp=$(mktemp -d "$PWD/build/tmp.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' INT TERM HUP
log="$PWD/build/build.log"
: > "$log"
stage() { printf '%s\n' "$*"; printf '\n%s\n' "$*" >> "$log"; }
run() {
    "$@" >> "$log" 2>&1 || {
        tail -n 16 "$log" >&2
        echo "Failed running $1. Details in $log" >&2
        exit 1
    }
}

stage "Checking ROM and building pinned Go tools"
run go build -o build/tools/prepare ./tools/prepare
run build/tools/prepare "$ROM" "$tmp"
run go -C snesrecomp-go build -o "$PWD/build/tools/v2regen" ./cmd/v2regen
run go -C snesrecomp-nds build -o "$SNESDS_TOOL" ./cmd/snesds
set --
if [ -n "$GUEST_OPT" ]; then set -- "-$GUEST_OPT"; fi
if [ "$DROP_UNREACHED" = 1 ]; then
    set -- "$@" -fdrop-unreached --host-source port
fi
unset SNESDS_FIT_REPORT
if [ "$FIT" = 1 ]; then
    mkdir -p build/fit
    export SNESDS_FIT_REPORT=build/fit/program.json
    set -- "$@" --program-report "$SNESDS_FIT_REPORT"
fi
stage "Generating compact 65816 code (guest ${GUEST_OPT:-legacy}, drop unreached $DROP_UNREACHED, fit $FIT)"
run sh tools/regen.sh "$tmp/gen" "$@"
# All translation units must come from the same pass, even after a bank split.
mv "$tmp/rom_hash.h" "$tmp/gen/"
if [ -d build/gen ] && diff -qr "$tmp/gen" build/gen >/dev/null; then
    stage "Generated code unchanged, reusing core objects"
else
    rm -rf build/gen
    rm -f "$SNESDS_CORE_LIB"
    mv "$tmp/gen" build/gen
fi
grep -E ' banks, .* variants,|unresolved indirect sites|STUB LINT' "$log" || true

stage "Compiling the retail ARM9 core and ARM7 audio"
run make -f tools/core.mk -j"$JOBS"
run sh "$SNESDS_ROOT/tools/build_arm7.sh"
if [ "$FIT" = 1 ]; then stage "Planning ARM9 instruction RAM with snesds fit"; fi
if ! sh "$SNESDS_ROOT/tools/build_arm9.sh" >> "$log" 2>&1; then
    if [ -f build/game/link.log ]; then tail -n 16 build/game/link.log >&2; fi
    tail -n 12 "$log" >&2
    exit 1
fi
run "$SNESDS_TOOL" check-separation "$SNESDS_ROOT" build/game/snesds \
    build/game/port:build/core/build/gen build/core/snesrecomp-go/runtime '[Ff]-?[Zz]ero'
arm-none-eabi-size build/game/game.elf build/arm7-stock/arm7.elf
if [ "$check" = 1 ]; then
    stage "Checking stock 4 MiB replays in melonDS interpreter mode ($mode)"
    go run ./tools/smoke "$tmp" "$MELONDS" "$ROM" "$mode"
    exit 0
fi

mkdir "$tmp/nitrofs"
# Keep a valid NitroFS even on the DLDI cartridge. The platform mounts it at boot.
echo 'FZeroDS' > "$tmp/nitrofs/port.txt"
if [ "$mode" = local ]; then
    stage "Packaging a private cartridge with the original ROM"
    cp "$ROM" "$tmp/nitrofs/rom.sfc"
else
    stage "Packaging for external f-zero.sfc on DLDI"
fi
run sh "$SNESDS_ROOT/tools/pack_cartridge.sh" "$tmp/game.nds" \
    build/game/game.elf build/arm7-stock/arm7.elf "$tmp/nitrofs"
mkdir -p "${output%/*}"
mv "$tmp/game.nds" "$output"
echo "Built $output"
