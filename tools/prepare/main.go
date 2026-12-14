// Command prepare checks the local dump and writes its runtime identity header.
package main

import (
	"crypto/sha256"
	"fmt"
	"os"
	"path/filepath"
)

const (
	size     = 512 * 1024
	original = "bf16c3c867c58e2ab061c70de9295b6930d63f29f81cc986f5ecae03e0ad18d2"
)

func prepare(image []byte) error {
	if len(image) != size || fmt.Sprintf("%x", sha256.Sum256(image)) != original {
		return fmt.Errorf("need the headerless 512 KiB US/Canada revision 0 dump (SHA-256 %s)", original)
	}
	return nil
}

func main() {
	if len(os.Args) != 3 {
		fmt.Fprintln(os.Stderr, "usage: prepare path/to/f-zero.sfc temporary-directory")
		os.Exit(2)
	}
	image, err := os.ReadFile(os.Args[1])
	if err == nil {
		err = prepare(image)
	}
	if err == nil {
		header := fmt.Sprintf("#define FZERO_ROM_SHA256 %q\n", original)
		err = os.WriteFile(filepath.Join(os.Args[2], "rom_hash.h"), []byte(header), 0600)
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "prepare:", err)
		os.Exit(1)
	}
}
