# All recipes, including clean, are relative to this game's checkout.
ifneq ($(realpath $(lastword $(MAKEFILE_LIST))),$(realpath Makefile))
$(error Run make from the FZeroDS project root)
endif
linked_dir := $(shell for d in build build/.nds-tmp build/debug build/release build/core build/fit build/gen build/tools build/game build/arm7-stock build/go-cache; do if test -L "$$d"; then echo "$$d"; break; fi; done)
ifneq ($(linked_dir),)
$(error Refusing to write through the build directory symlink $(linked_dir))
endif

override TMPDIR := $(realpath .)/build/.nds-tmp
override GOTMPDIR := $(TMPDIR)
override GOCACHE := $(realpath .)/build/go-cache
export TMPDIR GOTMPDIR GOCACHE

# The default player and release always use an external ROM.
ROM ?= f-zero.sfc
JOBS ?= 8
GUEST_OPT ?= O2
DROP_UNREACHED ?= $(if $(GUEST_OPT),1,0)
FIT ?= $(if $(GUEST_OPT),1,0)
MELONDS ?= $(or $(wildcard ../melonDS-bigram/build-core/melonds-stock),melonds-stock)
export ROM JOBS MELONDS GUEST_OPT DROP_UNREACHED FIT

.PHONY: all local debug release rebuild run help capture smoke bench bench-long bench-drive test test-hle clean
# The driver starts its own parallel make with JOBS, outside the parent jobserver.
.NOTPARALLEL:
all: release
local: debug
rebuild: clean release

.PHONY: prepare-build
debug release capture smoke bench bench-long bench-drive test test-hle: | prepare-build
prepare-build:
	@mkdir -p "$(TMPDIR)"

debug:
	@MAKEFLAGS= MFLAGS= sh tools/build.sh local

release: test
	@MAKEFLAGS= MFLAGS= sh tools/build.sh all
	@GOWORK=off go run ./tools/release "$(ROM)"

capture smoke bench bench-long bench-drive:
	@MAKEFLAGS= MFLAGS= sh tools/build.sh $@

run: debug
	@runner="$(MELONDS)"; case "$$runner" in /*) ;; */*) runner="$$PWD/$$runner" ;; esac; \
		cd build/debug && exec "$$runner" FZeroDS.nds --ram 0 --no-jit --arm9-cache timed

test:
	@GOWORK=off go test ./tools/...
	@sh tests/save.sh

test-hle:
	@sh tests/hle.sh

clean:
	@rm -rf build/.nds-tmp build/go-cache
	@rm -rf build/core build/fit build/gen build/tools build/game build/arm7-stock
	@rm -f build/debug/FZeroDS.nds build/release/FZeroDS.nds build/build.log \
		build/debug/FZeroDS-capture.nds \
		build/release/FZeroDS.nds.sha256 build/release/FZeroDS-v0.1.0.zip

help:
	@echo 'make [release]  Test and package the external f-zero.sfc player (build/release)'
	@echo 'make debug      Private cartridge with the ROM embedded (build/debug)'
	@echo 'make run        Build debug and launch the timed melonDS interpreter'
	@echo 'make clean      Clear Make outputs. Use make rebuild for a clean release.'
	@echo 'Options: JOBS=8 ROM=/path/to/f-zero.sfc MELONDS=/path/to/melonds-stock'
	@echo 'Compiler and placement defaults: GUEST_OPT=O2 DROP_UNREACHED=1 FIT=1'
	@echo 'Set GUEST_OPT=O3 for more passes or GUEST_OPT= for legacy guest flags and no fit.'
	@echo 'Other targets: capture smoke bench bench-long bench-drive test test-hle'
