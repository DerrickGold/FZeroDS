package main

import (
	"encoding/binary"
	"encoding/csv"
	"fmt"
	"io"
	"math"
	"slices"
	"strconv"
)

const (
	arm9Hz    = 67_027_964.0 // melonDS guest CSV arm9_timestamp
	audioHz   = 48_000
	raceStart = 1035
)

// Require five consecutive 100 ms blocks with varying samples. A startup
// click, DC offset or isolated menu beep must not pass a silent replay.
func sustainedSound(pcm []byte) bool {
	const block = audioHz / 10 * 4
	active := 0
	for ; len(pcm) >= block; pcm = pcm[block:] {
		changes := 0
		for i := 4; i < block; i += 2 {
			d := int(int16(binary.LittleEndian.Uint16(pcm[i:]))) - int(int16(binary.LittleEndian.Uint16(pcm[i-4:])))
			if d > 8 || d < -8 {
				changes++
			}
		}
		if changes < 100 {
			active = 0
			continue
		}
		active++
		if active >= 5 {
			return true
		}
	}
	return false
}

// Project a half second of the mono mix onto one frequency. A running
// engine passes a silence check even if the opening bass line is missing.
func toneShare(pcm []byte, hz float64) float64 {
	var energy, re, im float64
	for i := 0; i < len(pcm); i += 4 {
		l := int16(binary.LittleEndian.Uint16(pcm[i:]))
		r := int16(binary.LittleEndian.Uint16(pcm[i+2:]))
		x := float64(l) + float64(r)
		s, c := math.Sincos(2 * math.Pi * hz * float64(i/4) / audioHz)
		energy += x * x
		re += c * x
		im += s * x
	}
	if energy == 0 {
		return 0
	}
	return 2 * (re*re + im*im) / (energy * float64(len(pcm)/4))
}

// Locate both notes by guest frame, allowing variable boot/loading time.
// Both exceed one third of the energy in an independent SNES capture.
func checkRaceSound(input io.Reader, pcm []byte, goFrame int) error {
	r := csv.NewReader(input)
	header, err := r.Read()
	if err != nil {
		return err
	}
	frame, stamp := slices.Index(header, "boundary"), slices.Index(header, "arm9_timestamp")
	if frame < 0 || stamp < 0 {
		return fmt.Errorf("missing guest audio timing columns")
	}
	for i, hz := range []float64{130.5, 174.5} {
		target := goFrame + 50 + i*82
		for {
			row, err := r.Read()
			if err != nil {
				return fmt.Errorf("looking for race audio at frame %d: %w", target, err)
			}
			if row[frame] != strconv.Itoa(target) {
				continue
			}
			ticks, err := strconv.ParseUint(row[stamp], 10, 64)
			if err != nil {
				return err
			}
			const samples = audioHz / 2
			offset := uint64(float64(ticks) * audioHz / arm9Hz)
			if offset+samples > uint64(len(pcm)/4) {
				return fmt.Errorf("truncated race audio at frame %d", target)
			}
			window := pcm[offset*4 : (offset+samples)*4]
			if share := toneShare(window, hz); !sustainedSound(window) || share < 1.0/3 {
				return fmt.Errorf("weak race music at frame %d: %.1f Hz accounts for %.1f%% of energy", target, hz, 100*share)
			}
			break
		}
	}
	return nil
}

type counter struct {
	previous, total uint64
	changes         []uint64
}

func (c *counter) sample(value string, first bool) error {
	v, err := strconv.ParseUint(value, 10, 64)
	if err != nil || (!first && v < c.previous) {
		return fmt.Errorf("invalid or decreasing counter %q", value)
	}
	if !first {
		c.changes = append(c.changes, v-c.previous)
		c.total += v - c.previous
	}
	c.previous = v
	return nil
}

func (c *counter) timing() (mean, p95, peak float64) {
	slices.Sort(c.changes)
	n := len(c.changes)
	const ms = 1000 / arm9Hz
	return float64(c.total) / float64(n) * ms, float64(c.changes[(95*n-1)/100]) * ms, float64(c.changes[n-1]) * ms
}

// Count completed game frames, including DS presentation waits, independently
// of how many display refreshes or seconds on the host the interpreter used.
func raceTiming(input io.Reader, start, end int) (string, error) {
	r := csv.NewReader(input)
	header, err := r.Read()
	if err != nil {
		return "", err
	}
	frame := slices.Index(header, "boundary")
	stamp := slices.Index(header, "arm9_timestamp")
	if frame < 0 || stamp < 0 || end <= start {
		return "", fmt.Errorf("invalid guest CSV or window")
	}
	display := slices.Index(header, "display_frame")
	model := slices.Index(header, "model_cycles")
	var elapsed, refreshes, work counter
	for expected := start; expected <= end; {
		row, err := r.Read()
		if err == io.EOF {
			return "", fmt.Errorf("incomplete race window through boundary %d", end)
		}
		if err != nil {
			return "", err
		}
		n, err := strconv.Atoi(row[frame])
		if err != nil {
			return "", err
		}
		if n < start && expected == start {
			continue
		}
		first := expected == start
		if n != expected || elapsed.sample(row[stamp], first) != nil ||
			(!first && elapsed.changes[len(elapsed.changes)-1] == 0) {
			return "", fmt.Errorf("missing or invalid guest boundary near %d", n)
		}
		if display >= 0 {
			if err := refreshes.sample(row[display], first); err != nil {
				return "", fmt.Errorf("display_frame at %d: %w", n, err)
			}
		}
		if model >= 0 {
			if err := work.sample(row[model], first); err != nil {
				return "", fmt.Errorf("model_cycles at %d: %w", n, err)
			}
		}
		expected++
	}
	mean, p95, _ := elapsed.timing()
	summary := fmt.Sprintf("Grand Prix %d–%d, %d intervals, %.2f guest fps, %.2f ms mean, %.2f ms p95", start, end, end-start, 1000/mean, mean, p95)
	if display >= 0 {
		single := 0
		for _, delta := range refreshes.changes {
			if delta == 1 {
				single++
			}
		}
		summary += fmt.Sprintf("\n  One refresh per game frame in %d/%d intervals", single, end-start)
	}
	if model >= 0 {
		// Compute in order before timing sorts the interval samples.
		over := 0
		var sum, worst uint64
		for i, v := range work.changes {
			if float64(v)*1000/arm9Hz > 16.715 {
				over++
			}
			sum += v
			if i >= 60 {
				sum -= work.changes[i-60]
			}
			if i >= 59 && sum > worst {
				worst = sum
			}
		}
		avg, p95, peak := work.timing()
		summary += fmt.Sprintf("\n  Modeled ARM9 work %.2f ms mean, %.2f ms p95, %.2f ms max", avg, p95, peak)
		if len(work.changes) >= 60 {
			summary += fmt.Sprintf("\n  %d intervals above 16.715 ms, %.2f ms worst 60-frame average", over, float64(worst)*1000/(60*arm9Hz))
		}
	}
	return summary, nil
}
