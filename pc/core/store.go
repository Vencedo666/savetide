// Package core é o coração do SaveTide: cofre, histórico, comparação e cópia de saves.
// Não depende de Windows nem de interface, então serve também para Linux e Android.
package core

import (
	"bytes"
	"encoding/xml"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"path"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

// ErrNotFound indica que o arquivo não existe no cofre.
var ErrNotFound = errors.New("arquivo não encontrado no cofre")

// MaxBlob limita o tamanho de um arquivo lido do cofre (proteção de memória).
const MaxBlob = 512 << 20

// Store é o "lugar" onde o cofre mora. Só quatro operações, para que qualquer nuvem sirva.
type Store interface {
	List(dir string) ([]string, error)
	Get(p string) ([]byte, error)
	Put(p string, data []byte) error
	Delete(p string) error
}

// ---------- Pasta comum (pode estar dentro do Google Drive, OneDrive, Dropbox...) ----------

type FolderStore struct{ Root string }

func (s FolderStore) full(p string) (string, error) {
	if !filepath.IsLocal(filepath.FromSlash(p)) {
		return "", fmt.Errorf("caminho inválido no cofre: %q", p)
	}
	return filepath.Join(s.Root, filepath.FromSlash(p)), nil
}

func (s FolderStore) List(dir string) ([]string, error) {
	f, err := s.full(dir)
	if err != nil {
		return nil, err
	}
	es, err := os.ReadDir(f)
	if errors.Is(err, os.ErrNotExist) {
		return nil, nil
	}
	var out []string
	for _, e := range es {
		out = append(out, e.Name())
	}
	return out, err
}

func (s FolderStore) Get(p string) ([]byte, error) {
	f, err := s.full(p)
	if err != nil {
		return nil, err
	}
	b, err := os.ReadFile(f)
	if errors.Is(err, os.ErrNotExist) {
		return nil, ErrNotFound
	}
	return b, err
}

func (s FolderStore) Put(p string, data []byte) error {
	f, err := s.full(p)
	if err != nil {
		return err
	}
	return WriteAtomic(f, data)
}

func (s FolderStore) Delete(p string) error {
	f, err := s.full(p)
	if err != nil {
		return err
	}
	if err = os.Remove(f); errors.Is(err, os.ErrNotExist) {
		return nil
	}
	return err
}

// WriteAtomic grava num arquivo temporário e só depois troca de nome:
// se a luz cair no meio, o arquivo antigo continua inteiro.
func WriteAtomic(f string, data []byte) error {
	if err := os.MkdirAll(filepath.Dir(f), 0o755); err != nil {
		return err
	}
	t, err := os.CreateTemp(filepath.Dir(f), ".savetide-*.tmp")
	if err != nil {
		return err
	}
	_, err = t.Write(data)
	if e := t.Sync(); err == nil {
		err = e
	}
	if e := t.Close(); err == nil {
		err = e
	}
	// Antivírus e o Google Drive podem segurar o arquivo por um instante: tenta algumas vezes.
	for i := 0; err == nil; i++ {
		if err = os.Rename(t.Name(), f); err == nil {
			return nil
		}
		if i < 8 {
			time.Sleep(80 * time.Millisecond)
			err = nil
		}
	}
	os.Remove(t.Name())
	return err
}

// ---------- WebDAV (Koofr, Nextcloud, NAS...) ----------

type DavStore struct {
	URL, User, Pass string
	mu              sync.Mutex
	made            map[string]bool
}

// netTransport mantém as conexões abertas: abrir uma segura a cada pedido é o que mais demora.
var netTransport = func() *http.Transport {
	t := http.DefaultTransport.(*http.Transport).Clone()
	t.MaxIdleConnsPerHost, t.IdleConnTimeout = 8, 4*time.Minute
	return t
}()

var davClient = &http.Client{Timeout: 3 * time.Minute, Transport: netTransport}

// each roda f(0..n-1) com até `workers` ao mesmo tempo e devolve o primeiro erro.
func each(n, workers int, f func(int) error) error {
	var wg sync.WaitGroup
	var mu sync.Mutex
	var first error
	next := 0
	for range min(n, workers) {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for {
				mu.Lock()
				i := next
				next++
				stop := i >= n || first != nil
				mu.Unlock()
				if stop {
					return
				}
				if err := f(i); err != nil {
					mu.Lock()
					if first == nil {
						first = err
					}
					mu.Unlock()
				}
			}
		}()
	}
	wg.Wait()
	return first
}

// putNew grava um arquivo de nome inédito. No Drive, evita procurar antes se ele já existe.
func putNew(s Store, p string, b []byte) error {
	if c, ok := s.(interface{ Create(string, []byte) error }); ok {
		return c.Create(p, b)
	}
	return s.Put(p, b)
}

func (s *DavStore) do(method, p string, body []byte, hdr map[string]string) (int, []byte, error) {
	base, err := url.Parse(s.URL)
	if err != nil || (base.Scheme != "http" && base.Scheme != "https") || base.Host == "" {
		return 0, nil, errors.New("endereço WebDAV inválido")
	}
	u := base.JoinPath(strings.Split(p, "/")...)
	if strings.HasSuffix(p, "/") && !strings.HasSuffix(u.Path, "/") {
		u.Path += "/"
	}
	rq, err := http.NewRequest(method, u.String(), bytes.NewReader(body))
	if err != nil {
		return 0, nil, err
	}
	rq.SetBasicAuth(s.User, s.Pass)
	for k, v := range hdr {
		rq.Header.Set(k, v)
	}
	r, err := davClient.Do(rq)
	if err != nil {
		return 0, nil, fmt.Errorf("sem resposta da nuvem: %w", err)
	}
	defer r.Body.Close()
	b, err := io.ReadAll(io.LimitReader(r.Body, MaxBlob))
	if err == nil && r.StatusCode == 401 {
		err = errors.New("usuário ou senha da nuvem não aceitos")
	}
	return r.StatusCode, b, err
}

func davErr(op string, code int) error {
	if code == 507 {
		return errors.New("a nuvem está sem espaço")
	}
	return fmt.Errorf("a nuvem recusou %s (código %d)", op, code)
}

func (s *DavStore) List(dir string) ([]string, error) {
	c, b, err := s.do("PROPFIND", dir+"/", []byte(`<?xml version="1.0"?><propfind xmlns="DAV:"><prop><resourcetype/></prop></propfind>`),
		map[string]string{"Depth": "1", "Content-Type": "application/xml"})
	if err != nil {
		return nil, err
	}
	if c == 404 {
		return nil, nil
	}
	if c != 207 {
		return nil, davErr("listar", c)
	}
	var ms struct {
		R []struct {
			Href string `xml:"DAV: href"`
		} `xml:"DAV: response"`
	}
	if err := xml.Unmarshal(b, &ms); err != nil {
		return nil, err
	}
	var out []string
	for i, r := range ms.R {
		h := r.Href
		if u, e := url.Parse(h); e == nil {
			h = u.Path
		}
		n := path.Base(strings.TrimSuffix(h, "/"))
		if i == 0 && n == path.Base(dir) { // o primeiro item é a própria pasta
			continue
		}
		out = append(out, n)
	}
	return out, nil
}

func (s *DavStore) Get(p string) ([]byte, error) {
	c, b, err := s.do("GET", p, nil, nil)
	if err != nil {
		return nil, err
	}
	if c == 404 {
		return nil, ErrNotFound
	}
	if c != 200 {
		return nil, davErr("baixar", c)
	}
	return b, nil
}

func (s *DavStore) mkdirs(dir string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.made == nil {
		s.made = map[string]bool{}
	}
	cur := ""
	for _, part := range strings.Split(dir, "/") {
		if part == "." || part == "" {
			continue
		}
		cur = path.Join(cur, part)
		if s.made[cur] {
			continue
		}
		c, _, err := s.do("MKCOL", cur+"/", nil, nil)
		if err != nil {
			return err
		}
		if c != 201 && c != 405 && c != 301 && c != 409 && c != 200 { // 405 = já existe
			return davErr("criar pasta", c)
		}
		s.made[cur] = true
	}
	return nil
}

func (s *DavStore) Put(p string, data []byte) error {
	if err := s.mkdirs(path.Dir(p)); err != nil {
		return err
	}
	c, _, err := s.do("PUT", p, data, map[string]string{"Content-Type": "application/octet-stream"})
	if err != nil {
		return err
	}
	if c < 200 || c > 299 {
		return davErr("enviar", c)
	}
	return nil
}

func (s *DavStore) Delete(p string) error {
	c, _, err := s.do("DELETE", p, nil, nil)
	if err != nil {
		return err
	}
	if c != 404 && (c < 200 || c > 299) {
		return davErr("apagar", c)
	}
	return nil
}
