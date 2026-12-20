package core

import (
	"os"
	"path/filepath"
	"testing"
)

// Remover um dispositivo não pode perder versões, anotações nem capas, e ele pode voltar depois.
func TestRemoveDevice(t *testing.T) {
	dir := t.TempDir()
	set := func(c *Config) { c.VaultKind, c.VaultPath = "folder", dir }
	a, b := mk(t, "PC", set), mk(t, "Switch", set)
	save := func(d dev, s string) { w(t, filepath.Join(d.s, "ULUS10041A", "S.BIN"), s) }
	save(b, "um")
	ok(t, b.Push("ppsspp", "ULUS10041"))
	save(b, "dois")
	ok(t, b.Push("ppsspp", "ULUS10041"))
	if s := a.st(t); s != CloudOnly {
		t.Fatal(s)
	}
	it, _, _, _, _ := a.Items()
	note, pin := "chefe", true
	ok(t, b.Mark(it[0].Revs[1].ID, &pin, &note, false))
	id := b.Config().DeviceID
	ok(t, a.RemoveDevice(id))
	if err := a.RemoveDevice(id); err == nil {
		t.Fatal("removeu duas vezes")
	}
	if err := a.RemoveDevice(a.Config().DeviceID); err == nil {
		t.Fatal("removeu a si mesmo")
	}
	ok(t, a.Refresh())
	it, _, _, devs, _ := a.Items()
	if len(devs) != 1 || len(it) != 1 || len(it[0].Revs) != 2 {
		t.Fatal(len(devs), len(it), it[0].Revs)
	}
	if r := it[0].Revs[1]; r.Device != "Switch" || r.Note != "chefe" || !r.Pinned {
		t.Fatalf("%+v", r)
	}
	ok(t, a.Pull("ppsspp", "ULUS10041", it[0].Revs[1].ID))
	if s := rd(filepath.Join(a.s, "ULUS10041A", "S.BIN")); s != "um" {
		t.Fatal(s)
	}
	// O Switch volta: recomeça com o diário vazio e enxerga o histórico inteiro.
	if s := b.st(t); s != CloudNewer {
		t.Fatal(s)
	}
	ok(t, b.Pull("ppsspp", "ULUS10041", ""))
	save(b, "tres")
	ok(t, b.Push("ppsspp", "ULUS10041"))
	if s := a.st(t); s != CloudNewer {
		t.Fatal(s)
	}
	// Queda no meio da remoção: as mesmas versões em dois diários não podem aparecer em dobro.
	j, _ := os.ReadFile(filepath.Join(dir, "devices", id+".json"))
	ok(t, a.RemoveDevice(id))
	w(t, filepath.Join(dir, "devices", id+".json"), string(j))
	ok(t, a.Refresh())
	it, _, _, _, _ = a.Items()
	if len(it[0].Revs) != 4 {
		t.Fatal(len(it[0].Revs))
	}
}

// A lista abre na hora com a última cópia, mas nenhuma ação usa essa cópia.
func TestSnapshot(t *testing.T) {
	dir := t.TempDir()
	g, err := NewEngine(dir)
	ok(t, err)
	if g.recall() {
		t.Fatal("não havia cópia")
	}
}
