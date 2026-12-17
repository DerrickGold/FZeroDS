# Notices and credits

Copyright © 2026 Derrick Gold. The original FZeroDS port source, build
tools, tests and documentation are available under the [MIT license](LICENSE).
That grant excludes game ROMs, game code translated from them, game
artwork, music, trademarks and screenshots. F-Zero and the game material
shown in the screenshots belong to Nintendo and their respective rights
holders. This project is independent of Nintendo.

The playable cartridge includes compiled game logic. The player supplies
the original ROM separately. An external ROM requirement does not confer
rights to redistribute game code or assets.

## Software included in the build

- [snesrecomp-go](https://github.com/DerrickGold/snesrecomp-go) and
  [snesrecomp-nds](https://github.com/DerrickGold/snesrecomp-nds) provide
  the portable runtime and DS platform. Original work in both projects
  is copyright © 2026 Derrick Gold, MIT.
- The S-DSP implementation and tables include work from
  [Snaggletooth](https://github.com/etroimcasso/Snaggletooth),
  copyright © 2026 Eric Tomasso, MIT.
- [BlocksDS](https://blocksds.skylyrac.net/) supplies libnds and FatFs.
  The shared platform adapts linker files from the SDK. The SDK and
  platform source files retain their own notices.
- The Wonderful ARM toolchain supplies the C library. The included
  [Picolibc notices](licenses/COPYING.picolibc) come from
  [the tested toolchain revision](https://codeberg.org/WonderfulToolchain/wf-picolibc/src/commit/770d868896622d726129fa99168d5d20160d0f55/COPYING.picolibc).
  See also [libnds](licenses/libnds.txt) and [FatFs](licenses/FatFs.txt).

The release archive collects these license texts in `licenses/`.
In a source checkout, see the pinned
[portable runtime notices](https://github.com/DerrickGold/snesrecomp-go/blob/f076c1b5708a8e6596729215a5b4027d1de427a1/THIRD_PARTY_NOTICES.md)
and [platform notices](https://github.com/DerrickGold/snesrecomp-nds/blob/ea74b150916e54f47b821fabbe1d8e422e3d0ffa/THIRD_PARTY_NOTICES.md).
The screenshots were taken with melonDS. The emulator is distributed separately.
