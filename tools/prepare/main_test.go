package main

import (
	"bytes"
	"testing"
)

func TestRejectUnverifiedImage(t *testing.T) {
	for _, n := range []int{0, size, size + 512} {
		buf := make([]byte, n)
		copy(buf, []byte{0x4b, 0x20, 0x34, 0x92})
		before := bytes.Clone(buf)
		if prepare(buf) == nil || !bytes.Equal(buf, before) {
			t.Fatalf("accepted or touched %d bytes", n)
		}
	}
}
