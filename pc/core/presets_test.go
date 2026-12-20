package core

import (
	"os"
	"path/filepath"
	"testing"
)

func TestFolders(t *testing.T) {
	r := t.TempDir()
	app := filepath.Join(r, ".programas", "PPSSPP")
	sd := filepath.Join(app, "memstick", "PSP", "SAVEDATA")
	os.MkdirAll(sd, 0o755)
	exe := filepath.Join(app, "PPSSPP.exe")
	os.WriteFile(exe, nil, 0o644)
	t.Setenv("RAIZ", r)
	for in, want := range map[string]string{`"` + app + `"`: app, "  " + app + "/ ": app, exe: app, "%RAIZ%/.programas": filepath.Join(r, ".programas")} {
		if g, err := CleanFolder(in); err != nil || g != want {
			t.Errorf("%q: %q %v", in, g, err)
		}
	}
	for _, in := range []string{"", "PPSSPP", filepath.Join(r, "nada")} {
		if _, err := CleanFolder(in); err == nil {
			t.Errorf("%q deveria falhar", in)
		}
	}
	for _, p := range []string{app, filepath.Join(app, "memstick"), filepath.Join(app, "memstick", "PSP"), sd} {
		if g := SavesInside("ppsspp", p); g != sd {
			t.Errorf("%s -> %s", p, g)
		}
	}
	if g := SavesInside("mgba", app); g != app {
		t.Error(g)
	}
	t.Setenv("HOME", r)
	os.Rename(filepath.Join(r, ".programas"), filepath.Join(r, "x"))
	os.MkdirAll(filepath.Join(r, "Emuladores"), 0o755)
	os.Rename(filepath.Join(r, "x"), filepath.Join(r, "Emuladores", ".programas"))
	if f := Detect()[0].Found; f != filepath.Join(r, "Emuladores", ".programas", "PPSSPP", "memstick", "PSP", "SAVEDATA") {
		t.Errorf("busca automática: %q", f)
	}
}
