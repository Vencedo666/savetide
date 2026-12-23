package core

// Saves de jogos do Switch em emuladores do PC (Ryujinx e a família do yuzu: Eden, Citron, Sudachi, Suyu).
// No cofre eles são o mesmo "emulador" switch do console: cada jogo pelo ID de 16 dígitos.
// Assim o save vai do console para o emulador e volta, e cada um guarda suas versões.
//
// Só os arquivos do save cruzam. O que é do emulador fica onde está e nunca vai para o console:
// .yuzu_save_size (tamanho reservado do yuzu), ExtraData e a pasta de trabalho "1" do Ryujinx.

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
)

const KindSwitch = "switch"

var tidRe = regexp.MustCompile(`^[0-9A-Fa-f]{16}$`)
var uidRe = regexp.MustCompile(`^[0-9A-Fa-f]{32}$`)

// switchLayout diz que tipo de emulador mora na pasta: "ryujinx", "yuzu" ou "".
func switchLayout(base string) string {
	switch {
	case isDir(filepath.Join(base, "bis", "user", "save")):
		return "ryujinx"
	case isDir(filepath.Join(base, "nand", "user", "save")):
		return "yuzu"
	}
	return ""
}

// SwitchBase aceita a pasta do programa, a pasta "portable"/"user" ou a de dados, e devolve a de dados.
func SwitchBase(p string) string {
	for _, c := range []string{p, filepath.Join(p, "portable"), filepath.Join(p, "user"), filepath.Dir(p), filepath.Dir(filepath.Dir(p))} {
		if switchLayout(c) != "" {
			return c
		}
	}
	return p
}

func switchRoots() []string {
	var o []string
	for _, n := range []string{"Ryujinx", "eden", "Eden", "citron", "sudachi", "suyu", "yuzu"} {
		o = append(o, appdata("APPDATA", n))
	}
	h, _ := os.UserHomeDir()
	o = append(o, filepath.Join(h, ".config", "Ryujinx"), filepath.Join(h, ".local", "share", "yuzu"), filepath.Join(h, ".local", "share", "eden"))
	for _, n := range []string{"ryujinx", "eden", "citron", "sudachi", "suyu", "yuzu"} {
		for _, d := range appDirs(n) {
			o = append(o, SwitchBase(d))
		}
	}
	return o
}

// switchUser escolhe, entre as pastas de usuário, a que tem mais jogos (quase sempre só existe uma).
func pickMost(m map[string]map[string]string) map[string]string {
	var best map[string]string
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		if len(m[k]) > len(best) {
			best = m[k]
		}
	}
	return best
}

// switchSaves devolve, para cada jogo, a pasta do save dentro do emulador.
func switchSaves(base string) (map[string]string, error) {
	switch switchLayout(base) {
	case "yuzu":
		root := filepath.Join(base, "nand", "user", "save", "0000000000000000")
		users, _ := os.ReadDir(root)
		all := map[string]map[string]string{}
		for _, u := range users {
			if !u.IsDir() || !uidRe.MatchString(u.Name()) || strings.Trim(u.Name(), "0") == "" {
				continue // a pasta só de zeros é de saves do sistema
			}
			games, _ := os.ReadDir(filepath.Join(root, u.Name()))
			for _, g := range games {
				if g.IsDir() && tidRe.MatchString(g.Name()) {
					if all[u.Name()] == nil {
						all[u.Name()] = map[string]string{}
					}
					all[u.Name()][strings.ToUpper(g.Name())] = filepath.Join(root, u.Name(), g.Name())
				}
			}
		}
		return orEmpty(pickMost(all)), nil
	case "ryujinx":
		return ryujinxSaves(base)
	}
	return nil, errors.New("não achei os saves de um emulador de Switch nesta pasta. Escolha a pasta do Ryujinx, do Eden ou do yuzu (a que tem bis ou nand dentro)")
}

func orEmpty(m map[string]string) map[string]string {
	if m == nil {
		return map[string]string{}
	}
	return m
}

// ryujinxSaves lê o índice de saves do Ryujinx (imkvdb.arc): jogo e usuário de cada pasta numerada.
func ryujinxSaves(base string) (map[string]string, error) {
	b, err := os.ReadFile(filepath.Join(base, "bis", "system", "save", "8000000000000000", "0", "imkvdb.arc"))
	if errors.Is(err, fs.ErrNotExist) {
		return map[string]string{}, nil // nenhum jogo aberto ainda
	}
	if err != nil {
		return nil, err
	}
	le := binary.LittleEndian
	if len(b) < 12 || string(b[:4]) != "IMKV" {
		return nil, errors.New("o índice de saves do Ryujinx está num formato que não conheço")
	}
	n, off := int(le.Uint32(b[8:])), 12
	all := map[string]map[string]string{}
	for i := 0; i < n && off+12 <= len(b); i++ {
		if string(b[off:off+4]) != "IMEN" {
			break
		}
		ks, vs := int(le.Uint32(b[off+4:])), int(le.Uint32(b[off+8:]))
		if ks < 0x24 || vs < 8 || off+12+ks+vs > len(b) {
			break
		}
		k, v := b[off+12:off+12+ks], b[off+12+ks:off+12+ks+vs]
		off += 12 + ks + vs
		prog, typ, index := le.Uint64(k), k[0x20], le.Uint16(k[0x22:])
		if prog == 0 || typ != 1 || index != 0 { // 1 = save de usuário; o resto é do sistema
			continue
		}
		user := fmt.Sprintf("%x", k[8:24])
		id := le.Uint64(v)
		for _, name := range []string{fmt.Sprintf("%016x", id), fmt.Sprintf("%016X", id)} {
			if d := filepath.Join(base, "bis", "user", "save", name, "0"); isDir(d) {
				if all[user] == nil {
					all[user] = map[string]string{}
				}
				all[user][fmt.Sprintf("%016X", prog)] = d
				break
			}
		}
	}
	return orEmpty(pickMost(all)), nil
}

// switchExtra marca o que é do emulador, não do jogo.
func switchExtra(rel string) bool {
	n := strings.ToLower(filepath.Base(rel))
	return n == ".yuzu_save_size" || strings.HasPrefix(n, ".savetide")
}

func scanSwitch(e Emulator, cache *HashCache) (map[string]*Local, error) {
	base := SwitchBase(e.Path)
	saves, err := switchSaves(base)
	if err != nil {
		return nil, err
	}
	out := map[string]*Local{}
	for key, dir := range saves {
		if err := Recover(dir); err != nil {
			return nil, fmt.Errorf("não consegui desfazer uma troca interrompida: %w", err)
		}
		l := &Local{Key: key, Title: key, Dir: dir}
		err := filepath.WalkDir(dir, func(p string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if p == dir {
				return nil
			}
			r, _ := filepath.Rel(dir, p)
			rel := filepath.ToSlash(r)
			if switchExtra(rel) || ignored(d.Name()) {
				if d.IsDir() {
					return filepath.SkipDir
				}
				return nil
			}
			if !d.Type().IsRegular() {
				return nil
			}
			in, err := d.Info()
			if err != nil {
				return err
			}
			l.Files = append(l.Files, File{rel, in.Size(), in.ModTime()})
			l.Size += in.Size()
			l.SavedAt = max(l.SavedAt, in.ModTime().UnixMilli())
			return nil
		})
		if err != nil {
			return nil, err
		}
		if len(l.Files) == 0 {
			continue // save criado e ainda vazio
		}
		sort.Slice(l.Files, func(i, j int) bool { return l.Files[i].Rel < l.Files[j].Rel })
		hs := make([]string, len(l.Files))
		for i, f := range l.Files {
			if hs[i], err = cache.Sum(filepath.Join(dir, filepath.FromSlash(f.Rel)), f); err != nil {
				return nil, err
			}
		}
		l.Hash = treeHash(l.Files, hs)
		out[key] = l
	}
	return out, nil
}
