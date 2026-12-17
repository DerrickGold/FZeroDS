// Command release packages only the external-ROM player and its documentation.
package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"time"
)

const (
	releaseDir = "build/release"
	player     = "FZeroDS.nds"
	bundle     = "FZeroDS-v0.1.0.zip"
)

// NitroFS has one root directory, with file ID 0 pointing to port.txt.
// Check the directory, allocation table and contents. Scanning for the
// string "rom.sfc" would match the loader even on an external build.
func verify(cart, rom []byte) error {
	if len(cart) < 512 || len(rom) != 512*1024 {
		return fmt.Errorf("incomplete cartridge or source ROM")
	}
	word := func(i int) uint32 { return binary.LittleEndian.Uint32(cart[i:]) }
	span := func(offset, size uint32) []byte {
		end := uint64(offset) + uint64(size)
		if end > uint64(len(cart)) {
			return nil
		}
		return cart[offset:end]
	}
	if word(0x28) != 0x02000000 || word(0x38) != 0x02380000 {
		return fmt.Errorf("expected the retail ARM9 and ARM7 layout")
	}
	fnt := span(word(0x40), word(0x44))
	fat := span(word(0x48), word(0x4c))
	if !bytes.Equal(fnt, []byte("\x08\x00\x00\x00\x00\x00\x01\x00\x08port.txt\x00")) || len(fat) != 8 {
		return fmt.Errorf("unexpected NitroFS files, rebuild with make release")
	}
	start, end := binary.LittleEndian.Uint32(fat), binary.LittleEndian.Uint32(fat[4:])
	if end < start || !bytes.Equal(span(start, end-start), []byte("FZeroDS\n")) {
		return fmt.Errorf("invalid port.txt")
	}
	arm9 := span(word(0x20), word(0x2c))
	digest := fmt.Sprintf("%x", sha256.Sum256(rom))
	if !bytes.Contains(arm9, []byte("fat:/f-zero.sfc\x00")) || !bytes.Contains(arm9, []byte(digest)) {
		return fmt.Errorf("missing external ROM path or expected SHA-256")
	}
	for _, marker := range []string{"snesds-m7.bin", "checkpoint.bin", "snesds-hw-trace.csv"} {
		if bytes.Contains(cart, []byte(marker)) {
			return fmt.Errorf("diagnostic build contains %s", marker)
		}
	}
	if bytes.Contains(cart, rom) {
		return fmt.Errorf("cartridge contains the supplied ROM")
	}
	return nil
}

// Never walk the checkout or build directory. Either can contain game
// dumps, saves, emulator captures and private test cartridges.
var files = []struct{ name, source string }{
	{player, filepath.Join(releaseDir, player)},
	{"README.md", "README.md"},
	{"LICENSE", "LICENSE"},
	{"NOTICES.md", "NOTICES.md"},
	{"screenshots/title.png", "screenshots/title.png"},
	{"screenshots/grand-prix.png", "screenshots/grand-prix.png"},
	{"screenshots/attract.png", "screenshots/attract.png"},
	{"screenshots/both-screens.png", "screenshots/both-screens.png"},
	{"licenses/snesrecomp-go.txt", "snesrecomp-go/LICENSE"},
	{"licenses/snesrecomp-nds.txt", "snesrecomp-nds/LICENSE"},
	{"licenses/Snaggletooth.txt", "snesrecomp-go/runtime/licenses/Snaggletooth-LICENSE.txt"},
	{"licenses/BlocksDS-zlib.txt", "snesrecomp-nds/licenses/BlocksDS-zlib.txt"},
	{"licenses/MPL-2.0.txt", "snesrecomp-nds/licenses/MPL-2.0.txt"},
	{"licenses/libnds.txt", "licenses/libnds.txt"},
	{"licenses/FatFs.txt", "licenses/FatFs.txt"},
	{"licenses/COPYING.picolibc", "licenses/COPYING.picolibc"},
}

func pack(rom []byte) ([]byte, string, error) {
	var out bytes.Buffer
	var sums string
	w := zip.NewWriter(&out)
	for _, f := range files {
		data, err := os.ReadFile(f.source)
		if err != nil {
			return nil, "", err
		}
		if f.name == player {
			if err := verify(data, rom); err != nil {
				return nil, "", err
			}
			sums = fmt.Sprintf("%x  %s\n", sha256.Sum256(data), player)
		}
		h := &zip.FileHeader{Name: f.name, Method: zip.Deflate, Modified: time.Date(1980, 1, 1, 0, 0, 0, 0, time.UTC)}
		h.SetMode(0644)
		dst, err := w.CreateHeader(h)
		if err != nil {
			return nil, "", err
		}
		if _, err := dst.Write(data); err != nil {
			return nil, "", err
		}
	}
	if err := w.Close(); err != nil {
		return nil, "", err
	}
	sums += fmt.Sprintf("%x  %s\n", sha256.Sum256(out.Bytes()), bundle)
	return out.Bytes(), sums, nil
}

func main() {
	log.SetFlags(0)
	if len(os.Args) != 2 {
		log.Fatal("usage: release /path/to/f-zero.sfc")
	}
	rom, err := os.ReadFile(os.Args[1])
	if err != nil {
		log.Fatal(err)
	}
	data, sums, err := pack(rom)
	if err != nil {
		log.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(releaseDir, bundle), data, 0644); err != nil {
		log.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(releaseDir, player+".sha256"), []byte(sums), 0644); err != nil {
		log.Fatal(err)
	}
	fmt.Printf("Verified external-ROM release in %s/\n%s", releaseDir, sums)
}
