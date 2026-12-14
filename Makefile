# Run from the checkout root. The public build always uses an external ROM.
ROM ?= f-zero.sfc
JOBS ?= 8
MELONDS ?= melonds-stock
export ROM JOBS MELONDS

.PHONY: all local capture smoke bench bench-long bench-drive test test-hle release clean
.NOTPARALLEL:
all local capture smoke bench bench-long bench-drive:
	@sh tools/build.sh $@

release: test all
	@GOWORK=off go run ./tools/release "$(ROM)"

test:
	@GOWORK=off go test ./tools/...
	@sh tests/save.sh

test-hle:
	@sh tests/hle.sh

clean:
	@rm -rf build
