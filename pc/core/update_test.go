package core

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"testing"
)

func TestUpdate(t *testing.T) {
	for _, c := range []struct {
		a, b string
		w    bool
	}{{"0.7.0", "0.6.9", true}, {"0.10.0", "0.9.0", true}, {"1.0.0", "0.99.99", true}, {"0.7.0", "0.7.0", false}, {"0.6.0", "0.7.0", false}, {"x", "0.1.0", false}, {"0.8.0-beta", "0.7.0", false}} {
		if Newer(c.a, c.b) != c.w {
			t.Error(c)
		}
	}
	exe, nro := []byte("MZ programa novo"), append(make([]byte, 16), []byte("NRO0 novo")...)
	sum := func(b []byte) UpdateFile {
		h := sha256.Sum256(b)
		return UpdateFile{int64(len(b)), hex.EncodeToString(h[:])}
	}
	u := Update{Version: "9.0.0", Files: map[string]UpdateFile{"SaveTide.exe": sum(exe), "savetide.nro": sum(nro)}}
	published := false
	sent := exe
	m := http.NewServeMux()
	m.HandleFunc("/latest/download/update.json", func(w http.ResponseWriter, r *http.Request) {
		if !published {
			http.NotFound(w, r)
			return
		}
		http.Redirect(w, r, "/download/v9.0.0/update.json", 302)
	})
	m.HandleFunc("/download/v9.0.0/update.json", func(w http.ResponseWriter, r *http.Request) { json.NewEncoder(w).Encode(u) })
	m.HandleFunc("/download/v9.0.0/SaveTide.exe", func(w http.ResponseWriter, r *http.Request) { w.Write(sent) })
	m.HandleFunc("/download/v9.0.0/savetide.nro", func(w http.ResponseWriter, r *http.Request) { w.Write(nro) })
	s := httptest.NewServer(m)
	defer s.Close()
	old := UpdateBase
	UpdateBase = s.URL
	defer func() { UpdateBase = old }()
	if _, err := LatestUpdate(); err == nil {
		t.Fatal("sem versões deveria avisar")
	}
	published = true
	got, err := LatestUpdate()
	ok(t, err)
	dir := t.TempDir()
	p := filepath.Join(dir, "SaveTide.exe")
	n := filepath.Join(dir, "switch", "savetide", "savetide.nro")
	w(t, p, "MZ antigo")
	w(t, n, "antigo")
	// Alterado, cortado ou com sobra: nada é trocado e nada sobra na pasta.
	for _, bad := range [][]byte{[]byte("MZ programa ruim"), exe[:5], append(append([]byte{}, exe...), 'x')} {
		sent = bad
		if got.Install(p, func(_, _ int64) {}) == nil || rd(p) != "MZ antigo" || rd(n) != "antigo" || exists(p+".new") || exists(p+".old") {
			t.Fatalf("aceitou %q", bad)
		}
	}
	sent = exe
	last := int64(0)
	ok(t, got.Install(p, func(d, total int64) { last = d * 100 / total }))
	if rd(p) != string(exe) || rd(n) != string(nro) || rd(p+".old") != "MZ antigo" || exists(p+".new") || exists(n+".new") || last != 100 {
		t.Fatal(rd(p), rd(n), last)
	}
	CleanUpdate(p)
	if exists(p + ".old") {
		t.Fatal("sobrou o antigo")
	}
	os.Remove(n) // sem a pasta do Switch, só o programa
	ok(t, got.Install(p, func(_, _ int64) {}))
	if exists(n) {
		t.Fatal("criou o arquivo do Switch")
	}
}
