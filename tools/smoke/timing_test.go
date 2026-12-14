package main

import (
	"crypto/sha256"
	"encoding/binary"
	"fmt"
	"math"
	"strings"
	"testing"
)

func TestRaceSound(t *testing.T) {
	const csv = "arm9_timestamp,boundary\n0,0\n67027964,1059\n134055928,1141\n"
	pcm := make([]byte, audioHz*4*3)
	// A steady offset, one click, and a second of audio before the race.
	for i := 0; i < len(pcm); i += 4 {
		pcm[i] = 96
		if i < audioHz*4 && i%8 == 0 {
			pcm[i] = 0
		}
	}
	pcm[audioHz*5] = 0
	check := func(b []byte) error { return checkRaceSound(strings.NewReader(csv), b, 1009) }
	if !sustainedSound(pcm) || check(pcm) == nil {
		t.Fatal("pre-race sound masked a silent race")
	}
	tone := func(second int, hz float64) {
		for i := 0; i < audioHz; i++ {
			x := int16(2000 * math.Sin(2*math.Pi*hz*float64(i)/audioHz))
			binary.LittleEndian.PutUint16(pcm[(second*audioHz+i)*4:], uint16(x))
		}
	}
	tone(1, 1100)
	tone(2, 1100)
	if check(pcm) == nil {
		t.Fatal("engine without music passed")
	}
	tone(1, 130.5)
	if check(pcm) == nil {
		t.Fatal("missing second note passed")
	}
	tone(2, 174.5)
	if err := check(pcm); err != nil {
		t.Fatal(err)
	}
	if check(pcm[:audioHz*8]) == nil {
		t.Fatal("accepted truncated capture")
	}
}

func TestGuestClock(t *testing.T) {
	const header = "arm9_timestamp,boundary,display_frame\n"
	summary, err := raceTiming(strings.NewReader(header+"50,0,1\n100,1,3\n67028064,2,8\n268111956,3,15\n"), 1, 3)
	if err != nil || !strings.Contains(summary, "0.50 guest fps, 2000.00 ms mean, 3000.00 ms p95") {
		t.Fatal(summary, err)
	}
	for _, rows := range []string{"", "40,1,1\n50,3,2\n", "40,1,1\n40,2,2\n", "40,1,1\n50,2,2\n50,2,3\n"} {
		if _, err := raceTiming(strings.NewReader(header+rows), 1, 3); err == nil {
			t.Fatalf("accepted incomplete or invalid sample %q", rows)
		}
	}
}

func TestRefreshCadenceAndWork(t *testing.T) {
	const header = "boundary,arm9_timestamp,display_frame,model_cycles\n"
	const first = "0,100,2,10\n"
	summary, err := raceTiming(strings.NewReader(header+first+"1,67028064,3,33513992\n2,134056028,5,50270983\n"), 0, 2)
	if err != nil || !strings.Contains(summary, "in 1/2 intervals") ||
		!strings.Contains(summary, "375.00 ms mean, 500.00 ms p95, 500.00 ms max") {
		t.Fatal(summary, err)
	}
	for _, row := range []string{"1,110,1,13", "1,110,2,9", "1,110,?,10", "1,110,3,?"} {
		if _, err := raceTiming(strings.NewReader(header+first+row+"\n"), 0, 1); err == nil {
			t.Fatalf("accepted %q", row)
		}
	}
}

func TestDriveInputs(t *testing.T) {
	rec := driveInputs()
	if len(rec) != 8*drive.frame || fmt.Sprintf("%x", sha256.Sum256(rec)) != "72e18b988cc52889c459c871a776f0151db5cb14d6d2435a9ef314d6cbe68250" {
		t.Fatal("drive input differs from the captured guest frames")
	}
	if err := checkDriveStates(strings.NewReader("boundary,wram_fnv64\n0,0000\n")); err == nil {
		t.Fatal("accepted truncated WRAM history")
	}
}

func TestDrivingWindow(t *testing.T) {
	var b strings.Builder
	b.WriteString("boundary,arm9_timestamp,model_cycles\n")
	var total int
	for i := 0; i <= 121; i++ {
		fmt.Fprintf(&b, "%d,%d,%d\n", i, i, total)
		total += 67028
		if i == 0 || i == 120 {
			total += 6702800
		}
	}
	report, err := raceTiming(strings.NewReader(b.String()), 0, 121)
	if err != nil || !strings.Contains(report, "2 intervals above 16.715 ms, 2.67 ms worst 60-frame average") {
		t.Fatal(report, err)
	}
}
