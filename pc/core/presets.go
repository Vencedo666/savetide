package core

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

// Preset descreve um emulador conhecido. Para adicionar outro, basta uma linha nova em Presets.
type Preset struct {
	ID    string          `json:"id"`
	Name  string          `json:"name"`
	Kind  string          `json:"kind"`
	Procs []string        `json:"-"` // programas que não podem estar abertos na hora de baixar
	Find  func() []string `json:"-"`
	Found string          `json:"found"`
}

func docs(p ...string) string {
	h, _ := os.UserHomeDir()
	for _, d := range []string{"Documents", "OneDrive/Documents", "OneDrive/Documentos"} {
		f := filepath.Join(append([]string{h, filepath.FromSlash(d)}, p...)...)
		if isDir(f) {
			return f
		}
	}
	return filepath.Join(append([]string{h, "Documents"}, p...)...)
}

func appdata(env string, p ...string) string {
	if d := os.Getenv(env); d != "" {
		return filepath.Join(append([]string{d}, p...)...)
	}
	return ""
}

func isDir(p string) bool { st, err := os.Stat(p); return p != "" && err == nil && st.IsDir() }

// appDirs procura pastas de programa com esse nome nos lugares comuns, para achar versões portáteis.
func appDirs(name string) []string {
	var dirs []string
	h, _ := os.UserHomeDir()
	bases := []string{os.Getenv("ProgramFiles"), os.Getenv("LOCALAPPDATA"), h, filepath.Join(h, "Downloads"), filepath.Join(h, "Desktop"), filepath.Join(h, ".config")}
	var emu []string
	for c := 'C'; c <= 'Z'; c++ {
		r := string(c) + `:\`
		bases = append(bases, r, r+"Games", r+"Jogos")
		emu = append(emu, r+"Emuladores", r+"Emulators", r+"Emulation", r+"Emulador", r+"Emulator")
	}
	emu = append(emu, filepath.Join(h, "Emuladores"), filepath.Join(h, "Emulators"), filepath.Join(h, "Emulation"))
	// Dentro de uma pasta de emuladores, olha também um nível abaixo (ex.: E:\Emuladores\.programas\PPSSPP).
	for _, b := range emu {
		es, _ := os.ReadDir(b)
		if len(es) == 0 {
			continue
		}
		bases = append(bases, b)
		for _, e := range es {
			if e.IsDir() && !strings.Contains(strings.ToLower(e.Name()), name) {
				bases = append(bases, filepath.Join(b, e.Name()))
			}
		}
	}
	for _, b := range bases {
		if !isDir(b) {
			continue
		}
		es, _ := os.ReadDir(b)
		for _, e := range es {
			if strings.Contains(strings.ToLower(e.Name()), name) {
				dirs = append(dirs, filepath.Join(b, e.Name()))
			}
		}
	}
	return dirs
}

// pspRoots procura o "cartão de memória" do PPSSPP, inclusive em versões portáteis.
func pspRoots() []string {
	out := []string{docs("PPSSPP")}
	for _, d := range appDirs("ppsspp") {
		out = append(out, pspCards(d)...)
	}
	return out
}

// pspCards diz onde um PPSSPP instalado em d pode guardar o cartão de memória.
func pspCards(d string) (out []string) {
	// installed.txt pode apontar para outra pasta; sem ele, fica em "memstick".
	if b, err := os.ReadFile(filepath.Join(d, "installed.txt")); err == nil {
		if t := strings.TrimSpace(strings.TrimPrefix(string(b), "\ufeff")); t != "" {
			out = append(out, t)
		}
	}
	return append(out, filepath.Join(d, "memstick"), d)
}

// CleanFolder entende um endereço digitado ou colado: com aspas, com %APPDATA%, ou apontando para um arquivo.
func CleanFolder(s string) (string, error) {
	s = strings.TrimSpace(strings.Trim(strings.TrimSpace(s), "\"'"))
	s = envRef.ReplaceAllStringFunc(s, func(v string) string {
		if e := os.Getenv(strings.Trim(v, "%")); e != "" {
			return e
		}
		return v
	})
	if len(s) == 2 && s[1] == ':' {
		s += string(filepath.Separator)
	}
	if !filepath.IsAbs(s) {
		return "", errors.New("escreva o endereço completo da pasta, começando pelo disco")
	}
	s = filepath.Clean(s)
	st, err := os.Stat(s)
	if err != nil {
		return "", fmt.Errorf("pasta não encontrada: %s", s)
	}
	if !st.IsDir() {
		s = filepath.Dir(s)
	}
	return s, nil
}

var envRef = regexp.MustCompile(`%[^%\\/]+%`)

// SavesInside aceita a pasta do próprio PPSSPP (ou do cartão de memória) e devolve a pasta de saves dentro dela.
func SavesInside(id, p string) string {
	if id == "switch" {
		return SwitchBase(p)
	}
	sub := map[string]string{"ppsspp": "SAVEDATA", "ppsspp-states": "PPSSPP_STATE"}[id]
	if sub == "" || strings.EqualFold(filepath.Base(p), sub) {
		return p
	}
	c := []string{filepath.Join(p, sub)}
	for _, r := range pspCards(p) {
		c = append(c, filepath.Join(r, "PSP", sub))
	}
	for _, d := range c {
		if isDir(d) {
			return d
		}
	}
	return p
}

func psp(sub string) func() []string {
	return func() []string {
		var o []string
		for _, r := range pspRoots() {
			o = append(o, filepath.Join(r, "PSP", sub))
		}
		return o
	}
}

func Presets() []Preset {
	ra := func() []string {
		return []string{appdata("APPDATA", "RetroArch", "saves"), `C:\RetroArch-Win64\saves`, `C:\RetroArch\saves`, `D:\RetroArch-Win64\saves`, `E:\RetroArch-Win64\saves`}
	}
	return []Preset{
		{ID: "ppsspp", Name: "PPSSPP", Kind: KindPSP, Procs: []string{"ppsspp"}, Find: psp("SAVEDATA")},
		{ID: "ppsspp-states", Name: "PPSSPP save states", Kind: KindPSP, Procs: []string{"ppsspp"}, Find: psp("PPSSPP_STATE")},
		{ID: "retroarch", Name: "RetroArch", Kind: KindFiles, Procs: []string{"retroarch"}, Find: ra},
		{ID: "duckstation", Name: "DuckStation", Kind: KindFiles, Procs: []string{"duckstation"}, Find: func() []string {
			return []string{docs("DuckStation", "memcards"), appdata("LOCALAPPDATA", "DuckStation", "memcards")}
		}},
		{ID: "pcsx2", Name: "PCSX2", Kind: KindFiles, Procs: []string{"pcsx2"}, Find: func() []string { return []string{docs("PCSX2", "memcards")} }},
		{ID: "dolphin-gc", Name: "Dolphin (GameCube)", Kind: KindSingle, Procs: []string{"dolphin"}, Find: func() []string {
			o := []string{docs("Dolphin Emulator", "GC"), appdata("APPDATA", "Dolphin Emulator", "GC")}
			for _, d := range appDirs("dolphin") {
				o = append(o, filepath.Join(d, "User", "GC"))
			}
			return o
		}},
		{ID: "switch", Name: "Jogos do Switch", Kind: KindSwitch, Procs: []string{"ryujinx", "yuzu", "eden", "citron", "sudachi", "suyu"}, Find: func() []string {
			var o []string
			for _, d := range switchRoots() {
				if switchLayout(d) != "" {
					o = append(o, d)
				}
			}
			return o
		}},
		{ID: "melonds", Name: "melonDS", Kind: KindFiles, Procs: []string{"melonds"}, Find: func() []string { return nil }},
		{ID: "mgba", Name: "mGBA", Kind: KindFiles, Procs: []string{"mgba"}, Find: func() []string { return nil }},
	}
}

// Detect procura as pastas dos emuladores conhecidos.
func Detect() []Preset {
	ps := Presets()
	for i := range ps {
		for _, c := range ps[i].Find() {
			if isDir(c) {
				ps[i].Found = c
				break
			}
		}
	}
	return ps
}

// Running diz se o emulador está aberto agora.
func Running(id string) bool {
	for _, p := range Presets() {
		if p.ID != id {
			continue
		}
		for _, n := range processes() {
			for _, w := range p.Procs {
				if strings.HasPrefix(strings.ToLower(n), w) {
					return true
				}
			}
		}
	}
	return false
}
