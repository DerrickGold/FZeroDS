# FZeroDS

Play *F-Zero* on an original Nintendo DS or DS Lite. This experimental
port runs in **4 MiB of RAM** and uses the DS display hardware for Mode 7.
You need a flashcart and your own North American SNES cartridge dump.

[Download the release](https://github.com/DerrickGold/FZeroDS/releases) · [Build from source](https://github.com/DerrickGold/FZeroDS/blob/main/BUILDING.md) · [Porting notes](https://github.com/DerrickGold/FZeroDS/blob/main/PORTING.md)

| Title | Grand Prix on Mute City I | Attract mode |
|:---:|:---:|:---:|
| ![F-Zero title and mode selection](screenshots/title.png) | ![Four machines racing into the first bend on Mute City I](screenshots/grand-prix.png) | ![Blue Falcon entering a turn in the attract demo](screenshots/attract.png) |

These are native 256 × 192 captures of the release build in melonDS.
[See both screens](screenshots/both-screens.png) for the full performance panel.

## Play on a DS

1. Extract the release ZIP and copy **`FZeroDS.nds`** to a writable,
   DLDI-capable flashcart.
2. Name your headerless SNES dump **`f-zero.sfc`** and put it in the same
   folder. The ZIP does not include this file.
3. Launch **`FZeroDS.nds`** from the flashcart menu. The sound upload takes
   about 12 seconds in the emulator. The top screen may stay dark during
   this step. Hardware timing varies.
4. Press **Start** to advance through the default Grand Prix choices.
   Hold **B** to accelerate and steer with the **D-pad**. The face and
   shoulder buttons map to the same SNES buttons.

For example, a flashcart that passes the launch path can use this layout.

```text
/homebrew/FZeroDS/
    FZeroDS.nds
    f-zero.sfc
```

If the launcher omits the path, put the ROM at **`/f-zero.sfc`** on the
card root. The game checks the ROM on every launch.

| Required ROM | Value |
|---|---|
| Cartridge | F-Zero, USA/Canada, revision 0 |
| Format | LoROM, no copier header |
| Size | 524,288 bytes |
| SHA-256 | `bf16c3c867c58e2ab061c70de9295b6930d63f29f81cc986f5ecae03e0ad18d2` |

If startup stops at the banner, check the filename, location and SHA-256.
Use `shasum -a 256 f-zero.sfc` on macOS, `sha256sum f-zero.sfc` on Linux
or `Get-FileHash .\f-zero.sfc` in PowerShell. Renaming a different revision
will still fail the check.

## Saves and display

Records save automatically to **`FZeroDS.srm`** beside the game, or
`/FZeroDS.srm` when the launcher omits its path. Allow at least a second
after a record changes before powering off. The game verifies the new
2 KiB save and keeps the previous one as `FZeroDS.bak`. A malformed
save disables writes for that session. Back it up before troubleshooting.

The top screen shows the central 192 lines of the SNES picture. The
bottom screen shows frame rate, processor load, audio and memory use.
The regular build identifies itself as **FZ M7+P9**.

## Test coverage and limitations

The title, attract mode and opening Grand Prix race pass automated checks
in the 4 MiB melonDS interpreter. A recorded drive averaged 59.83 game
frames per second. The full course list and race endings still need testing.

Brief track jumps occurred on hardware in earlier builds. This release
gives ARM9 memory priority while displaying Mode 7. Sustained hardware
testing is still needed to confirm stability, sound and input timing.
When [reporting a problem](https://github.com/DerrickGold/FZeroDS/issues),
include the course, lap, console, flashcart and bottom-screen build label.
Please leave ROMs and save files out of reports.

## About the port

[snesrecomp-go](https://github.com/DerrickGold/snesrecomp-go) translates
the game code ahead of time. [snesrecomp-nds](https://github.com/DerrickGold/snesrecomp-nds)
provides the DS hardware layer. Both build targets use the recompiler's
compact `-O2` output and the shared `snesds fit` tool to place code in
ARM9 instruction RAM. See [the build options](BUILDING.md#compiler-and-placement).
ARM9 runs the game and prepares the display.
ARM7 runs the SPC700 and mixes the audio.

To build the external-ROM cartridge from source, install Go 1.27.4
or newer, GNU Make, a host C compiler and BlocksDS through Wonderful.
In a POSIX shell run

```sh
git clone --recurse-submodules https://github.com/DerrickGold/FZeroDS.git
cd FZeroDS
make release ROM=/path/to/f-zero.sfc
```

The release target writes `build/release/FZeroDS.nds` with a verified ZIP
and SHA-256 hashes in the same directory. Plain `make` runs the same target.
Use `make debug` for an emulator cartridge with the ROM embedded. Keep `build/debug/` private.

FZeroDS is an independent fan project. The [MIT license](LICENSE) covers
the original port source and documentation. Game content, screenshots
and game code generated from the ROM are excluded. See [notices and credits](NOTICES.md).
