// Command itcm fills a bounded amount of spare ARM9 instruction RAM from
// static call relocations. It never needs a replay, ROM or per-game PCs.
package main

import (
	"bytes"
	"fmt"
	"log"
	"os"
	"os/exec"
	"slices"
	"strconv"
	"strings"
)

type helper struct {
	name        string
	size, calls int
}

func choose(dump []byte, budget int) ([]string, int, error) {
	sizes := map[string]int{}
	calls := map[string]int{}
	for line := range bytes.SplitSeq(dump, []byte{'\n'}) {
		if !bytes.Contains(line, []byte("sr_compact_")) {
			continue
		}
		f := strings.Fields(string(line))
		name := f[len(f)-1]
		if !strings.HasPrefix(name, "sr_compact_op_") && !strings.HasPrefix(name, "sr_compact_macro_") {
			continue
		}
		switch len(f) {
		case 3:
			switch f[1] {
			case "R_ARM_THM_CALL", "R_ARM_CALL", "R_ARM_THM_JUMP24", "R_ARM_JUMP24":
				calls[name]++
			}
		case 6:
			// Only .text.<symbol> can be moved by the platform's itcm-objects
			// command. Exclude functions already assigned to dedicated sections.
			if f[1] != "g" || f[2] != "F" || f[3] != ".text."+name {
				continue
			}
			n, err := strconv.ParseUint(f[4], 16, 32)
			if err != nil {
				return nil, 0, err
			}
			sizes[name] = int(n)
		}
	}
	var list []helper
	for name, size := range sizes {
		if size > 0 && calls[name] >= 4 {
			list = append(list, helper{name, size, calls[name]})
		}
	}
	// Score by references / sqrt(bytes), with a one-cache-line minimum.
	// Use integer cross products and break ties by name for reproducibility.
	slices.SortFunc(list, func(a, b helper) int {
		left := int64(a.calls) * int64(a.calls) * int64(max(b.size, 32))
		right := int64(b.calls) * int64(b.calls) * int64(max(a.size, 32))
		if left > right {
			return -1
		}
		if left < right {
			return 1
		}
		return strings.Compare(a.name, b.name)
	})
	var picked []string
	used := 0
	for _, h := range list {
		size := (h.size + 3) &^ 3
		if size <= budget-used {
			picked = append(picked, h.name)
			used += size
		}
	}
	return picked, used, nil
}

func main() {
	log.SetFlags(0)
	if len(os.Args) != 3 {
		log.Fatal("usage: itcm archive output-list")
	}
	cmd := exec.Command("arm-none-eabi-objdump", "-tr", os.Args[1])
	cmd.Stderr = os.Stderr
	dump, err := cmd.Output()
	if err != nil {
		log.Fatal(err)
	}
	// Leave space for ARM/Thumb veneers and link-time section alignment.
	names, used, err := choose(dump, 3900)
	if err != nil {
		log.Fatal(err)
	}
	if len(names) == 0 {
		log.Fatal("no relocatable compact helpers found in the ARM9 archive")
	}
	if err := os.WriteFile(os.Args[2], []byte(strings.Join(names, "\n")+"\n"), 0600); err != nil {
		log.Fatal(err)
	}
	fmt.Printf("ITCM selected %d shared helpers in %d bytes\n", len(names), used)
}
