package main

import (
	"slices"
	"strings"
	"testing"
)

func TestChoose(t *testing.T) {
	// A small helper with fewer static callers can still beat a large one.
	// Dedicated sections and data pointers must never compete for this budget.
	const a = "sr_compact_op_aa"
	const b = "sr_compact_macro_bb"
	const c = "sr_compact_op_cc"
	const d = "sr_compact_op_dd"
	symbol := func(name, size string) string { return "0000 g F .text." + name + " " + size + " " + name + "\n" }
	calls := func(name string, n int) string { return strings.Repeat("0010 R_ARM_THM_CALL "+name+"\n", n) }
	dump := symbol(b, "40") + symbol(c, "11") + symbol(a, "11") + "0000 g F .itcm.status 0008 " + d + "\n" +
		calls(b, 5) + calls(c, 4) + calls(a, 4) + calls(d, 20) + strings.Repeat("0000 R_ARM_ABS32 "+b+"\n", 20)
	for _, test := range []struct {
		budget, used int
		want         []string
	}{
		{19, 0, nil}, {20, 20, []string{a}}, {64, 40, []string{a, c}}, {104, 104, []string{a, c, b}},
	} {
		got, used, err := choose([]byte(dump), test.budget)
		if err != nil || used != test.used || !slices.Equal(got, test.want) {
			t.Errorf("budget %d yielded %v, %d, %v", test.budget, got, used, err)
		}
	}
}
