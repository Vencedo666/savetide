package core

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"
)

// Atualizações: cada versão publicada no GitHub traz um update.json com a versão, as novidades e
// o tamanho e o SHA-256 de cada arquivo. O endereço é fixo no programa; o update.json não pode mudá-lo.
var UpdateBase = "https://github.com/Vencedo666/savetide/releases"

var exeMagic = "MZ" // começo de todo programa do Windows; os testes trocam

type UpdateFile struct {
	Size int64  `json:"size"`
	Sha  string `json:"sha256"`
}

type Update struct {
	Version string                `json:"version"`
	Notes   map[string]string     `json:"notes"` // "pt" e "en"
	Files   map[string]UpdateFile `json:"files"`
}

var versionRe = regexp.MustCompile(`^\d{1,4}\.\d{1,4}\.\d{1,4}$`)

// Newer diz se a versão a vem depois da b.
func Newer(a, b string) bool {
	if !versionRe.MatchString(a) || !versionRe.MatchString(b) {
		return false
	}
	x, y := strings.Split(a, "."), strings.Split(b, ".")
	for i := range x {
		m, _ := strconv.Atoi(x[i])
		n, _ := strconv.Atoi(y[i])
		if m != n {
			return m > n
		}
	}
	return false
}

func updateGet(u string, timeout time.Duration) (*http.Response, error) {
	c := http.Client{Timeout: timeout, Transport: netTransport, CheckRedirect: func(r *http.Request, via []*http.Request) error {
		b, _ := url.Parse(UpdateBase)
		if len(via) > 5 || r.URL.Scheme != "https" && r.URL.Host != b.Host {
			return errors.New("redirecionamento recusado")
		}
		return nil
	}}
	r, err := c.Get(u)
	if err != nil {
		return nil, fmt.Errorf("sem resposta do GitHub: %w", err)
	}
	if r.StatusCode != 200 {
		r.Body.Close()
		if r.StatusCode == 404 {
			return nil, errors.New("ainda não há nenhuma versão publicada no GitHub")
		}
		return nil, fmt.Errorf("o GitHub recusou (código %d)", r.StatusCode)
	}
	return r, nil
}

// LatestUpdate lê a última versão publicada.
func LatestUpdate() (u Update, err error) {
	r, err := updateGet(UpdateBase+"/latest/download/update.json", 15*time.Second)
	if err != nil {
		return u, err
	}
	defer r.Body.Close()
	if json.NewDecoder(io.LimitReader(r.Body, 1<<20)).Decode(&u) != nil || !versionRe.MatchString(u.Version) {
		return u, errors.New("a informação da atualização está ilegível")
	}
	return u, nil
}

// Download baixa um arquivo da versão para dst e só o deixa lá se tamanho, SHA-256 e início baterem.
func (u Update) Download(name, dst, magic string, at int, progress func(done, total int64)) error {
	f, ok := u.Files[name]
	if !ok || f.Size <= 0 || f.Size > 200<<20 {
		return errors.New("esta versão não traz o arquivo " + name)
	}
	r, err := updateGet(UpdateBase+"/download/v"+u.Version+"/"+name, 15*time.Minute)
	if err != nil {
		return err
	}
	defer r.Body.Close()
	b := make([]byte, 0, f.Size)
	buf := make([]byte, 64<<10)
	for {
		n, err := r.Body.Read(buf)
		b = append(b, buf[:n]...)
		if int64(len(b)) > f.Size {
			break
		}
		if progress != nil {
			progress(int64(len(b)), f.Size)
		}
		if err == io.EOF {
			break
		}
		if err != nil {
			return fmt.Errorf("sem resposta do GitHub: %w", err)
		}
	}
	h := sha256.Sum256(b)
	if int64(len(b)) != f.Size || !strings.EqualFold(hex.EncodeToString(h[:]), f.Sha) || !bytes.HasPrefix(b[min(at, len(b)):], []byte(magic)) {
		return errors.New("a atualização veio incompleta ou alterada; nada foi trocado")
	}
	if err := os.WriteFile(dst, b, 0o755); err != nil {
		os.Remove(dst)
		return fmt.Errorf("não consegui gravar na pasta do programa: %w", err)
	}
	return nil
}

// Install troca o programa em exe pela versão nova. O Windows não deixa apagar um programa aberto,
// mas deixa mudar o nome: o antigo vira .old e é apagado na próxima abertura.
// Se houver a pasta switch/savetide ao lado, atualiza também o arquivo do Switch.
func (u Update) Install(exe string, progress func(done, total int64)) error {
	dir := filepath.Dir(exe)
	nro := filepath.Join(dir, "switch", "savetide", "savetide.nro")
	extra := int64(0)
	if _, err := os.Stat(nro); err == nil {
		extra = u.Files["savetide.nro"].Size
	}
	total := u.Files["SaveTide.exe"].Size + extra
	if err := u.Download("SaveTide.exe", exe+".new", exeMagic, 0, func(d, _ int64) { progress(d, total) }); err != nil {
		return err
	}
	defer os.Remove(exe + ".new")
	if extra > 0 {
		if err := u.Download("savetide.nro", nro+".new", "NRO0", 16, func(d, _ int64) { progress(total-extra+d, total) }); err != nil {
			return err
		}
		defer os.Remove(nro + ".new")
	}
	os.Remove(exe + ".old")
	if err := os.Rename(exe, exe+".old"); err != nil {
		return fmt.Errorf("não consegui trocar o programa: %w", err)
	}
	if err := os.Rename(exe+".new", exe); err != nil {
		os.Rename(exe+".old", exe) // volta ao que era
		return fmt.Errorf("não consegui trocar o programa: %w", err)
	}
	if extra > 0 {
		os.Rename(nro+".new", nro) // é só uma cópia para levar ao console: se falhar, o PC já está atualizado
	}
	return nil
}

// CleanUpdate apaga o que sobrou da atualização anterior.
func CleanUpdate(exe string) {
	for i := 0; i < 20; i++ { // o programa antigo pode levar um instante para fechar
		if os.Remove(exe + ".old"); !exists(exe + ".old") {
			return
		}
		time.Sleep(500 * time.Millisecond)
	}
}

func exists(p string) bool { _, err := os.Stat(p); return err == nil }

// Pause espera a ação em andamento terminar e impede novas, para o programa poder reiniciar.
func (g *Engine) Pause() { g.mu.Lock() }
