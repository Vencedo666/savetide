package core

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"testing"
)

func put(t *testing.T, p, s string) {
	t.Helper()
	os.MkdirAll(filepath.Dir(p), 0o755)
	if err := os.WriteFile(p, []byte(s), 0o644); err != nil {
		t.Fatal(err)
	}
}

// imkvdb monta um índice do Ryujinx com (jogo, usuário, id da pasta).
func imkvdb(es ...[3]uint64) []byte {
	le := binary.LittleEndian
	b := []byte("IMKV\x00\x00\x00\x00")
	b = le.AppendUint32(b, uint32(len(es)))
	for _, e := range es {
		k, v := make([]byte, 0x40), make([]byte, 0x40)
		le.PutUint64(k, e[0])
		le.PutUint64(k[8:], e[1])
		k[0x20] = 1
		le.PutUint64(v, e[2])
		b = append(b, "IMEN"...)
		b = le.AppendUint32(b, 0x40)
		b = le.AppendUint32(b, 0x40)
		b = append(append(b, k...), v...)
	}
	return b
}

func TestSwitchEmulators(t *testing.T) {
	// yuzu/Eden: nand/user/save/0/<usuário>/<jogo>; .yuzu_save_size é do emulador
	y := t.TempDir()
	g := filepath.Join(y, "nand", "user", "save", "0000000000000000", "1234567890ABCDEF1234567890ABCDEF", "0100152000022000")
	put(t, filepath.Join(g, "save.dat"), "corrida")
	put(t, filepath.Join(g, "sub", "b.bin"), "xx")
	put(t, filepath.Join(g, ".yuzu_save_size"), "tam")
	put(t, filepath.Join(y, "nand", "user", "save", "0000000000000000", "00000000000000000000000000000000", "0100000000001000", "x"), "sistema")
	if SwitchBase(filepath.Join(y, "nand")) != y {
		t.Fatal("SwitchBase não achou a pasta de dados")
	}
	var c HashCache
	ls, err := Scan(Emulator{ID: "switch", Kind: KindSwitch, Path: y}, &c)
	if err != nil || len(ls) != 1 || ls["0100152000022000"] == nil || len(ls["0100152000022000"].Files) != 2 {
		t.Fatalf("yuzu: %v %+v", err, ls)
	}
	l := ls["0100152000022000"]
	z, h, err := Pack(Emulator{Kind: KindSwitch, Path: y}, l)
	if err != nil || h != l.Hash {
		t.Fatal("pack", err)
	}
	fs, err := Unpack(KindSwitch, l.Key, h, z)
	if err != nil || len(fs) != 2 || fs[0].Rel != "save.dat" {
		t.Fatalf("unpack %v %+v", err, fs)
	}
	// Ryujinx: índice imkvdb aponta jogo e usuário para bis/user/save/<id>/0
	r := t.TempDir()
	os.MkdirAll(filepath.Join(r, "bis", "system", "save", "8000000000000000", "0"), 0o755)
	os.WriteFile(filepath.Join(r, "bis", "system", "save", "8000000000000000", "0", "imkvdb.arc"), imkvdb([3]uint64{0x0100152000022000, 1, 1}, [3]uint64{0x01007EF00011E000, 1, 2}), 0o644)
	put(t, filepath.Join(r, "bis", "user", "save", "0000000000000001", "0", "save.dat"), "corrida")
	put(t, filepath.Join(r, "bis", "user", "save", "0000000000000001", "0", "sub", "b.bin"), "xx")
	put(t, filepath.Join(r, "bis", "user", "save", "0000000000000001", "ExtraData0"), "extra")
	put(t, filepath.Join(r, "bis", "user", "save", "0000000000000001", "1", "save.dat"), "velho")
	os.MkdirAll(filepath.Join(r, "bis", "user", "save", "0000000000000002", "0"), 0o755) // jogo aberto, save vazio
	ls2, err := Scan(Emulator{ID: "switch", Kind: KindSwitch, Path: r}, &c)
	if err != nil || len(ls2) != 1 || ls2["0100152000022000"] == nil {
		t.Fatalf("ryujinx: %v %+v", err, ls2)
	}
	if ls2["0100152000022000"].Hash != l.Hash {
		t.Fatal("o mesmo save no Ryujinx e no yuzu precisa ter o mesmo código")
	}
	// Troca no Ryujinx: escreve na pasta 0, sem tocar no ExtraData
	m, _ := switchSaves(r)
	if err := Replace(Emulator{Path: m["01007EF00011E000"]}, nil, fs); err != nil {
		t.Fatal(err)
	}
	if b, _ := os.ReadFile(filepath.Join(r, "bis", "user", "save", "0000000000000002", "0", "save.dat")); string(b) != "corrida" {
		t.Fatal("não gravou no Ryujinx")
	}
	if b, _ := os.ReadFile(filepath.Join(r, "bis", "user", "save", "0000000000000001", "ExtraData0")); string(b) != "extra" {
		t.Fatal("mexeu no ExtraData")
	}
}
