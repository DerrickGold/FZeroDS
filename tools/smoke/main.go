// Command smoke packages temporary input fixtures, then checks the stock
// melonDS runner's guest counters, work RAM, top screen and audio output.
package main

import (
	"bytes"
	"context"
	"crypto/sha256"
	"debug/elf"
	"encoding/binary"
	"fmt"
	"image/png"
	"log"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"time"
)

type checkpoint struct {
	name               string
	frame, irq, budget int
	wram, pixels       string
}

// The DS checkpoints use an empty save. Capture revised checkpoints with
// game HLE disabled and the same registry, then verify the native path.
var routes = []checkpoint{
	{"title", 300, 1196, 1450,
		"15b257836fd7a73a094a1682eeaf777ffed898c93fe40c0c1caa0517e434d4e5",
		"eccb5c5e237fe5e39a40f608a67fd545c8bd56982b4487b129f9580b93dd2fb7"},
	{"grand-prix", 1300, 3496, 3000,
		"71ee3de4a0903689c9d76ef073aa64c56fa3e9f00685d0310b77d17596072012",
		"851bf663c6581222186ddff41d02ba4d9e35841dd0fcb5a088213b88a5669915"},
	{"attract", 1500, 5996, 3300,
		"ad22326bd7d5f25b730eff0cd394cf120eb3e1b94a432728bd4d81519c587158",
		"c3d7ab8cb662881972462de8708c97d13cfac7a01158d831aa505356eada2f62"},
}

// Keep the short route comparable with historical measurements. Holding
// B for another 1,000 frames also exercises the effect dispatch at $AE38.
var longRace = checkpoint{"grand-prix", 2300, 7496, 3900,
	"17756f0f8da298fcc46fb8210961911ac82bd29e04212a4d56c6c4f691d629ee",
	"a94cb7be044d374aab4f3a8660fba8dc29c452ff87f2e0c445857a7973e9c014"}

func inputs(frames int) []byte {
	var rec []byte
	for i := 0; i < frames; i++ {
		var pad uint32
		switch i {
		case 300, 370, 440, 510, 580:
			pad = 8 // Start through the default menus
		default:
			if i >= 630 {
				pad = 1
			} // hold B
		}
		rec = binary.LittleEndian.AppendUint32(rec, uint32(i))
		rec = binary.LittleEndian.AppendUint32(rec, pad)
	}
	return rec
}

func top(path string) ([]byte, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	img, err := png.Decode(f)
	if err != nil {
		return nil, err
	}
	if img.Bounds().Dx() != 256 || img.Bounds().Dy() < 192 {
		return nil, fmt.Errorf("unexpected screenshot dimensions %v", img.Bounds())
	}
	rgb := make([]byte, 0, 256*192*3)
	for y := 0; y < 192; y++ {
		for x := 0; x < 256; x++ {
			r, g, b, _ := img.At(x, y).RGBA()
			rgb = append(rgb, byte(r>>8), byte(g>>8), byte(b>>8))
		}
	}
	return rgb, nil
}

const arm9 = "build/game/game.elf"

func run(test checkpoint, root, runner, rom string, sym map[string]uint64, bench bool) error {
	dir := filepath.Join(root, test.name)
	nitro := filepath.Join(dir, "nitrofs")
	if err := os.MkdirAll(nitro, 0700); err != nil {
		return err
	}
	if err := os.Symlink(rom, filepath.Join(nitro, "rom.sfc")); err != nil {
		return err
	}
	if err := os.WriteFile(filepath.Join(nitro, "checkpoint.bin"), binary.LittleEndian.AppendUint32(nil, uint32(test.frame)), 0600); err != nil {
		return err
	}
	if test.name == "grand-prix" || test == drive {
		var rec []byte
		if test == drive {
			rec = driveInputs()
		} else {
			rec = inputs(test.frame)
		}
		if err := os.WriteFile(filepath.Join(nitro, "replay.rec"), rec, 0600); err != nil {
			return err
		}
	}
	cart := filepath.Join(dir, "check.nds")
	pack := exec.Command("sh", "snesrecomp-nds/tools/pack_cartridge.sh", cart, arm9, "build/arm7-stock/arm7.elf", nitro)
	if out, err := pack.CombinedOutput(); err != nil {
		return fmt.Errorf("pack: %w\n%s", err, out)
	}

	args := []string{cart, "--no-jit", "--ram", "0", "--headless", "--frames", strconv.Itoa(test.budget),
		"--shot", "screen.png", "--wav", "audio.wav", "--dump", fmt.Sprintf("%#x:131072:wram.bin", sym["g_ram"])}
	if bench {
		args = append(args, "--arm9-cache", "timed", "--guest-frame-pc", fmt.Sprintf("%#x", sym["RtlRunFrame"]&^1), "--guest-csv", "guest.csv")
	}
	if test == drive {
		args = append(args, "--guest-wram", fmt.Sprintf("%#x", sym["g_ram"]))
	}
	debug, game := sym["g_snesds_debug"], sym["g_fzero"]
	for _, check := range []struct {
		addr  uint64
		value int
	}{
		{debug, 0xa4da0001}, {debug + 4, test.frame}, {debug + 12, 524288}, {debug + 16, 0},
		{game, test.frame}, {game + 4, test.irq}, {game + 8, 0},
		// A missing indirect target can log once and return to the caller.
		// It need not reach the runner's error event or change the final image.
		{sym["g_trap_warning_count"], 0},
		{sym["g_snesds_apu7_stalls"], 0}, {sym["g_snesds_vblank_overruns"], 0},
	} {
		args = append(args, "--expect", fmt.Sprintf("%#x=%#x", check.addr, check.value))
	}
	ctx, cancel := context.WithTimeout(context.Background(), 4*time.Minute)
	defer cancel()
	cmd := exec.CommandContext(ctx, runner, args...)
	cmd.Dir = dir
	out, err := cmd.CombinedOutput()
	if err != nil {
		return fmt.Errorf("melonDS: %w\n%s", err, out)
	}
	if !bytes.Contains(out, []byte("main RAM 4 MB (mask 003FFFFF), JIT off")) {
		return fmt.Errorf("runner did not confirm 4 MiB interpreter mode")
	}
	ram, err := os.ReadFile(filepath.Join(dir, "wram.bin"))
	if err != nil {
		return err
	}
	if h := fmt.Sprintf("%x", sha256.Sum256(ram)); h != test.wram {
		return fmt.Errorf("WRAM mismatch, got %s", h)
	}
	rgb, err := top(filepath.Join(dir, "screen.png"))
	if err != nil {
		return err
	}
	if h := fmt.Sprintf("%x", sha256.Sum256(rgb)); h != test.pixels {
		return fmt.Errorf("top screen mismatch, got %s", h)
	}
	pcm, err := os.ReadFile(filepath.Join(dir, "audio.wav"))
	if err != nil {
		return err
	}
	// The runner writes a fixed 44-byte header followed by stereo s16.
	if len(pcm) < 44 || string(pcm[:4]) != "RIFF" || binary.LittleEndian.Uint16(pcm[22:]) != 2 ||
		binary.LittleEndian.Uint32(pcm[24:]) != audioHz || binary.LittleEndian.Uint16(pcm[34:]) != 16 ||
		!sustainedSound(pcm[44:]) {
		return fmt.Errorf("missing or silent audio capture, or unexpected PCM format")
	}
	if bench {
		if !bytes.Contains(out, []byte("[arm9-cache timed]")) {
			return fmt.Errorf("runner did not confirm timed ARM9 caches")
		}
		f, err := os.Open(filepath.Join(dir, "guest.csv"))
		if err != nil {
			return err
		}
		defer f.Close()
		start, end := raceStart, test.frame-1
		if test == drive {
			if err := checkDriveStates(f); err != nil {
				return err
			}
			if _, err := f.Seek(0, 0); err != nil {
				return err
			}
			start, end = 755, 3000
		}
		report, err := raceTiming(f, start, end)
		if err != nil {
			return err
		}
		if _, err := f.Seek(0, 0); err != nil {
			return err
		}
		// First nonzero hundredths on the race clock in each fixture.
		goFrame := 1009
		if test == drive {
			goFrame = 737
		}
		if err := checkRaceSound(f, pcm[44:], goFrame); err != nil {
			return err
		}
		fmt.Println(report)
	}
	return nil
}

func main() {
	log.SetFlags(0)
	if len(os.Args) != 5 || (os.Args[4] != "smoke" && os.Args[4] != "bench" && os.Args[4] != "bench-long" && os.Args[4] != "bench-drive") {
		log.Fatal("usage: smoke temporary-directory melonds-stock original-rom smoke|bench|bench-long|bench-drive")
	}
	runner, err := exec.LookPath(os.Args[2])
	if err != nil {
		log.Fatal(err)
	}
	runner, err = filepath.Abs(runner)
	if err != nil {
		log.Fatal(err)
	}
	rom, err := filepath.Abs(os.Args[3])
	if err != nil {
		log.Fatal(err)
	}
	f, err := elf.Open(arm9)
	if err != nil {
		log.Fatal(err)
	}
	names, err := f.Symbols()
	f.Close()
	if err != nil {
		log.Fatal(err)
	}
	sym := make(map[string]uint64)
	for _, s := range names {
		sym[s.Name] = s.Value
	}
	for _, key := range []string{"g_snesds_debug", "g_fzero", "g_ram", "g_snesds_apu7_stalls", "g_snesds_vblank_overruns", "g_trap_warning_count"} {
		if sym[key] == 0 {
			log.Fatalf("missing ARM9 symbol %s", key)
		}
	}
	bench := os.Args[4] != "smoke"
	selected := routes
	switch os.Args[4] {
	case "bench":
		selected = routes[1:2]
	case "bench-long":
		selected = []checkpoint{longRace}
	case "bench-drive":
		selected = []checkpoint{drive}
	}
	if bench && sym["RtlRunFrame"] == 0 {
		log.Fatal("missing ARM9 symbol RtlRunFrame")
	}
	for _, t := range selected {
		if err := run(t, os.Args[1], runner, rom, sym, bench); err != nil {
			log.Fatalf("%s: %v", t.name, err)
		}
		fmt.Printf("PASS  %-12s frame %d, %d raster IRQs, WRAM, pixels and audio activity\n", t.name, t.frame, t.irq)
	}
}
