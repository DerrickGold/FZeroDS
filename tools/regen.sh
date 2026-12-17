#!/bin/sh
# Shared guest configuration for the cartridge and the host HLE reference.
set -eu
out=$1
shift
build/tools/v2regen regen --rom "$ROM" --cfg-dir recomp \
    --out-dir "$out" --funcs-out "$out/funcs.h" \
    --compact-code --experimental-direct-routes --experimental-semantic-ir=gathers \
    --allow-stubs --jobs "$JOBS" "$@"
