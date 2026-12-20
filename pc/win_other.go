//go:build !windows

package main

import (
	"fmt"
	"os"
	"os/exec"
)

func show(url string, _ bool, _ string) bool {
	fmt.Println("Abra no navegador:", url)
	exec.Command("xdg-open", url).Start()
	return false
}
func openURL(u string) { exec.Command("xdg-open", u).Start() }
func message(s string) { fmt.Fprintln(os.Stderr, s) }
func console()         {}
func autostart(bool)   {}
