package main

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"syscall"
	"unsafe"

	webview2 "github.com/jchv/go-webview2"
	"golang.org/x/sys/windows/registry"
)

// show abre a janela e só volta quando ela fecha. Sem WebView2, cai no navegador (volta na hora).
func show(url string, browser bool, dir string) bool {
	if !browser {
		os.Setenv("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", "--autoplay-policy=no-user-gesture-required") // a música pode começar sem clique
		w := webview2.NewWithOptions(webview2.WebViewOptions{AutoFocus: true, DataPath: filepath.Join(dir, "janela"),
			WindowOptions: webview2.WindowOptions{Title: "SaveTide", Width: 1180, Height: 780, IconId: 1, Center: true}})
		if w != nil {
			defer w.Destroy()
			w.SetSize(760, 560, webview2.HintMin)
			w.Navigate(url)
			w.Run()
			return true
		}
	}
	exec.Command("rundll32", "url.dll,FileProtocolHandler", url).Start()
	return false
}

func openURL(u string) { exec.Command("rundll32", "url.dll,FileProtocolHandler", u).Start() }

func message(s string) {
	t, _ := syscall.UTF16PtrFromString(s)
	c, _ := syscall.UTF16PtrFromString("SaveTide")
	syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(t)), uintptr(unsafe.Pointer(c)), 0x10)
}

// console liga a saída de texto ao terminal que chamou o programa (para --help, --list, --sync).
func console() {
	k := syscall.NewLazyDLL("kernel32.dll")
	if r, _, _ := k.NewProc("AttachConsole").Call(uintptr(0xFFFFFFFF)); r != 0 {
		if f, err := os.OpenFile("CONOUT$", os.O_RDWR, 0); err == nil {
			k.NewProc("SetConsoleOutputCP").Call(65001)
			os.Stdout = f
			fmt.Println()
		}
	}
}

// autostart liga ou desliga a abertura junto com o Windows (só para este usuário).
func autostart(on bool) {
	k, _, err := registry.CreateKey(registry.CURRENT_USER, `Software\Microsoft\Windows\CurrentVersion\Run`, registry.SET_VALUE)
	if err != nil {
		return
	}
	defer k.Close()
	if exe, err := os.Executable(); on && err == nil {
		k.SetStringValue("SaveTide", `"`+exe+`" --background`)
	} else {
		k.DeleteValue("SaveTide")
	}
}
