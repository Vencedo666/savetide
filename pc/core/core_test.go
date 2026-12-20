package core

import (
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"golang.org/x/net/webdav"
)

func w(t *testing.T, p, s string) {
	t.Helper()
	os.MkdirAll(filepath.Dir(p), 0o755)
	if err := os.WriteFile(p, []byte(s), 0o644); err != nil {
		t.Fatal(err)
	}
}
func rd(p string) string { b, _ := os.ReadFile(p); return string(b) }
func ok(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}

type dev struct {
	*Engine
	s string
}

func mk(t *testing.T, name string, set func(*Config)) dev {
	g, err := NewEngine(t.TempDir())
	ok(t, err)
	s := filepath.Join(t.TempDir(), "SAVEDATA")
	os.MkdirAll(s, 0o755)
	ok(t, g.SetConfig(func(c *Config) error {
		c.DeviceName = name
		c.Emulators = []Emulator{{"ppsspp", "PPSSPP", KindPSP, s, true}}
		set(c)
		return nil
	}))
	return dev{g, s}
}
func (d dev) st(t *testing.T) string {
	t.Helper()
	ok(t, d.Refresh())
	it, _, _, _, err := d.Items()
	ok(t, err)
	if len(it) != 1 {
		t.Fatalf("esperava 1 jogo, veio %d", len(it))
	}
	return it[0].State
}

func flow(t *testing.T, set func(*Config)) {
	a, b := mk(t, "PC", set), mk(t, "Switch", set)
	want := func(d dev, s string) {
		t.Helper()
		if g := d.st(t); g != s {
			t.Fatalf("estado %s, esperado %s", g, s)
		}
	}
	f := "ULUS10041DATA00/SAVE.BIN"
	w(t, filepath.Join(a.s, f), "v1")
	w(t, filepath.Join(a.s, "ULUS10041SYS/CFG.BIN"), "cfg")
	want(a, LocalOnly)
	ok(t, a.Push("ppsspp", "ULUS10041"))
	want(a, Synced)
	want(b, CloudOnly)
	ok(t, b.Pull("ppsspp", "ULUS10041", ""))
	want(b, Synced)
	if rd(filepath.Join(b.s, f)) != "v1" || rd(filepath.Join(b.s, "ULUS10041SYS/CFG.BIN")) != "cfg" {
		t.Fatal("conteúdo")
	}
	// joga no Switch; o relógio do Switch está 10 anos atrasado de propósito
	w(t, filepath.Join(b.s, f), "v2")
	old := time.Now().AddDate(-10, 0, 0)
	os.Chtimes(filepath.Join(b.s, f), old, old)
	want(b, LocalNewer)
	ok(t, b.Push("ppsspp", "ULUS10041"))
	want(a, CloudNewer)
	r, err := a.SyncAll(true, true, true)
	ok(t, err)
	if r.Received != 1 || rd(filepath.Join(a.s, f)) != "v2" {
		t.Fatal("não baixou", r)
	}
	// os dois jogam: conflito, e o sincronizar tudo não mexe
	w(t, filepath.Join(a.s, f), "PC3")
	w(t, filepath.Join(b.s, f), "SW3")
	os.Remove(filepath.Join(b.s, "ULUS10041SYS/CFG.BIN"))
	ok(t, b.Push("ppsspp", "ULUS10041"))
	want(a, Conflict)
	r, _ = a.SyncAll(true, true, true)
	if r.Conflicts != 1 || r.Sent+r.Received != 0 || rd(filepath.Join(a.s, f)) != "PC3" {
		t.Fatal("conflito mexido", r)
	}
	// escolhe o do Switch: o do PC vai para o histórico e o arquivo removido some
	ok(t, a.Pull("ppsspp", "ULUS10041", ""))
	want(a, Synced)
	if rd(filepath.Join(a.s, f)) != "SW3" || isDir(filepath.Join(a.s, "ULUS10041SYS")) {
		t.Fatal("troca incompleta")
	}
	want(b, Synced)
	it, _, _, _, _ := a.Items()
	var v1, pc3 string
	for _, x := range it[0].Revs {
		if x.SavedAt != 0 && x.Device == "PC" && x.Auto {
			pc3 = x.ID
		}
	}
	v1 = it[0].Revs[len(it[0].Revs)-1].ID
	if pc3 == "" {
		t.Fatal("cópia automática não foi guardada")
	}
	// volta para a primeira versão; o Switch deve acompanhar
	ok(t, a.Pull("ppsspp", "ULUS10041", v1))
	if rd(filepath.Join(a.s, f)) != "v1" {
		t.Fatal("restaurar")
	}
	want(a, Synced)
	want(b, CloudNewer)
	ok(t, b.Pull("ppsspp", "ULUS10041", ""))
	if rd(filepath.Join(b.s, f)) != "v1" {
		t.Fatal("restaurar no switch")
	}
	// não deixa apagar a atual; apaga outra
	it, _, _, _, _ = b.Items()
	if b.Mark(it[0].Revs[0].ID, nil, nil, true) == nil {
		t.Fatal("apagou a atual")
	}
	ok(t, b.Mark(pc3, nil, nil, true))
	tr := true
	ok(t, b.Mark(v1, &tr, nil, false))
	b.SetConfig(func(c *Config) error { c.Keep = 2; return nil })
	for _, s := range []string{"a", "b", "c"} {
		w(t, filepath.Join(b.s, f), "x"+s)
		ok(t, b.Push("ppsspp", "ULUS10041"))
	}
	b.st(t)
	it, _, _, _, _ = b.Items()
	if len(it[0].Revs) != 3 { // 2 mais novas + a fixada
		t.Fatal("limpeza", len(it[0].Revs))
	}
	ok(t, b.Pull("ppsspp", "ULUS10041", v1)) // o zip compartilhado continua lá
	// apagado de propósito não volta sozinho
	want(a, Synced) // "a" nunca saiu da v1: conteúdo igual, nada a fazer
	os.RemoveAll(a.s)
	os.MkdirAll(a.s, 0o755)
	r, _ = a.SyncAll(true, true, true)
	if r.Received != 0 {
		t.Fatal("ressuscitou")
	}
	// pasta sumiu: não pode concluir nada
	os.RemoveAll(a.s)
	r, _ = a.SyncAll(true, true, true)
	if r.Received+r.Sent != 0 {
		t.Fatal("agiu sem pasta")
	}
}

func TestFolder(t *testing.T) {
	v := filepath.Join(t.TempDir(), "cofre")
	flow(t, func(c *Config) { c.VaultKind, c.VaultPath = "folder", v })
}

func TestWebDAV(t *testing.T) {
	h := &webdav.Handler{Prefix: "/dav", FileSystem: webdav.Dir(t.TempDir()), LockSystem: webdav.NewMemLS()}
	s := httptest.NewServer(h)
	defer s.Close()
	flow(t, func(c *Config) { c.VaultKind = "webdav"; c.DavURL = s.URL + "/dav" })
}

func TestLan(t *testing.T) {
	root := t.TempDir()
	var l Lan
	ok(t, l.Start(root, "12345678", "PC", 18787, nil))
	defer l.Stop()
	flow(t, func(c *Config) {
		c.VaultKind = "webdav"
		c.DavURL = "http://127.0.0.1:18787"
		c.DavUser = "x"
		c.DavPass = "12345678"
	})
	bad := &DavStore{URL: "http://127.0.0.1:18787", User: "x", Pass: "0"}
	for i := 0; i < 8; i++ {
		if _, err := bad.Get("savetide.json"); err == nil {
			t.Fatal("entrou sem código")
		}
	}
	if c, _, _ := bad.do("GET", "savetide.json", nil, nil); c != 429 {
		t.Fatal("sem bloqueio", c)
	}
}

func TestUnpackRefuses(t *testing.T) {
	for _, n := range []string{"../x", "ULUS10041/../../x", "/abs", "C:/x", "a\\b"} {
		if SafeRel(n) {
			t.Error("aceitou", n)
		}
	}
	d := t.TempDir()
	w(t, filepath.Join(d, "ULUS10041A/x"), "oi")
	e := Emulator{"p", "p", KindPSP, d, true}
	ls, err := Scan(e, &HashCache{})
	ok(t, err)
	b, h, err := Pack(e, ls["ULUS10041"])
	ok(t, err)
	if _, err = Unpack(KindPSP, "ULUS99999", h, b); err == nil {
		t.Error("jogo errado aceito")
	}
	if _, err = Unpack(KindPSP, "ULUS10041", strings.Repeat("0", 32), b); err == nil {
		t.Error("hash errado aceito")
	}
}

func TestClassify(t *testing.T) {
	for _, c := range []struct{ k, r, w string }{{KindFiles, "Snes/Zelda.srm", "Snes/Zelda"}, {KindFiles, "Zelda.state.auto", "Zelda"}, {KindFiles, "v1.2.sav", "v1.2"},
		{KindPSP, "ULUS10041_1.00_0.ppst", "ULUS10041"}, {KindPSP, "HOMEBREW/a", "HOMEBREW"}, {KindFolders, "a/b/c", "a"}} {
		if g, _ := Classify(c.k, c.r); g != c.w {
			t.Error(c, g)
		}
	}
}

// Corta a energia em cada passo da troca: o resultado é sempre o save antigo inteiro ou o novo inteiro.
func TestPowerLoss(t *testing.T) {
	defer func() { crash = func() {} }()
	for step := 1; step <= 7; step++ {
		e := Emulator{"p", "p", KindPSP, t.TempDir(), true}
		for _, f := range []string{"A/1", "A/2", "B/so-novo"} {
			w(t, filepath.Join(e.Path, "ULUS10041"+f), "novo"+f)
		}
		ls, _ := Scan(e, &HashCache{})
		neu := ls["ULUS10041"].Hash
		b, h, _ := Pack(e, ls["ULUS10041"])
		fs, err := Unpack(e.Kind, "ULUS10041", h, b)
		ok(t, err)
		os.RemoveAll(filepath.Join(e.Path, "ULUS10041B"))
		for _, f := range []string{"A/1", "A/2", "C/so-velho"} {
			w(t, filepath.Join(e.Path, "ULUS10041"+f), "velho"+f)
		}
		ls, _ = Scan(e, &HashCache{})
		old := ls["ULUS10041"]
		n := 0
		crash = func() {
			if n++; n == step {
				panic("queda")
			}
		}
		func() {
			defer func() { recover() }()
			Replace(e, old, fs)
		}()
		crash = func() {}
		ls, err = Scan(e, &HashCache{})
		ok(t, err)
		want := old.Hash
		if step == 7 {
			want = neu
		}
		if ls["ULUS10041"].Hash != want {
			t.Errorf("passo %d: save misturado", step)
		}
		if g, _ := filepath.Glob(filepath.Join(e.Path, ".savetide*")); len(g) > 0 {
			t.Error("sobras", g)
		}
	}
}
