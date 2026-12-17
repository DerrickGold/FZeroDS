package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"testing"
)

// A synthetic 4 MiB-layout cartridge. No game dump or SDK is needed.
func fixture() ([]byte, []byte) {
	rom := bytes.Repeat([]byte{0x74}, 512*1024)
	img := make([]byte, 1024)
	put := func(off int, v uint32) { binary.LittleEndian.PutUint32(img[off:], v) }
	put(0x20, 512)
	put(0x28, 0x02000000)
	put(0x2c, 256)
	put(0x38, 0x02380000)
	put(0x40, 768)
	put(0x44, 18)
	put(0x48, 808)
	put(0x4c, 8)
	copy(img[512:], fmt.Sprintf("fat:/f-zero.sfc\x00%x", sha256.Sum256(rom)))
	copy(img[768:], []byte{8, 0, 0, 0, 0, 0, 1, 0, 8})
	copy(img[777:], "port.txt")
	put(808, 840)
	put(812, 848)
	copy(img[840:], "FZeroDS\n")
	return img, rom
}

func TestCartridge(t *testing.T) {
	img, rom := fixture()
	if err := verify(img, rom); err != nil {
		t.Fatal(err)
	}
	for _, offset := range []int{0x20, 0x28, 0x38, 0x40, 0x44, 0x48, 0x4c, 512, 560, 777, 808, 812, 840} {
		bad := bytes.Clone(img)
		bad[offset] ^= 0xff
		if verify(bad, rom) == nil {
			t.Fatalf("accepted damaged cartridge at %#x", offset)
		}
	}
	for _, suffix := range [][]byte{rom, []byte("snesds-m7.bin"), []byte("checkpoint.bin"), []byte("snesds-hw-trace.csv")} {
		if verify(append(bytes.Clone(img), suffix...), rom) == nil {
			t.Fatal("accepted a private or diagnostic build")
		}
	}
	if verify(img[:128], rom) == nil {
		t.Fatal("accepted truncated header")
	}
}

func TestPlayerArchive(t *testing.T) {
	t.Chdir(t.TempDir())
	write := func(name string, data []byte) {
		t.Helper()
		if err := os.MkdirAll(filepath.Dir(name), 0755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(name, data, 0644); err != nil {
			t.Fatal(err)
		}
	}
	img, rom := fixture()
	for _, file := range files {
		write(file.source, []byte(file.name))
	}
	write("build/release/"+player, img)
	write("build/debug/"+player, append(bytes.Clone(img), rom...))
	write("build/"+player, []byte("stale player"))
	write("f-zero.sfc", rom)
	write("build/FZeroDS.srm", []byte("private"))
	a, sums, err := pack(rom)
	if err != nil {
		t.Fatal(err)
	}
	b, _, err := pack(rom)
	if err != nil || !bytes.Equal(a, b) {
		t.Fatal("archive changed on second pass", err)
	}
	want := fmt.Sprintf("%x  %s\n%x  %s\n", sha256.Sum256(img), player, sha256.Sum256(a), bundle)
	if sums != want {
		t.Fatal(sums)
	}
	z, err := zip.NewReader(bytes.NewReader(a), int64(len(a)))
	if err != nil {
		t.Fatal(err)
	}
	if len(z.File) != len(files) {
		t.Fatal("unlisted archive entries")
	}
	for i, file := range z.File {
		if file.Name != files[i].name {
			t.Fatal(file.Name)
		}
		r, err := file.Open()
		if err != nil {
			t.Fatal(err)
		}
		data, err := io.ReadAll(r)
		r.Close()
		if err != nil || bytes.Contains(data, rom) || (file.Name == player && !bytes.Equal(data, img)) {
			t.Fatal(file.Name, err)
		}
	}
}
