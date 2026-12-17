# Bringing up F-Zero on the DS

Read [the shared platform checklist](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PORTING.md) alongside
this example. The ROM hash, instruction sequences, entry points, scanline
handlers, save layout and input schedule below are specific to the checked
North American cartridge.

## From reset to the road

1. [The bank configs](recomp/) seed the reset, NMI and IRQ vectors in bank
   00 and enable direct-call discovery into banks 02 and 03. The build uses
   `v2regen regen --compact-code` with the shipping profile. Both runtime and
   generated code use the same fast-bus and trace settings.
2. Reset runs on a coroutine on the reserved DS stack. The main loop clears
   WRAM byte `$40` and waits at `$00:803A`. Only that poll yields to the DS
   host. NMI at `$00:80D9` decrements the flag at `$00:80EF` and the
   compiled mainline resumes on the next frame.
3. The shared PPU scanout invokes IRQ at `$00:8601`. The handler selects an
   8-bit accumulator and 16-bit indices, then jumps through WRAM `$0041`.
   Six entries in [bank00.cfg](recomp/bank00.cfg) cover the targets written
   by initialization, NMI and the IRQ chain. This lets the cartridge change
   the display mode within a frame.
4. The ARM9 calls the ARM7 SPC over the shared live-port interface. Only the
   reset uploader at `$00:F82E` uses [batched bytes](port/upload.h). It
   retains the next payload byte in the high accumulator byte, reads
   ahead only within the current LoROM bank, and hands the last byte of
   each block back to the compiled loop. Header reads, crossings and
   gameplay use individual calls. The accelerated and individual paths
   matched WRAM and top-screen RGB at frames 300 and 1,300.
5. The paged ROM cache holds the entire 512 KiB cartridge at startup. All native code
   stays resident. [core.mk](tools/core.mk) compiles the compact helpers
   as Thumb at `-O2` and the banks as Thumb at `-Os`. Selected runtime
   functions, WRAM groups and status helpers use ARM at `-O2`.

## Long calls without ROM patches

[prepare](tools/prepare/main.go) checks the original dump and writes only
`rom_hash.h`. Both the recompiler and runtime read the same ROM. The pinned
tool handles the two calling conventions that previously required a temporary
rewrite during compilation.

- `PHK / JSR` pushes the program bank before the short return word. The
  [runtime](https://github.com/DerrickGold/snesrecomp-go/blob/f076c1b5708a8e6596729215a5b4027d1de427a1/runtime/src/core/return_boundary.c) checks the
  actual return. An RTL that pops the exact caller address within its
  native WRAM stack bounds keeps the third pop and restores the bank.
  An RTS leaves the bank byte for the caller. Code can enter directly at
  the JSR or jump to another bank before returning.
- `PHK / PER +3 / JML` pushes the address of the final JML byte.
  [Decoded control flow](https://github.com/DerrickGold/snesrecomp-go/blob/f076c1b5708a8e6596729215a5b4027d1de427a1/internal/decoder/stack_targets.go)
  identifies the next instruction in the caller bank as a potential RTL
  destination. The generator requests all four M/X combinations there.
  The original instructions still run and the return uses live widths.
- The distinct bank 03 thunk that pushes `$86FB` before jumping to an RTS
  routine in bank 00 still needs [a configured entry](recomp/bank00.cfg)
  for the RTL at `$00:86FC`.

Run `go -C snesrecomp-go test ./internal/regen -run TestConstructedLongCalls`
with CMake installed to exercise both normal and compact native output on a
synthetic cartridge.

## Performance settings

[The build](tools/build.sh) requests compact shipping output with guest
`-O2`, direct call routes and `--experimental-semantic-ir=gathers`. The
recompiler keeps CPU state in locals across proven guest operations and
hands control back to the ordinary body at unsupported boundaries.
`-fdrop-unreached --host-source port` trims untraced register widths while
retaining variants named in the port. The compact output uses
`sr_compact_gather_*` helpers for groups of direct-page
accesses, indirect reads and stores, and complete hardware multiplies.
Before the first write it checks live CPU state, addressing bounds and
observers. Ineligible groups execute the original operations. Pointer
reads can depend on earlier stores in the same group. The multiply path
preserves the final hardware latches and access count.

[The runtime flags](tools/env.sh) enable checked fast WRAM
calls, word reads, the hardware PPU path and grouped Mode 7 scanlines when
the HDMA sources and interrupt boundaries permit it. The CPU still runs
each guest frame and all raster interrupts. `SNESDS_RASTER_ROW_INDEX`
lets the renderer reuse row boundaries when preparing the display list.
The line-by-line affine origins still reach the hardware. The platform accelerates
unobserved DMA to a single VRAM or palette port. The generic byte path
remains available for observers and unsupported modes.

The 64-entry ROM index fits in DTCM. It tracks the 8 KiB pages of this
512 KiB cartridge. The ROM data stays in the shared platform cache.
[The port ITCM list](port/itcm.txt) adds direct call, register and DMA
routines to the shared lists. [Compiler attributes](port/compact_attributes.h)
place shared REP and SEP helpers in ITCM. The shared ARM9 build driver
uses these settings for a trial link with relocations, then runs
`snesds fit` with the recompiler's `--program-report` output. It uses
static execution estimates, linked sizes and call sites to select
helpers and promoted routines for the 32 KiB of ITCM. The final link
uses that list and enforces the retail memory limits. The port keeps
all game code resident and needs no code overlay. Neither placement
nor generation consumes replay data. See the [build options](BUILDING.md#compiler-and-placement).

## Native course and vehicle routines

The [bank 00](recomp/bank00.cfg) and [bank 03](recomp/bank03.cfg)
configs use `hle_func_if` to select 18 C routines for the US revision 0
game. Each entry retains a compiled 65816 implementation. The
[guards](port/hle.h) require a normal JSR frame with an intact return
address, native CPU mode, binary arithmetic, accessible WRAM and no
memory or register observers. The vehicle paths also check register
widths, bank mapping and stack separation. The individual acceleration
entry covers normal acceleration. The grouped opponent loop can also
handle coasting and speed reduction. The braking branch at `$9407` uses
bits 7 through 14 of speed to select a byte from `$02:CA96`. It runs
before the speed-cap check. The native path leaves the vehicle slot in Y
and stores the masked word at direct page zero.

| Source | Work | Guest entries |
|---|---|---|
| [course.c](port/course.c) | Single-tile sampling and horizontal and vertical strip expansion | `$00:A1E5`, `$03:939E`, `$03:9417` |
| [motion.c](port/motion.c) | Fixed-point velocity and view projection, including off-screen distance keys for the five opponents | `$00:95E7`, `$00:DBC4`, `$00:DADC` |
| [driving.c](port/driving.c) | Acceleration, turning, heading, velocity limits and wrapped movement | `$00:938D`, `$00:9503`, `$00:9589`, `$00:96F2`, `$00:9753` |
| [driving.c](port/driving.c) | Opponent update loop, speed cap, hover offset and sprite height | `$00:9144`, `$00:91BC`, `$00:9B4F`, `$00:9D42` |
| [direction.c](port/direction.c) | Opponent controls, octant classification and direction tables | `$00:DE57`, `$00:E7A8`, `$00:E85E` |

At `$9144` the native path shares one JSR frame across the 17 calls per
ordinary opponent. It stops before modifying a slot with a special state.
Execution resumes at the original loop header `$915D` with the live slot
index and the original saved status. The generated body still handles
player controls, special cases, camera updates and the return. The field
projection at `$DADC` reuses the single-vehicle calculation at `$DBC4`.

Run `make` then `make test-hle`. The [host fixture](tests/hle/test.c)
runs 512 deterministic inputs per dispatch row and 512 additional cases
at `$9144` for 9,728 paired comparisons. The extra cases cover each braking
index with both values of the high speed bit. The first execution uses ordinary generated code throughout. The
second must enter the guarded native routine. Any generated continuation
runs with nested native callbacks disabled. It checks the CPU state including packed status and flag mirrors,
all 128 KiB of WRAM including stack residue, the last block PC, multiplier
latches and the hardware cycle estimate. It also exercises rejected calls
and observer masks. The tests cover all four M/X combinations for the
course routines and the accepted widths for the vehicle paths.
The test regenerates an unpruned reference in a temporary directory.
A second host comparison uses the generated cartridge sources whenever
promotion is enabled. It counts pruned widths separately and requires
actual entries into promoted code. Promoted routines can report the
return instruction as their last PC and leave the cached status byte
unchanged until consumed. This pass reports both diagnostic differences,
packs P from the live flags and checks the complete resulting CPU state,
WRAM, multiplier state and cycles. The driving replay exercises the DS binary.

### ROM use and preloading

The loader still requires the original verified cartridge. The external
loader streams the full file through SHA-256 at launch. That verification
pass is separate from populating the cache. The ARM9 executes compiled
code. Guest reads can reach any part of the original
image through indirect addressing, DMA or HDMA. For example, the direction
masks at `$00:E846` follow an RTS at `$00:E845` on the same 8 KiB page.
Deleting a range merely because the decoder discovered code there is unsafe.

At startup [tables.c](port/tables.c) copies 2,372 bytes into directly
indexed arrays. The bounds come from the addressing expressions in the
native routines. The arrays occupy
an extra 2,372 bytes of BSS and contain no game data until the user's
ROM is opened. Coordinates and table values come from the running game.

| LoROM start | Bytes | Use |
|---|---:|---|
| `$00:E846` | 371 | Direction masks and angle buckets |
| `$02:CA37` | 351 | Acceleration and the overlapping braking table at `$02:CA96` |
| `$08:EC00` | 736 | Rotation magnitudes, signs and sprite height scales |
| `$09:EC00` | 914 | Depth and perspective factors |

[Boot](port/game.c) walks the cartridge in 8 KiB steps through the existing
pager before loading those tables. The two 256 KiB reservations hold all
64 pages without a second ROM allocation. The ROM remains external. The
earlier flat loader could hold the source image, a prepared copy and a
separate cartridge allocation at the same time. It failed in `SnesInit`
on the stock layout.

With on-demand paging the original race window needed three new pages.
Their first reads were the three slowest frames after the audio fix and
the first four extra native routines. The preload exchanges about six
emulated refreshes at startup for predictable access to any course.
Flashcart launch time can differ. Check the 28-byte
`g_snesds_rom_shadow_stats` at a checkpoint using
[rom_shadow.h](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/arm9/rom_shadow.h). In the stock build
`loads`, `boot_loads` and `populated_slots` were all 64 with zero evictions.
Smaller cache configurations retain on-demand reads.

### Race dispatch checks

The vehicle selector at `$BE78` loads a word from `$BE96` into `$E6`.
The four entries are the possible targets of `JMP ($00E6)` at `$C689`.
The effect selector at `$AE2A` indexes ten offsets at `$AFEE`. The words
at those offsets from `$AFF8` give six distinct targets for `JMP ($00FE)`
at `$AE38`. Both sites keep reading the live pointer. The bank config
declares the destination routines in 8-bit accumulator and index modes.

An earlier build could log an unknown target and resume without executing
the destination. The standard race profile counted 198 such transfers at
`$C689`. A longer run showed the other site at frame 1,975. The headless
checks now require zero recorded traps as well as matching output.

## Limits and measurements

The 4 MiB build with state promotion and `fit` keeps 783 width variants
and omits 1,491. It promotes 703 routines plus 48 shared pieces. The
generator reports 5 unresolved indirect sites and 18 stub markers. The
trial placement selected 16 additional promoted bodies and the final
link used 32,512 bytes of the 32,768 bytes of ITCM. The ARM9 debug ELF
reported 1,246,432 bytes of text, 564 bytes of data and 504,436 bytes
of BSS. See the [build settings](BUILDING.md#compiler-and-placement).

Before guest state promotion the build generated 2,274 variants and reported 54
unresolved indirect sites and 101 stub markers, including repeated sites
across variants. The example explicitly uses `--allow-stubs`. The runtime
can resolve a live jump using its registered targets. A missing body can warn
and return. Inspect `g_fzero` in the ARM9 ELF for NMI and IRQ counts,
failure code, source PC and target PC. See `build/build.log` for the
static counts. A passing replay only covers the paths it visits.

That external-ROM build reported 1,509,296 bytes of ARM9 text,
564 bytes of initialized data and 501,836 bytes of BSS. These figures
exclude dynamic allocations and other DS memory reservations. The
benchmark cartridge adds replay controls and uses a temporary NitroFS
copy of the original ROM.

### Measuring the race

Run `make bench MELONDS=/path/to/melonds-stock` with the
[calibrated runner](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/patches/melonDS/README.md). This runs
the Grand Prix replay in the 4 MiB interpreter with `--arm9-cache timed`.
The guest clock covers 264 intervals between consecutive calls to
`RtlRunFrame`, from boundary 1,035 to 1,299, including presentation waits.
The regular smoke tests use the interpreter's ordinary timing.
`make bench-long` extends the same input to frame 2,300 by continuing to
hold B. It covers 1,264 race intervals, including a later effect dispatch.
Both benchmarks use the same hashes and trap checks as their corresponding
generated reference runs.

| Configuration | Mean ms | p95 ms | Guest fps | I-cache misses/frame |
|---|---:|---:|---:|---:|
| Initial compact build with the ROM rewrite | 30.42 | 36.36 | 32.87 | 14,464 |
| Original ROM and shared call fixes only | 30.66 | 36.76 | 32.62 | 14,648 |
| Fast WRAM and DMA, direct call routes, ITCM placement, DTCM page index, ARM compact helpers | 26.24 | 27.96 | 38.10 | 13,339 |
| Same build with Thumb compact helpers at `-O2` (previous default) | 24.59 | 26.17 | 40.67 | 8,973 |
| Thumb at `-Os` for compact helpers | 26.57 | 28.05 | 37.63 | 8,646 |
| Thumb at `-O2` plus the 18 semantic IR passes | 24.47 | 26.13 | 40.87 | 8,873 |
| Thumb at `-O2` plus the broader experimental IR configuration | 24.84 | 26.41 | 40.26 | 8,845 |

The first four rows describe cumulative changes. Changing the compact
helper instruction set reduced instruction cache misses from 13,339 to
8,973 per frame. Compiling those helpers for size reduced misses a
little further but increased mean frame time by 1.98 ms. The 18
semantic passes alone saved 0.12 ms and added
17,000 bytes of ARM9 text. That small difference could be due to placement,
so that exact combination was left disabled.

The broader configuration used those passes alongside composed IR,
native hot paths, internal tails, native select, shared ALU operations
and N/Z writes.
Its budgets were 192 native regions, 128 decision graphs with WRAM
continuations and 64 shared continuations. It added 104,724 bytes of
ARM9 text with no clear speed advantage. The nested call pass proved
zero of 399 candidates. This game uses no DSP-1 or packed executor.
The table uses the same replay and the same WRAM and top-screen hashes.
It does not predict flashcart throughput.

### WRAM, Mode 7 and instruction RAM

These runs use the same Grand Prix window. Each row builds on the previous
one. Small changes can reflect linker layout, including cache conflicts.

| Configuration | Mean ms | p95 ms | Guest fps | I-cache misses/frame |
|---|---:|---:|---:|---:|
| Previous Thumb default | 24.59 | 26.17 | 40.67 | 8,973 |
| Group Mode 7 transfers with ROM and WRAM sources | 22.91 | 24.62 | 43.64 | 8,996 |
| First guarded indirect reads and stores | 22.11 | 23.81 | 45.23 | 8,920 |
| ARM register groups, status helpers in ITCM and fast multiplier registers | 20.90 | 22.67 | 47.85 | 8,173 |
| Direct-page groups and complete multiplies | 20.41 | 22.47 | 48.99 | 7,942 |
| Paged word reads and grouped VRAM dirty bits | 20.30 | 22.37 | 49.25 | 7,946 |
| Static helper placement prototype | 19.56 | 21.92 | 51.13 | 6,379 |
| Wider group selection and final placement | 19.42 | 22.09 | 51.50 | 6,580 |

### Native routine measurements

Each row keeps the previous changes. The baseline is the wider group
selection above. The course routines use ARM instructions and the
smaller vehicle routines use Thumb in the final configuration.

| Configuration | Mean ms | p95 ms | Guest fps | I-cache misses/frame |
|---|---:|---:|---:|---:|
| Generated baseline | 19.42 | 22.09 | 51.50 | 6,580 |
| Row and column decoding | 18.25 | 21.72 | 54.79 | 6,548 |
| Single-tile lookup, velocity and projection | 17.61 | 21.20 | 56.78 | 6,135 |
| Driving and direction routines | 17.06 | 18.55 | 58.63 | 5,497 |
| Shared vehicle guard, mixed ARM and Thumb | 16.99 | 18.53 | 58.84 | 5,220 |
| Preload four table ranges | 16.93 | 18.36 | 59.06 | 5,205 |
| Reuse raster row boundaries (previous default) | 16.88 | 18.23 | 59.26 | 5,213 |

The earlier default needed two refreshes for three frames in the short
window. A one-frame execution profile at boundary 1,050 exposed a long
ARM9 wait for the remote SPC. The runtime now computes the unacknowledged
deadline first and queries the ARM7 only if the answer could change the
scheduled sample. All writes still go through the original queue. A paired
capture over the 1,300-frame route before the dispatch corrections matched
5,271 writes by frame, port, value, APU cycle, produced sample and target
sample. Acknowledgement queries fell from 275 to 46.

### Earlier acceleration results

These comparisons include the restored dispatch targets. The reference
forces all game HLE predicates to decline and keeps the same compiler,
ROM cache and audio scheduling. The historical runs above predate those
target corrections.

| Window and path | Guest fps | Single-refresh intervals | Mean ARM9 ms | p95 ARM9 ms | Peak ARM9 ms |
|---|---:|---:|---:|---:|---:|
| Short, generated | 51.42 | 221/264 | 18.36 | 19.52 | 20.65 |
| Short, native | 59.82 | 264/264 | 14.22 | 15.36 | 16.10 |
| Long, generated | 53.30 | 1,109/1,264 | 17.46 | 19.76 | 21.37 |
| Long, native | 59.83 | 1,264/1,264 | 13.94 | 15.84 | 18.20 |

One display refresh is about 16.72 ms in this runner. The elapsed guest
clock includes presentation waits. Its short-run mean and p95 are 16.72
and 17.91 ms. The ARM9 columns use differences in the runner's cumulative
`model_cycles` at 67,027,964 Hz. They include cache costs and exclude
time when the CPU is idle. Guest boundaries move relative to VBlank, so
a long interval can be followed by a short one. In the long run 37
intervals exceeded 16.71 ms of modeled work. The busiest consecutive
60 intervals averaged 15.14 ms. Every successive `display_frame`
advanced by one, without frame skipping. These measurements estimate
margin on the calibrated interpreter. See [recorded driving](#recorded-driving)
for the subsequent hardware report and revised build.

For a diagnostic run, supply `--guest-wram` with the ELF address of
`g_ram`. All 2,300 boundary hashes, the final 128 KiB of WRAM and the
final RGB image matched the generated reference. At frame 1,300 the
dispatch fix changed nine bytes in sprite memory and 48 visible pixels
relative to the previous default. The recorded Grand Prix and attract
hashes come from the corrected generated path. The title was unchanged.

### Recorded driving

`make bench-drive MELONDS=/path/to/melonds-stock` uses [held button changes](tools/smoke/drive.go)
recorded at the pad callback. Only the test runner reads the recording.
The original hardware report was about 57 fps in first place, dipping to
50 fps. The recording came from a separate emulator session. These are
stock 4 MiB, single-screen, interpreter-only measurements with the timed
ARM9 cache model. The game renders every frame.

| Window | Guest fps | One refresh | Mean ARM9 ms | p95 ms | Peak ms | Above 16.715 ms |
|---|---:|---:|---:|---:|---:|---:|
| Drive before sparse updates | 59.75 | 2,242/2,245 | 14.36 | 16.46 | 18.44 | 66 |
| Drive with sparse updates | 59.83 | 2,245/2,245 | 14.14 | 15.02 | 16.37 | 0 |
| Drive with automatic affine steps | 59.83 | 2,245/2,245 | 14.42 | 15.31 | 16.65 | 0 |
| Drive with steps and local ARM7 IRQ | 59.83 | 2,245/2,245 | 14.42 | 15.30 | 16.60 | 0 |
| Drive with VRAM G, line 224 input and mixer guard | 59.83 | 2,245/2,245 | 14.34 | 15.25 | 16.55 | 0 |
| Drive with incremental DMA and filtered PCM | 59.83 | 2,245/2,245 | 14.61 | 15.53 | 16.80 | 2 |
| Drive with BRR loop in local RAM | 59.83 | 2,245/2,245 | 14.61 | 15.53 | 16.83 | 1 |
| Drive with ARM9 priority during Mode 7 | 59.83 | 2,245/2,245 | 14.67 | 15.58 | 16.85 | 3 |
| Drive with guest `-O2`, width pruning, `fit` and game HLE | 59.83 | 2,245/2,245 | 11.78 | 12.47 | 13.33 | 0 |
| Short acceleration with sparse updates | 59.83 | 264/264 | 14.30 | 15.04 | 15.45 | 0 |
| Long acceleration with sparse updates | 59.83 | 1,264/1,264 | 13.67 | 14.79 | 15.70 | 0 |

The 16 December 2026 run used compiler `f076c1b`, DS layer `ea74b15`
and the normal `make bench-drive` settings, including manual replacements.
Its busiest 60 updates averaged 12.40 ms of modeled work. Cache misses
per update averaged 4,163 instruction, 2,919 data read and 7,307 data write
misses. All 3,050 WRAM checkpoints, final pixels, raster interrupt counts
and sound checks passed. This measures the combined build. The timed
cartridge is temporary. Use these SHA-256 values when checking comparability.

| Input | SHA-256 |
| --- | --- |
| Timed interpreter | `68ce89e06adad9ac434508d1200bca412fe7c3f0287c8d0eab9076324b4e68a7` |
| Driving replay | `72e18b988cc52889c459c871a776f0151db5cb14d6d2435a9ef314d6cbe68250` |
| Replay cartridge | `a6445f7a2e1d0caef41d5182d043c8f6265be49536ab065a8ad437cda37b7441` |

The drive measures boundaries 755 through 3,000. Its busiest 60 intervals
averaged 15.40 ms before the sparse renderer, 15.02 ms with sparse updates
and 15.30 ms with automatic steps added. The bank G build averaged
15.25 ms in its busiest window. The runner approximates CPU cache costs.
Simultaneous ARM7, display and DMA bus traffic can have different costs
on hardware. The benchmark uses NitroFS fixtures and disables saving.
It cannot establish real flashcart timing or rule out hardware-only flicker.

For an independent baseline, make `fzero_jsr` decline every native entry,
enable the new split renderer and leave sparse updates off. The recorded
drive matched that path on all 3,050 ordered WRAM hashes, final WRAM,
top-screen pixels and 10,852 raster IRQs. The test also checks audio
activity, stalls, traps and VBlank overruns. The SHA-256 of the WRAM history
covers the runner's lowercase `wram_fnv64` values with one newline per row.

### What the renderer uploads

The following platform flags in [tools/env.sh](tools/env.sh) are enabled
here and opt-in for other ports.

- `SNESDS_VIDEO_M7_SPLIT_ADD` leaves the tiled sky and affine track enabled
  and masks the hidden layers per scanline. This avoids losing the first
  two track rows at the transition. The fixed colour comes from the SNES
  colour window each line. At checkpoint 1,300 the upper 65 rows agreed
  with the software PPU within eight levels per 8-bit colour channel.
  No lower-screen shadow or tile-zero fill support is implied.
- `SNESDS_VIDEO_M7_AUTO_STEP` computes the displacement to the next track
  row on both axes. If the absolute origin arrives late, the DS already
  has that step in BG3PB and BG3PD. The header and final row stay outside
  the calculation. Both axes fit on all 356,955 adjacent track pairs in
  the recorded drive. A constant one-pixel step would be wrong for
  perspective. The [physical probe](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PERFORMANCE.md#affine-stepping)
  tested synthetic rows. Hardware gameplay with this option is unverified.
- `SNESDS_VIDEO_SPARSE_UPDATES` separates the low map byte from the high
  character byte of each Mode 7 word. After the initial load, only changed
  ranges upload. The two 4bpp layers can refer to the same tiles. The
  renderer tracks which tiles the maps reference and initializes new
  references even after their dirty flags would have expired.

Separate counters during the drive measured 14,913,344 bytes of Mode 7
uploads before and 401,432 after, a 97.3% reduction. All the new uploads
were map bytes on 1,107 frames. No track character bytes changed in this
window. Sprite tile graphics changed on 112 frames and OAM changed every
frame. An average of 16.22 CGRAM entries changed per frame. The normal
palette staging path still uploads a full palette on a dirty frame.
Changing the uploaded ranges alone did little for modeled CPU time. The
table above includes the character conversion and vehicle changes as well.

### VBlank timing in the recorded drive

The first hardware report with sparse updates was 58–59.5 fps with dips
to 56. A separate instrumented replay with automatic stepping
counted the following operations across 2,245 frames. The
playable build omits the counters and also clears stale steps on masked
rows when the header grows. These lines are emulator measurements.

| Operation | Observation |
|---|---|
| Upload start | Line 192 in every frame |
| Immediately before restarting raster DMA | Lines 193–196 in 2,101 frames, lines 197–198 in 144 |
| After restart | By line 199 in all frames |
| OAM and normal palettes | One 1,024-byte DMA and two 512-byte DMAs per frame |
| Background CPU copies | 41,483 spans totaling 348,464 bytes |
| Background DMA copies | 2,522 spans totaling 89,640 bytes, including tiled maps |
| Sprite tile DMA | 224 spans totaling 35,200 bytes |

In the [v3.1 timing probe](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PERFORMANCE.md#timing-the-start-of-vblank),
the measured device penalty for the three OAM and palette copies sums to
3.82 µs per frame in VBlank with ARM7 polling. This excludes the extended
palette stores and interrupt overhead. The much larger 16 KiB map tests
represent load screens better than this driving window.

The probe also found about 0.31 ms of extra elapsed time around line 192.
With zero raster channels, the `raster_reads` loop still took 12.535 ms
on the DS versus 12.211 ms in the interpreter. The loop stops at the
first VBlank check after a group of 32 main RAM reads. It includes any
stall or interrupt at that edge. Both tests cross the same boundary,
so adding their differences together would risk double counting.

Adding 0.31 ms to each measured ARM9 interval puts five of 2,245 over
16.715 ms. That sensitivity check cannot predict missed presentations.
The probe starts its raster table after a VBlank wait while the game
uploads inside the interrupt. Before the local IRQ change, both the
dispatcher and input handler ran from shared RAM. Compare entry, upload
and restart timing with the ARM7 input handler running at different
phases before changing the emulator.

The larger sustained difference was in shared memory tests. With the
ARM7 checking the audio queue from local RAM, the probe's 16 KiB read
loop took 13.03 ms on the DS versus 11.24 ms in the interpreter. The
1 KiB loop took 1.96 ms on both. Only part of the game accesses main
RAM this way. Applying that percentage to the whole frame would
overstate the penalty.

### ARM7 interrupt placement

The previous external-ROM cartridge (SHA-256 starting
`9e3c31bea9531a06`) rebuilt byte for byte with automatic steps enabled.
In the timed interpreter, both configurations passed all 713,910 X/Y
component checks across the drive. At each guest boundary we checked
that each displayed track origin plus its signed step matched the next
origin modulo 28 bits. The header and final line had zero steps.
This confirms the active table contents. It cannot tell us whether
the DS applied the values on time. A late PA or PC can stretch a row
even with the correct origin.

The **FZ M7+IRQ** label requires both `SNESDS_VIDEO_M7_AUTO_STEP` and
`SNESDS_ARM7_LOCAL_IRQ`. The latter keeps the interrupt dispatcher, four
thread helpers, voice volume, register application and voice stop in
local ARM7 RAM. It publishes timer statistics once per VBlank. The
1 kHz timer and normal VBlank input send stay in place. The linked main
stack has 1,644 bytes available, up from 1,044 with the prior layout.

For a separate profiling run we held the ARM9 image fixed and counted
executed ARM7 instructions by PC and display line in the interpreter.
The table covers 2,245 guest intervals. The PC range for shared ARM7
code was `0x02380000` through `0x0238ffff`. These counts measure code
placement. Bus transactions and hardware stalls require separate tests.

| ARM7 instructions executed from shared RAM | Previous | Local IRQ |
|---|---:|---:|
| Visible lines 0–191 | 19,971,369 | 3,601,978 |
| Lines 192–198 | 3,234,295 | 2,437,274 |
| Lines 199–262 | 6,097,490 | 745,515 |
| All lines | 29,303,154 | 6,784,767 |

The queued DSP register stream matched byte for byte across 157,996
writes including SPC cycle timestamps. This does not check the analog
output. Most remaining shared code at VBlank entry handles input and
FIFO delivery. The [standalone timing probe](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/diagnostics/README.md#interrupts-and-input)
tests whether the ARM9 delay follows input to line 224 and checks for
stale scale, rotation and origin values in captured pixels. The effect
on physical track flicker remains unverified.

### Scanout and mixer checks

The local IRQ build (`FZ M7+IRQ`) ran near 60 fps in a physical DS test.
Brief track flashes, shimmering on the title and silence until pause were
still reported. The v3.2 probe recorded 3,936 timing rows with zero flags.
It caught the injected errors, but the loaded reference also ran clean.
The synthetic capture therefore cannot identify the cause of the flashes.

The **FZ M7+VRG** build uses these options from [tools/env.sh](tools/env.sh).

- The SDK input packet now goes out on line 224. In the matched hardware
  probe, ARM9 publication fell from 311.01 to 53.46 µs, close to 53.58 µs
  with input suppressed. This frees time during early VBlank. X and Y
  can arrive after that frame's ARM9 pad read. The timed runner received
  both buttons and their releases with the new timing.
- `SNESDS_VIDEO_M7_VRAM_G` gives DMA 0 a separate source for matrix
  and origin reads. The 10,780-byte transfer includes the duplicate
  frame and cost about 290 µs in the [physical probe](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PERFORMANCE.md#affine-stepping).
  The renderer can reuse a repeated frame or publish directly from main
  RAM late in VBlank. The title uses a different blend path from racing.
  It now gets X/Y steps as well. In the previous build its affine words
  stayed identical across guest frames 175–789. With the new build the
  complete top screen matched the previous output in all 615 frames.
  The staged table matched the active one at all 615 boundaries and
  across 830 race boundaries (770–1,599) including pause and resume.
- `SNESDS_DSP_MIX_GUARD` lets the DSP own the master gain. The previous
  build muted the mixer during the initial upload before any DSP command
  had played. The new build skips this mute, still silences a stalled
  playback timeline and restores gain on recovery. The input interrupt
  checks for unexpectedly zero gain with active voices. The DS sound
  unit must be enabled and the SPC must allow output. Intentional SNES
  mute, reset and channel fades still apply.

For the external-ROM test the runner sent Start through the menus,
held B from frame 630 and pressed Start around 1,250 and 1,400.
The first 77,440 DSP register writes and SPC timestamps matched across
builds. Both produced audio before pause. In a separate fault test we
zeroed the DS master gain once at frame 150 with the SPC still running.
The old build stayed silent through frame 535. The new build restored
gain by frame 151 and reported one repair. The injected failure tests
recovery. The original hardware cause is still unknown.

### Race music and affine DMA

The previous build played the title, countdown and engine on hardware,
but the music was hard to hear until the second corner. The first nonzero
hundredths on the race clock give a consistent start. The original ROM in
the local Snes9x reference started the first music voice 39 guest frames
later. ARM7 queued it after 40 and its applied voice state changed by 41.
The DS approximation had been using the fast attack rate for the rest of
the 32-sample tick, even after a transition to slow decay or held sustain.
Early integer truncation reduced quiet voices further. Held PCM samples
gave the engines more high-frequency energy than the reference.

The shared mixer now changes rates within the tick and rounds at final
gain. This port also enables the optional three-tap BRR decode filter.
No game-specific music commands, sample IDs or start delays were changed.
The following are estimates of stereo music versus engine energy over the
opening arrangement, isolating voices 0–4 and 6–7 before the DS master mix.
The reference used the core's voice mask. The interpreter used the DS
channels with their volume and pan. Voice 5 also carries effects and is
excluded. A loud sound eight seconds into a straight run was absent at
that point in the steering recording.

| Route | SNES reference | Previous DS | New DS |
|---|---:|---:|---:|
| Hold B | +3.88 dB | −1.39 dB | +3.32 dB |
| Recorded steering | +3.78 dB | −1.44 dB | +4.00 dB |

The DS columns use the regular external-ROM builds. Treat the balance as
an estimate. The two engine channels play related waveforms. Their combined
level can vary with timing. An earlier prototype measured +2.93 dB during
the same steering sequence.

For a repeatable check without emulator modifications, the Go test reads
the 48 kHz output at 50 and 132 frames after the clock starts. In each
half-second window the 130.5 or 174.5 Hz note must account for at least
one third of mono energy. The independent steering reference measured
44% and 39%. The regular DS cartridge measured 43.8% and 42.2% on that
drive. Engine-only reference windows were below 0.01%. This
checks the opening mix without relying on loud sound effects or a pause.

On the single-field race path, the DS holds the first angle and scale
under the header and sets the origin once. Each HBlank updates PA, PB,
PC and PD in two words. If one signed step is unrepresentable, the entire
frame uses absolute origins. Title screens with changing display enables
continue to use absolute origins. Both paths keep the auxiliary streams
in bank G when possible. All four DMA channels can be active during a race.
Packing during window preparation reduced modeled ARM9 work from 14.84
to 14.61 ms on the recorded drive. The earlier 14.34 ms build still had
more CPU margin. The busiest 60-frame average was 15.52 ms.

A local interpreter probe compared latched BG3 values with their source
rows on the earlier cartridge, the initial step prototype and the final
external-ROM build. Each run covered 359,200 rows over 2,245 race
intervals. All rows matched and the horizontal vector never collapsed.
Peak values across the source matrices
were 1,185 in PA/PC, 506,688 in X/Y and 15,616 in the steps. The largest
step fits a signed 16-bit register. Two transition boundaries shifted by
one displayed picture. Race pixels and all 3,050 WRAM hashes matched.
This does not establish the cause of the flicker on a physical DS.

The [hardware capture build](BUILDING.md#mark-a-flash-on-hardware) was
exercised with three button holds on a virtual DLDI card. The one log
decoded to 450 records and three marker screenshots. All 230,400 sampled
race pixels agreed with the emulator display. Display capture precedes
master brightness, so the samples can differ from a fading screen.

### Hardware flashes

The first `FZ M7+CAP` log contained 11 complete markers.
Markers 2 and 3 overlap by 90 records. Deduplicating by VBlank within
this boot leaves 1,560 records. The 1,551 readable tables cover 248,160
field rows. No row has a zero horizontal vector, a signed origin overflow
or a bad incremental step. The maximum absolute step was 15,616. The
largest absolute origin was 505,920. All 1,555 bank G checks passed.
Missing data on late frames remains unknown.

| Marker | Evidence before the button press |
|---|---|
| 1 | Six title refreshes ended in display mode bits `1801` instead of `1301`. The intended matrix was constant. The shift starts near row 52. |
| 2, 3 | VBlank 2,304, 43 refreshes before marker 2, showed a 24-row shift with a timely VBlank handler. Marker 3 also includes a late update at 2,425. |
| 4, 5 | Late updates at 2,648 and 3,789–3,790. Some repeated commits changed pixels. |
| 6, 7 | Marker 6 had a small change on a repeated commit. No specific cause confirmed for either marker. |
| 8 | At 5,257, 390 of 640 sampled field pixels changed on a repeated commit. |
| 9 | At 5,885, every sampled field pixel differed from the preceding refresh. The game was moving, so this comparison alone is inconclusive. |
| 10 | At 6,308 and 6,309, commit 4,612 and every matrix word were identical. All 640 field samples differed. |
| 11 | At 6,985, the handler entered on line 197 and did not finish until line 123 of the next scan. |

In a temporary melonDS interpreter, suppressing the ARM9 HBlank DMA
trigger after line 50 reproduced the title frame at VBlank 962 at all
640 sampled field positions. The other five instances differed by one
or two samples. At the countdown, omitting triggers on lines 27–50 raised
the match from 102 to 635 of 640. These tests used the same display
content and fitted the omissions to the observed displacement. They
explain a visible failure mechanism without identifying the reason a
transfer was missed. The monitor cannot read the internal affine cursor.

The `FZ M7+AB` capture build alternates main RAM priority every eight
refreshes in affine scenes and tags the unused OBJ window bits.
The decoder caught a single lost title trigger and all
four injected race gaps (1, 8, 24 and 62 lines). With no omissions it
reported zero misses in 150 title and 731 race checks. The paired
`FZ M7+BRR` build retained the original RAM priority. Both builds
move the BRR decode loop into ARM7 local memory to cut shared
instruction fetches during note starts. The linked user stack retains
1,204 bytes. Filtered and plain output matched the old decoder across
4,096 generated inputs per setting, including address wraps and loops.

### Mode 7 memory priority

The `FZ M7+AB` hardware log contains ten markers over two launches.
Marker numbers restart on launch. Adding just the final counters for
each launch gives these results.

| Scanline check | ARM7 priority, misses / checks | ARM9 priority, misses / checks |
|---|---:|---:|
| Title display control | 9 / 649 | 0 / 660 |
| Race window tag | 20 / 6,057 | 0 / 6,038 |
| Total | 29 / 6,706 | 0 / 6,698 |

All 1,500 saved refreshes entered VBlank at line 192. The 243,796 active
rows showed no collapsed vectors, origin overflows or inconsistent
steps. The first marker caught four stale title controls. On the second
launch, markers 2, 3 and 9 caught the window stream three, two and one
lines behind at display interrupts 3,128, 3,586 and 15,300. These
occurred 140, 70 and 38 refreshes before the button presses. The tag
checks a companion channel. It cannot rule out missed affine transfers
on an otherwise clean refresh. Shared RAM contention fits these results.
They do not isolate one polling loop or explain every reported jump.

The shared renderer now gives ARM9 priority during affine scanout.
`FZ M7+P9` and [`FZ M7+P9C`](BUILDING.md#mark-a-flash-on-hardware)
use this default. The stock 4 MiB interpreter showed `EXMEMCNT` switching
from `e000` to `6000` at the title, back to `e000` in the menu and to
`6000` in the race. With `SNESDS_VIDEO_M7_KEEP_PRIORITY=1` it stayed
at `e000` on the title. On a virtual DLDI card, both external-ROM builds
loaded `f-zero.sfc`. Two X presses appended 1,617,488 bytes in total.
The capture build restored `e000` during each write and returned to
`6000` afterwards. All 300 saved refreshes used ARM9 priority. One
earlier scan after the first write counted towards the ARM7 totals.

Check music, input response and position jumps in a sustained hardware
run. The alternating comparison covers only eight consecutive refreshes
at each priority.

### First frame upload

Both external-ROM builds, `FZ M7+STEP` and `FZ M7+BRR`, reached the first
guest boundary at display frame 95. The next boundary was frame 809 in
both runs. This is about 11.93 seconds
of emulated time inside the first guest frame in the timed stock 4 MiB
interpreter. This profile excludes file loading before the first boundary.
The initial upload already used `SNESDS_SPC_BATCHING=upload`. Counters
after the first guest frame showed 49,566 payload bytes in 1,589
chunks, 653,287 emulated token polls and no ring-space stalls.

The ARM9 executed about 5.33 million delay calls while waiting for replies.
The synchronization loop, cache maintenance and BIOS delay accounted for
roughly 10 of the 11.93 seconds. This is time observed on the waiting
CPU. It overlaps work on ARM7. The first music voice starts after this
exchange. Changing BRR placement cannot accelerate the initial handshake.
Keep the upload separate from gameplay timing when comparing changes.

### Shared fixes and port adoption

This release pins [snesrecomp-nds at `ea74b15`](https://github.com/DerrickGold/snesrecomp-nds/tree/ea74b150916e54f47b821fabbe1d8e422e3d0ffa).
See the [shared porting guide](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PORTING.md) and
[hardware notes](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/PERFORMANCE.md) for the full settings.

| Shared feature | Check before enabling in another port |
|---|---|
| Sparse updates and additive split | Verify palette, map and character invalidation independently. |
| Hardware transfer, interrupt and pixel probes | Keep the audio timer active when comparing scanout. |
| Origin steps and clearing obsolete steps on header changes | Cover changing horizons, masked rows and abrupt camera transitions. |
| ARM7 local dispatch, delayed input, mixer recovery and bank G | Check IRQ stack space, input latency, master gain ownership and VRAM use. |
| Mixer levels, optional filter, step DMA, marker capture and decoder | Check voice balance, DMA channel use and CPU margin. |
| ARM7-local BRR option, end-of-scan checks and diagnostic RAM priority comparison | Check stack margin, display enables and OBJ window use. |
| ARM9 priority during hardware Mode 7 | Check sustained audio and input. Use `SNESDS_VIDEO_M7_KEEP_PRIORITY=1` to keep the platform setting. |

Use [the build settings](tools/env.sh) to check which options this port
enables. The envelope and gain rounding fixes apply to the shared ARM7
mixer. The following switches need an explicit choice in each port.

- **ARM7** uses `SNESDS_ARM7_LOCAL_IRQ`, `SNESDS_ARM7_LOCAL_BRR`, `SNESDS_ARM7_INPUT_LINE=224`,
  `SNESDS_DSP_MIX_GUARD` and `SNESDS_DSP_FILTER_PCM`.
- **Video** uses `SNESDS_VIDEO_SPARSE_UPDATES`, `SNESDS_VIDEO_M7_SPLIT_ADD`,
  `SNESDS_VIDEO_M7_AUTO_STEP`, `SNESDS_VIDEO_M7_VRAM_G` and
  `SNESDS_VIDEO_M7_STEP_DMA`.
- **Diagnostics** add `SNESDS_M7_CAPTURE` and `SNESDS_M7_CAPTURE_X` only
  in the [capture target](tools/build.sh). Reserve a free button per game.
  Use `make capture SNESDS_M7_CAPTURE_AB=1` for the priority comparison.

For ports based on an older platform revision, check the submodule pin
and the active defines on both CPUs before comparing measurements.
Try local interrupt handling, the input phase and the mixer independently.
The step path requires one masked header and a contiguous affine field.
It cannot be assumed to cover multiple fields or tile-zero fill. The
capture build also needs a separate 4 MiB memory budget and a free bank D.
The F-Zero native course routines, fixture timing and note checks stay here.

### Earlier profile of the race frame

With `--arm9-profile` and `--profile-window 1035:1299`, the corrected
native run averaged 383,100 ARM9 instruction steps and 5,009 instruction
cache misses per frame. It spent 8.58 ms inside the game frame and
5.64 ms outside. Video preparation accounted for 1.33 ms, the scanout
runner for 0.75 ms and the direct call helper for 0.72 ms. These times
are already part of the total.

- The loop at `$00:9144` accounted for 88 of 278 direct call helper entries
  in the original profile. Two routines at `$03:939E` and `$03:9417`
  gather data through nested pointers in bank `$7F`. They fill buffers
  at `$7F:4A00` and `$7F:4B00` using byte and word stores.
- Mode 7 spans combine repeated transfers up to a descriptor change or
  interrupt. Paged data is copied into at most 256 bytes of scratch space
  because opening the next page can invalidate a pointer to the last one.
  Register observers and unsupported channels keep the line-by-line path.
  Grouped transfers reduced ROM copy calls from 589 to 48 per frame
  in the earlier scanout benchmark. Single words can still use the page cache directly.
- The ARM7 runs the SPC and mixer. The replay checks audio activity and
  queue stalls.

### Visible rows and raster timing

The default enables `SNESDS_VIDEO_M7_WINDOW`, split addition and sparse affine updates.
It leaves `SNESDS_VIDEO_M7_TILE0` off. In a separate build with the fill
path enabled, all 42,240 active Mode 7 lines in the short race window
selected ordinary map wrapping. None requested tile 0 outside the map.
The option also disables sparse affine updates and expands the per-line
affine buffer. It added 18,496 bytes of BSS and raised modeled ARM9 time
from 14.22 to 15.59 ms per frame. It missed one refresh and produced the
same final pixels. Check other scenes independently before generalizing.

The hardware renderer prepares 192 visible rows. It crops 16 rows at
each edge of the 224-row SNES picture. F-Zero still runs one NMI and four
raster IRQs per race frame. A transfer in a hidden row can set the matrix,
window or colour for the next visible row.

The profile recorded 76 calls to `ScanoutLine` and eight grouped spans per
frame, including calls from the span handler. Only two individual calls
returned early because their row was hidden. Before the native replacements,
a probe skipped both and kept only the final matrix values for wholly hidden spans. It measured
19.44 ms and 51.43 fps, with the same WRAM hashes and final pixels. The
default keeps the normal crop. A future HUD adjustment can reposition
the UI independently of the simulation clock.
