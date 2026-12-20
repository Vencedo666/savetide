//go:build !windows

package core

import (
	"os"
	"path/filepath"
	"strings"
)

func processes() []string {
	var out []string
	fs, _ := filepath.Glob("/proc/[0-9]*/comm")
	for _, f := range fs {
		if b, err := os.ReadFile(f); err == nil {
			out = append(out, strings.TrimSpace(string(b)))
		}
	}
	return out
}
