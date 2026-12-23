package core

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"time"
)

// Tipos de organização de saves. Cobrem praticamente qualquer emulador.
const (
	KindPSP     = "psp"     // SAVEDATA do PPSSPP: agrupa pelas 9 primeiras letras (ULUS10041...)
	KindFolders = "folders" // cada subpasta é um jogo
	KindFiles   = "files"   // cada arquivo é um jogo (Jogo.srm + Jogo.state = mesmo jogo)
	KindSingle  = "single"  // a pasta inteira é um save só
)

// Emulator liga um emulador a uma pasta DESTE dispositivo. O ID é igual em todos os dispositivos.
type Emulator struct {
	ID      string `json:"id"`
	Name    string `json:"name"`
	Kind    string `json:"kind"`
	Path    string `json:"path"`
	Enabled bool   `json:"enabled"`
}

type File struct {
	Rel   string // caminho relativo à pasta do emulador, sempre com "/"
	Size  int64
	MTime time.Time
}

// Local é o save de um jogo como está neste dispositivo.
type Local struct {
	Key, Title, Hash string
	Files            []File
	Size             int64
	SavedAt          int64 // milissegundos; horário do arquivo mais novo
	Icon             string
	Dir              string // jogos do Switch: pasta do save dentro do emulador
}

var pspID = regexp.MustCompile(`^[A-Z]{4}[0-9]{5}`)

func ignored(name string) bool {
	l := strings.ToLower(name)
	return l == "desktop.ini" || l == "thumbs.db" || l == ".ds_store" || strings.HasPrefix(l, "._") || strings.HasPrefix(l, ".savetide")
}

// Classify diz a qual jogo um arquivo pertence. Precisa ser idêntico ao do Switch (core.cpp).
func Classify(kind, rel string) (string, bool) {
	top, rest, nested := strings.Cut(rel, "/")
	switch kind {
	case KindPSP:
		if id := pspID.FindString(top); id != "" {
			return id, true
		}
		return top, nested && rest != ""
	case KindFolders:
		return top, nested && rest != ""
	case KindFiles:
		if top == "PPSSPP" && nested { // o core PPSSPP do RetroArch usa o tipo "psp"
			return "", false
		}
		dir, name := path.Split(rel)
		if i := strings.Index(strings.ToLower(name), ".state"); i > 0 {
			name = name[:i]
		} else if i := strings.LastIndex(name, "."); i > 0 {
			name = name[:i]
		}
		return dir + name, true
	case KindSingle:
		return "tudo", true
	case KindSwitch:
		return "", true // o zip inteiro é o save de um jogo
	}
	return "", false
}

// SafeRel recusa nomes perigosos vindos de um zip (ex.: ../../Windows).
func SafeRel(rel string) bool {
	if rel == "" || strings.ContainsAny(rel, "\\:\x00") || strings.HasPrefix(rel, "/") {
		return false
	}
	for _, p := range strings.Split(rel, "/") {
		if p == "" || p == "." || p == ".." {
			return false
		}
	}
	return true
}

// Scan lê a pasta do emulador e devolve os saves encontrados.
func Scan(e Emulator, cache *HashCache) (map[string]*Local, error) {
	if e.Kind == KindSwitch {
		return scanSwitch(e, cache)
	}
	if st, err := os.Stat(e.Path); err != nil || !st.IsDir() {
		return nil, fmt.Errorf("pasta não encontrada: %s", e.Path)
	}
	if err := Recover(e.Path); err != nil {
		return nil, fmt.Errorf("não consegui desfazer uma troca interrompida: %w", err)
	}
	out := map[string]*Local{}
	err := filepath.WalkDir(e.Path, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if p == e.Path {
			return nil
		}
		if ignored(d.Name()) {
			if d.IsDir() {
				return filepath.SkipDir
			}
			return nil
		}
		if !d.Type().IsRegular() {
			return nil
		}
		r, _ := filepath.Rel(e.Path, p)
		rel := filepath.ToSlash(r)
		key, ok := Classify(e.Kind, rel)
		if !ok {
			return nil
		}
		in, err := d.Info()
		if err != nil {
			return err
		}
		l := out[key]
		if l == nil {
			l = &Local{Key: key, Title: key}
			out[key] = l
		}
		l.Files = append(l.Files, File{rel, in.Size(), in.ModTime()})
		l.Size += in.Size()
		l.SavedAt = max(l.SavedAt, in.ModTime().UnixMilli())
		return nil
	})
	if err != nil {
		return nil, err
	}
	for _, l := range out {
		sort.Slice(l.Files, func(i, j int) bool { return l.Files[i].Rel < l.Files[j].Rel })
		hs := make([]string, len(l.Files))
		for i, f := range l.Files {
			if hs[i], err = cache.Sum(filepath.Join(e.Path, filepath.FromSlash(f.Rel)), f); err != nil {
				return nil, err
			}
		}
		l.Hash = treeHash(l.Files, hs)
		describe(e, l)
	}
	return out, nil
}

// treeHash resume o conteúdo do save num código. Igual em PC e Switch; ignora datas.
func treeHash(fs []File, hs []string) string {
	h := sha256.New()
	for i, f := range fs {
		fmt.Fprintf(h, "%s\n%d\n%s\n", f.Rel, f.Size, hs[i])
	}
	return hex.EncodeToString(h.Sum(nil))[:32]
}

// describe busca nome e imagem do jogo (PPSSPP guarda os dois junto do save).
func describe(e Emulator, l *Local) {
	if e.Kind == KindSingle {
		l.Title = e.Name
	}
	if e.Kind == KindFiles {
		l.Title = path.Base(l.Key)
	}
	if e.Kind != KindPSP {
		return
	}
	for _, f := range l.Files {
		full := filepath.Join(e.Path, filepath.FromSlash(f.Rel))
		switch strings.ToUpper(path.Base(f.Rel)) {
		case "PARAM.SFO":
			if b, err := os.ReadFile(full); err == nil && l.Title == l.Key {
				if t := SFOTitle(b); t != "" {
					l.Title = t
				}
			}
		case "ICON0.PNG":
			if l.Icon == "" {
				l.Icon = full
			}
		}
	}
}

// SFOTitle lê o campo TITLE de um PARAM.SFO do PSP.
func SFOTitle(b []byte) string {
	if len(b) < 20 || string(b[:4]) != "\x00PSF" {
		return ""
	}
	le := binary.LittleEndian
	keys, data, n := int(le.Uint32(b[8:])), int(le.Uint32(b[12:])), int(le.Uint32(b[16:]))
	for i := 0; i < n && 20+i*16+16 <= len(b); i++ {
		e := b[20+i*16:]
		k, sz, off := keys+int(le.Uint16(e)), int(le.Uint32(e[4:])), data+int(le.Uint32(e[12:]))
		if k < 0 || k >= len(b) || off < 0 || sz < 0 || off+sz > len(b) {
			return ""
		}
		if bytes.HasPrefix(b[k:], []byte("TITLE\x00")) {
			t, _, _ := strings.Cut(string(b[off:off+sz]), "\x00")
			return strings.Join(strings.Fields(strings.ToValidUTF8(t, "")), " ")
		}
	}
	return ""
}

// HashCache evita reler arquivos que não mudaram (só no PC, onde a data é confiável).
type HashCache struct{ m map[string]string }

func (c *HashCache) Sum(p string, f File) (string, error) {
	if c.m == nil {
		c.m = map[string]string{}
	}
	k := fmt.Sprint(p, "|", f.Size, "|", f.MTime.UnixNano())
	old := time.Since(f.MTime) > 5*time.Second // arquivo recém-gravado: sempre relê
	if h, ok := c.m[k]; ok && old {
		return h, nil
	}
	b, err := os.ReadFile(p)
	if err != nil {
		return "", err
	}
	s := sha256.Sum256(b)
	c.m[k] = hex.EncodeToString(s[:])
	return c.m[k], nil
}

// Pack compacta o save em zip comum: dá para abrir à mão se um dia precisar.
// Também devolve o hash do que foi REALMENTE lido, caso o jogo salve durante a cópia.
func Pack(e Emulator, l *Local) ([]byte, string, error) {
	var buf bytes.Buffer
	z := zip.NewWriter(&buf)
	hs := make([]string, len(l.Files))
	root := e.Path
	if l.Dir != "" {
		root = l.Dir
	}
	for i := range l.Files {
		f := &l.Files[i]
		b, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(f.Rel)))
		if err != nil {
			return nil, "", err
		}
		s := sha256.Sum256(b)
		hs[i], f.Size = hex.EncodeToString(s[:]), int64(len(b))
		w, err := z.CreateHeader(&zip.FileHeader{Name: f.Rel, Method: zip.Deflate, Modified: f.MTime.UTC()})
		if err == nil {
			_, err = w.Write(b)
		}
		if err != nil {
			return nil, "", err
		}
	}
	err := z.Close()
	return buf.Bytes(), treeHash(l.Files, hs), err
}

type unpacked struct {
	File
	data []byte
}

// Unpack abre o zip na memória, recusa nomes perigosos e confere o hash antes de tocar no disco.
func Unpack(kind, key, hash string, b []byte) ([]unpacked, error) {
	z, err := zip.NewReader(bytes.NewReader(b), int64(len(b)))
	if err != nil {
		return nil, fmt.Errorf("backup danificado: %w", err)
	}
	var out []unpacked
	var total int64
	for _, zf := range z.File {
		if strings.HasSuffix(zf.Name, "/") {
			continue
		}
		if k, ok := Classify(kind, zf.Name); !ok || (k != key && kind != KindSwitch) || !SafeRel(zf.Name) || (kind == KindSwitch && switchExtra(zf.Name)) {
			return nil, fmt.Errorf("backup recusado: arquivo estranho %q", zf.Name)
		}
		r, err := zf.Open()
		if err != nil {
			return nil, err
		}
		d, err := io.ReadAll(io.LimitReader(r, MaxBlob-total+1))
		r.Close()
		if err != nil {
			return nil, fmt.Errorf("backup danificado: %w", err)
		}
		if total += int64(len(d)); total > MaxBlob {
			return nil, errors.New("backup grande demais")
		}
		out = append(out, unpacked{File{zf.Name, int64(len(d)), zf.Modified}, d})
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Rel < out[j].Rel })
	fl, hs := make([]File, len(out)), make([]string, len(out))
	for i, u := range out {
		s := sha256.Sum256(u.data)
		fl[i], hs[i] = u.File, hex.EncodeToString(s[:])
	}
	if len(out) == 0 || treeHash(fl, hs) != hash {
		return nil, errors.New("o backup não passou na conferência; nada foi alterado")
	}
	return out, nil
}

// Replace troca o save local pelo novo. Prepara tudo ao lado, troca por renomeação
// e, se algo falhar no meio, devolve os arquivos antigos ao lugar.
// Se a energia cair no meio, Recover desfaz a troca na próxima leitura.
func Replace(e Emulator, old *Local, files []unpacked) (err error) {
	if err = os.MkdirAll(e.Path, 0o755); err != nil {
		return err
	}
	tmp, err := os.MkdirTemp(e.Path, ".savetide-novo-")
	if err != nil {
		return err
	}
	bak, err := os.MkdirTemp(e.Path, ".savetide-antigo-")
	if err != nil {
		os.RemoveAll(tmp)
		return err
	}
	at := func(root, rel string) string { return filepath.Join(root, filepath.FromSlash(rel)) }
	for _, f := range files {
		p := at(tmp, f.Rel)
		if err = os.MkdirAll(filepath.Dir(p), 0o755); err == nil {
			if err = os.WriteFile(p, f.data, 0o644); err == nil && f.MTime.Year() > 1980 {
				os.Chtimes(p, f.MTime, f.MTime)
			}
		}
		if err != nil {
			os.RemoveAll(tmp)
			os.RemoveAll(bak)
			return err
		}
	}
	// Lista do que entra (+) e do que sai (-): é o que permite desfazer depois de uma queda.
	var list strings.Builder
	for _, f := range files {
		list.WriteString("+" + f.Rel + "\n")
	}
	if old != nil {
		for _, f := range old.Files {
			list.WriteString("-" + f.Rel + "\n")
		}
	}
	if err = WriteAtomic(at(bak, swapList), []byte(list.String())); err != nil {
		os.RemoveAll(tmp)
		os.RemoveAll(bak)
		return err
	}
	var out []string
	if old != nil {
		for _, f := range old.Files {
			if err = move(at(e.Path, f.Rel), at(bak, f.Rel)); err != nil {
				break
			}
			out = append(out, f.Rel)
		}
	}
	for i := 0; err == nil && i < len(files); i++ {
		err = move(at(tmp, files[i].Rel), at(e.Path, files[i].Rel))
	}
	if err == nil {
		err = os.Remove(at(bak, swapList)) // a partir daqui a troca está valendo
	}
	if err != nil {
		if e2 := Recover(e.Path); e2 != nil {
			return fmt.Errorf("falha ao trocar o save; os arquivos antigos estão em %s: %w", bak, err)
		}
		return fmt.Errorf("o save antigo foi mantido (o emulador está aberto?): %w", err)
	}
	os.RemoveAll(tmp)
	os.RemoveAll(bak)
	for _, r := range out { // limpa pastas que ficaram vazias
		for d := path.Dir(r); d != "."; d = path.Dir(d) {
			if os.Remove(at(e.Path, d)) != nil {
				break
			}
		}
	}
	return nil
}

const swapList = ".savetide-lista"

// crash é usado só nos testes, para simular queda de energia em qualquer passo.
var crash = func() {}

func move(from, to string) error {
	crash()
	if err := os.MkdirAll(filepath.Dir(to), 0o755); err != nil {
		return err
	}
	return os.Rename(from, to)
}

// Recover desfaz uma troca interrompida (queda de energia, travamento) e limpa sobras.
func Recover(root string) error {
	es, err := os.ReadDir(root)
	if err != nil {
		return err
	}
	for _, d := range es {
		p := filepath.Join(root, d.Name())
		if !d.IsDir() || !strings.HasPrefix(d.Name(), ".savetide-") {
			continue
		}
		if b, err := os.ReadFile(filepath.Join(p, swapList)); err == nil {
			old, neu := map[string]bool{}, []string{}
			for _, l := range strings.Split(strings.TrimSpace(string(b)), "\n") {
				if len(l) > 1 && SafeRel(l[1:]) {
					if l[0] == '-' {
						old[l[1:]] = true
					} else {
						neu = append(neu, l[1:])
					}
				}
			}
			for _, r := range neu {
				f := filepath.FromSlash(r)
				_, e := os.Stat(filepath.Join(p, f))
				if old[r] && e != nil {
					continue // o arquivo antigo nem chegou a sair do lugar
				}
				if err := os.Remove(filepath.Join(root, f)); err != nil && !errors.Is(err, os.ErrNotExist) {
					return err
				}
				os.Remove(filepath.Dir(filepath.Join(root, f))) // só some se estiver vazia
			}
			for r := range old {
				f := filepath.FromSlash(r)
				if _, e := os.Stat(filepath.Join(p, f)); e == nil {
					os.MkdirAll(filepath.Dir(filepath.Join(root, f)), 0o755)
					if err := os.Rename(filepath.Join(p, f), filepath.Join(root, f)); err != nil {
						return err
					}
				}
			}
			if err := os.Remove(filepath.Join(p, swapList)); err != nil {
				return err
			}
		}
		os.RemoveAll(p)
	}
	return nil
}
