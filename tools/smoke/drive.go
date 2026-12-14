package main

import (
	"crypto/sha256"
	"encoding/binary"
	"encoding/csv"
	"fmt"
	"io"
	"slices"
	"strconv"
)

// Recorded at the game pad callback on a clean save. Keep only changes to
// the held SNES buttons. No game data, save state or host time is needed.
var drive = checkpoint{"drive", 3050, 10852, 5300,
	"2e8cc7c7b96f554a770f97c6cd8502e91866f5ed5bae75570a4c2388213fd996",
	"5a41963c0d3bfbce3c0bd4c8252d1f744f191bfe3ffa808f7e4760ccd9c69585"}

func driveInputs() []byte {
	changes := [...]struct {
		frame int
		pad   uint32
	}{
		{0, 0x0}, {117, 0x1}, {123, 0x0}, {193, 0x1}, {199, 0x0},
		{218, 0x1}, {223, 0x0}, {235, 0x1}, {241, 0x0}, {275, 0x1},
		{282, 0x0}, {290, 0x1}, {297, 0x0}, {308, 0x1}, {315, 0x0},
		{324, 0x1}, {331, 0x0}, {667, 0x1}, {788, 0x81}, {795, 0x1},
		{815, 0x41}, {825, 0x1}, {847, 0x81}, {853, 0x1}, {886, 0x81},
		{893, 0x1}, {1045, 0x81}, {1051, 0x1}, {1082, 0x41}, {1085, 0x1},
		{1168, 0x81}, {1184, 0x1}, {1186, 0x81}, {1200, 0x1}, {1211, 0x41},
		{1229, 0x1}, {1237, 0x81}, {1251, 0x1}, {1378, 0x81}, {1406, 0x1},
		{1443, 0x41}, {1451, 0x1}, {1502, 0x81}, {1508, 0x1}, {1535, 0x41},
		{1542, 0x1}, {1562, 0x81}, {1581, 0x80}, {1605, 0x81}, {1616, 0x1},
		{1632, 0x41}, {1651, 0x1}, {1667, 0x81}, {1675, 0x1}, {1690, 0x81},
		{1695, 0x1}, {1798, 0x41}, {1802, 0x1}, {1829, 0x21}, {1877, 0x1},
		{1929, 0x81}, {1934, 0x1}, {1960, 0x81}, {1970, 0x80}, {1993, 0x81},
		{1998, 0x1}, {2010, 0x41}, {2032, 0x1}, {2040, 0x81}, {2056, 0x1},
		{2087, 0x41}, {2103, 0x40}, {2120, 0x41}, {2123, 0x1}, {2129, 0x81},
		{2148, 0x1}, {2164, 0x41}, {2173, 0x1}, {2218, 0x81}, {2231, 0x1},
		{2279, 0x81}, {2285, 0x1}, {2350, 0x41}, {2354, 0x1}, {2404, 0x41},
		{2409, 0x1}, {2423, 0x41}, {2438, 0x1}, {2448, 0x81}, {2467, 0x80},
		{2509, 0x81}, {2531, 0x1}, {2740, 0x41}, {2744, 0x1}, {3029, 0x0},
	}
	rec := make([]byte, 0, 8*drive.frame)
	var pad uint32
	next := 0
	for i := 0; i < drive.frame; i++ {
		if next < len(changes) && changes[next].frame == i {
			pad = changes[next].pad
			next++
		}
		rec = binary.LittleEndian.AppendUint32(rec, uint32(i))
		rec = binary.LittleEndian.AppendUint32(rec, pad)
	}
	return rec
}

// Compare the ordered WRAM history from the unaccelerated game, including
// the menus. The separate checkpoint covers RAM after the final frame.
func checkDriveStates(input io.Reader) error {
	r := csv.NewReader(input)
	header, err := r.Read()
	if err != nil {
		return err
	}
	frame, ram := slices.Index(header, "boundary"), slices.Index(header, "wram_fnv64")
	if frame < 0 || ram < 0 {
		return fmt.Errorf("missing guest WRAM or frame counter")
	}
	h := sha256.New()
	for i := 0; i < drive.frame; i++ {
		row, err := r.Read()
		if err != nil || row[frame] != strconv.Itoa(i) {
			return fmt.Errorf("missing WRAM sample at guest boundary %d", i)
		}
		fmt.Fprintln(h, row[ram])
	}
	if _, err := r.Read(); err != io.EOF {
		return fmt.Errorf("extra guest boundaries after drive")
	}
	if got := fmt.Sprintf("%x", h.Sum(nil)); got != "bdfc5ef257d6d751f6d80eb1b03e2d850c30d28734015bb2e1afec0e1cd8ef5c" {
		return fmt.Errorf("drive WRAM history mismatch, got %s", got)
	}
	return nil
}
