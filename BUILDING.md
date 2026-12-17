# Build and test FZeroDS

The [player guide](README.md) covers installation, ROM identity, controls
and save files. This guide covers source builds, packaging and testing.

## Build

Use a POSIX shell, GNU Make, Go 1.27.4 or newer and the
[BlocksDS toolchain via Wonderful](https://blocksds.skylyrac.net/).
The build looks under `/opt/wonderful` by default. Set `WONDERFUL_TOOLCHAIN`
and `BLOCKSDS` for a different installation. The host tests also use a C compiler.

```sh
git clone --recurse-submodules https://github.com/DerrickGold/FZeroDS.git
cd FZeroDS
make release ROM=/path/to/f-zero.sfc
```

With `f-zero.sfc` at the repository root, just run `make`. Use
`git submodule update --init --recursive` after a plain clone or a pin change.
Set `JOBS=4` to reduce the default eight build workers. See
`build/build.log` for the detailed generator and linker output.

The default output is `build/release/FZeroDS.nds`. It requires the
[external ROM](README.md#play-on-a-ds) at runtime. The ARM9 handles
the game logic and screen updates. The ARM7 runs the SPC700 and mixer.
Both CPUs target the retail 4 MiB layout.

## Make targets

Run `make debug`, `make release` and `make clean` in this project's root.
Keep cartridges, temporary builds and compiler outputs inside its own
`build/`. For comparisons, run each game independently and compare the
saved measurements. Keep shared libraries and ROM sources as inputs.

Both builds use the optimized
4 MiB settings. The debug cartridge carries a private copy of the input ROM
so the emulator can run without a configured SD card.

| Command | Result |
| --- | --- |
| `make debug` | `build/debug/FZeroDS.nds` with the ROM embedded. Keep this file private. |
| `make release` | `build/release/FZeroDS.nds`. Supply `f-zero.sfc` separately at runtime. |
| `make run` | Build debug and start the local melonDS interpreter with timed ARM9 caches. |
| `make clean` | Remove Make outputs and intermediate files while preserving saves, ROMs and recordings. |
| `make rebuild` | Clean and build a release. For a fresh emulator build use `make clean && make debug`. |
| `make help` | Show the supported commands and overrides. |

`make local` is an alias for `make debug`. Set `JOBS=4` to limit workers.
Use `MELONDS=/path/to/melonds-stock` to select a compatible interpreter.

Plain `make` runs `make release`. It tests and packages the external
player so the cartridge, ZIP and checksum file stay in sync.

## Compiler and placement

Debug, release and replay builds use the same guest optimization and
placement settings. The Make defaults are `GUEST_OPT=O2 DROP_UNREACHED=1 FIT=1`.
The guarded course and vehicle routines, startup sound upload and ARM7
audio remain enabled.

| Make variable | Effect |
| --- | --- |
| `GUEST_OPT=O2` | Compact output with the shipping profile, direct call routes, gather helpers and guest register promotion. `O3` adds more loop optimizations. This controls the recompiler independently of GCC's ARM and Thumb flags. |
| `DROP_UNREACHED=1` | Skip M/X variants absent from the static trace. `--host-source port` keeps variants named in the adapter. If execution reaches a missing variant the runtime reports it. Use `DROP_UNREACHED=0` to investigate. |
| `FIT=1` | Compute ARM9 instruction RAM placement from the program report and a trial link. `FIT=0` uses only the fixed lists and section attributes. |

Use `make debug GUEST_OPT=` to omit the guest preset and default both
switches to zero. Run `make debug FIT=0` to measure the same generated code
with static lists alone. A comparison that exceeds retail memory must
fail the final link. None of these settings enables expanded RAM.

Inspect `build/fit/program.json` for the compiler report and
`build/game/fit.json` and `build/game/itcm.txt` for the placement decision
and final list. This port uses only the ITCM placement. The optional page
plan in the report is an estimate, and all code stays resident. These
files stay on the build machine. See
[the placement notes](PORTING.md#performance-settings).

## Package a release

```sh
make release ROM=/path/to/f-zero.sfc
(cd build/release && shasum -a 256 -c FZeroDS.nds.sha256)
```

Use `sha256sum -c FZeroDS.nds.sha256` on Linux. The release target runs the
host tests, rebuilds the normal cartridge and writes these three files.

| Output in `build/release/` | Use |
|---|---|
| `FZeroDS-v0.1.0.zip` | Player package with the cartridge, README, screenshots and notices |
| `FZeroDS.nds` | The same external-ROM cartridge, ready to copy to a flashcart |
| `FZeroDS.nds.sha256` | SHA-256 hashes of the ZIP and the cartridge |

The [packager](tools/release/) checks the processor load addresses,
external ROM path and digest, NitroFS directory and file contents.
Only `port.txt` is expected in NitroFS. It rejects diagnostic files
and an embedded copy of the original ROM. It adds only the named
release files to the ZIP. Keep ROMs, saves, capture files and the
private emulator build out of releases.

The archive includes notices for the tested BlocksDS 2.0.1 and
Wonderful Picolibc 1.8.13 toolchain. Review [the notices](NOTICES.md)
when changing SDKs. Before publishing a new version, verify that both
submodule pins resolve from a recursive clone. Run the host comparisons,
smoke test and drive replay below. The release target runs without melonDS.

## Hardware diagnostics

If the game is silent, check the bottom screen before pausing. The mixer
row refreshes every few seconds. `Mix` is the DS master gain (normally 127),
`Ch` counts active voices with nonzero volume, `Peak` is the highest channel
volume and `Fix` counts unexpected zero-gain recoveries. These registers
can show activity even when nothing reaches the speakers.

### Mark a flash on hardware

Run `make capture`. Copy **`build/debug/FZeroDS-capture.nds`** next to
`f-zero.sfc` on a writable flashcart. Check for **FZ M7+P9C** on the
bottom screen. It follows the same Mode 7 priority policy as the playable
build and checks for delayed scanline updates. This build reserves X for
diagnostic markers. With a launch path it uses its own
`FZeroDS-capture.srm`. Without one it shares
the root save fallback.

1. Tap **X** within about two seconds after the flash. **L + R + Select**
   also works. The last 150 display frames are already in memory.
2. Wait for **Saved #1**. Release and repeat for each new event. The game
   may briefly stop while the flashcart writes about 790 KiB per marker.
3. Keep the marker numbers with your descriptions. Copy **`snesds-m7.bin`**
   from beside the cartridge or the card root. All markers append to this
   file, even across launches. Numbers on the DS restart at each boot.
   The previous capture file can stay on the card. If the picture stays
   stable, mark once near the end of the race to save the totals.

The log contains the intended matrix history, display samples and a full
image at each marker when available. See the
[decoder and field guide](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/diagnostics/MODE7.md). The
capture build uses one audio VRAM bank for display sampling. Use the
normal build to measure performance or judge music balance.

To repeat the original comparison, run `make capture SNESDS_M7_CAPTURE_AB=1`.
This replaces the capture file with **FZ M7+AB**, which alternates priority
every eight refreshes. Run `make capture` again to restore **FZ M7+P9C**.

## Local emulator build

```sh
make debug
melonds-stock build/debug/FZeroDS.nds --ram 0 --no-jit
```

This private build embeds the original ROM in NitroFS so an emulator can
boot without an SD card. Persistent saves still require writable DLDI storage.
The private build leaves the regular cartridge and release package
untouched. `make clean` removes the generated cartridges, tools,
objects and release package. It preserves user files beside the cartridges.

## Reuse benchmark results

Keep one current debug and release pair. Check the
[recorded driving results](PORTING.md#recorded-driving) before rebuilding
a control. Match the build, HLE settings, emulator, replay and measurement
window. For a missing comparison, build once and save the command,
revisions, image and replay hashes, correctness checks, timings and
conclusion outside `build/`. Keep temporary test cartridges under this project’s `build/` directory.

## Verify

Run `make test` without a ROM to check rejection of incorrect dumps,
timing calculations, save timing, reload, backup recovery, truncated saves
and release packaging.

After building the game, run `make test-hle` with CMake 3.16 or newer
and host C and C++ compilers. It compares the
[native routines](PORTING.md#native-course-and-vehicle-routines) against the
ordinary generated bodies using synthetic memory. The fixture uses the
same pinned tools and ROM to generate a temporary reference with state
promotion and width pruning off. This preserves all tested M/X modes and
checks the ordinary block markers and cached status byte. The cartridge
and `build/gen` stay untouched. Pass the same `ROM=` argument as the
build and rebuild first after changing the compiler pin.

If the cartridge contains promoted code, the host test also checks its
generated sources against the guarded routines. It reports skipped
widths, promoted entries and differences in diagnostic PC and cached
status. The comparison uses the live flags to pack P before comparing
the complete CPU state. See [the test details](PORTING.md#native-course-and-vehicle-routines).
The replay tests below exercise the optimized cartridge settings.

For integration tests, build the [stock melonDS runner](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/patches/melonDS/README.md)
with its first patch. The smoke test needs the headless options in that runner.

```sh
make smoke MELONDS=/path/to/melonds-stock
```

The test uses the 4 MiB interpreter and a clean save for every route. It creates
temporary local cartridges, runs deterministic inputs, then removes the inputs,
captures and cartridges. It leaves the playable `build/release/FZeroDS.nds` untouched.

| Route | SNES frame | Raster IRQs |
|---|---:|---:|
| Title | 300 | 1,196 |
| Grand Prix, first race | 1,300 | 3,496 |
| Attract mode | 1,500 | 5,996 |

To measure the Grand Prix route with the calibrated ARM9 cache model, run
`make bench MELONDS=/path/to/melonds-stock`. It applies the same correctness
checks and reports guest fps, mean frame time and the 95th percentile for
264 race intervals. Startup and menus are outside the measurement window.
The benchmark also reports how many intervals advanced by one display
refresh and gives mean, p95 and peak modeled ARM9 work when the runner
exports those counters. See [race measurements](PORTING.md#measuring-the-race)
for the difference between display cadence and CPU headroom.

Run `make bench-long MELONDS=/path/to/melonds-stock` to keep accelerating
through frame 2,300. The longer test covers 1,264 race intervals and an
additional effect routine. On the calibrated interpreter it advanced
one refresh per game frame throughout that window.

Run `make bench-drive MELONDS=/path/to/melonds-stock` to replay a recorded
Grand Prix drive with steering. It verifies the WRAM history at 3,050 guest
boundaries and reports 2,245 driving intervals. It also counts frames over
the nominal display budget and reports the busiest 60-frame window. See
[driving results and limitations](PORTING.md#recorded-driving).

The [test runner](tools/smoke/main.go) checks exact guest frames, WRAM,
top-screen RGB pixels, interrupt counts, exit status, audio activity,
audio queue stalls, runtime traps and reported VBlank overruns. Timed runs also
check two opening bass notes in the unpaused race mix. Engine noise alone
cannot satisfy that check.
The hashes capture DS behavior. They do not establish SNES pixel fidelity or sample-accurate sound.
The test uses NitroFS fixtures. Verify real DLDI loading separately.

## How the port fits together

| Path | Responsibility |
|---|---|
| [snesrecomp-go](https://github.com/DerrickGold/snesrecomp-go) | Pinned static recompiler and portable SNES runtime |
| [snesrecomp-nds](https://github.com/DerrickGold/snesrecomp-nds) | Pinned DS video, audio, input, ROM paging and packaging |
| [recomp](recomp/) | Game entry points, bank discovery, IRQ handlers and compact shipping profile |
| [tools/prepare](tools/prepare/) | Verifies the original ROM and generates the expected SHA-256 for external loading |
| [port/game.c](port/game.c) | Reset coroutine, VBlank scheduling, raster IRQs and launch path |
| [port/hle.h](port/hle.h) | Call and memory guards for the native course and vehicle routines |
| [port/tables.c](port/tables.c) | Loads the four immutable lookup ranges from the supplied ROM |
| [tests/hle](tests/hle/) | Host comparisons against the generated fallback routines |
| [port/upload.h](port/upload.h) | Bounded startup sound transfers. Gameplay uses individual live SPC accesses |
| [port/save.c](port/save.c) | Battery-backed SRAM persistence and recovery |
| [snesrecomp-nds](snesrecomp-nds/) | The pinned `snesds fit` command selects helpers and promoted routines for instruction RAM |
| [tools/build.sh](tools/build.sh) | Invokes the pinned Go tools, compiles both processors and packages the cartridge |

The [porting notes](PORTING.md) explain the control flow, build options
and measured performance. Start from the shared
[DS checklist](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PORTING.md) when adapting another cartridge.
