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
	"path"
	"slices"
	"strings"
	"sync"
	"time"
)

/*
Google Drive direto, sem servidor no meio.

Permissão "drive.file": o SaveTide só enxerga os arquivos que ele mesmo criou, nunca o resto do Drive.
Cada arquivo leva duas etiquetas invisíveis (appProperties): "stp" = resumo do caminho e "std" = resumo da pasta.
A busca é pela etiqueta, então tudo continua funcionando mesmo se você renomear ou mover arquivos no Drive.
*/

var (
	GoogleAPI  = "https://www.googleapis.com" // trocados só nos testes
	GoogleAuth = "https://oauth2.googleapis.com"
)

const googleScope = "https://www.googleapis.com/auth/drive.file"

// ErrLogin avisa que o Google não aceita mais o acesso guardado.
var ErrLogin = errors.New("o Google pediu um novo login; entre de novo em Ajustes, Cofre")

type DriveStore struct {
	ID, Secret, Refresh string
	IDsFile             string // guarda o código dos dois arquivos essenciais
	Me                  string

	tokenMu sync.Mutex // uma renovação de acesso por vez
	access  string
	exp     time.Time

	mu    sync.Mutex        // protege os mapas abaixo; nunca fica preso durante um pedido
	ids   map[string]string // caminho -> código do arquivo
	tags  map[string]string // etiqueta "stp" -> código, da lista completa
	gone  map[string]bool   // apagados agora há pouco; a busca do Google pode demorar a perceber
	head  []byte            // savetide.json nunca muda
	first sync.Mutex        // leitura inicial dos códigos guardados
	all   sync.Mutex        // leitura da lista completa
	dirs  sync.Map          // caminho -> *sync.Mutex: cada pasta é criada uma vez só
	seen  time.Time         // quando a lista completa foi lida
}

func pathTag(p string) string { s := sha256.Sum256([]byte(p)); return hex.EncodeToString(s[:])[:32] }

// ClientFromJSON aceita o arquivo baixado do Google ({"installed":{...}}) ou só {client_id, client_secret}.
func ClientFromJSON(b []byte) (id, secret string) {
	type c struct {
		ID     string `json:"client_id"`
		Secret string `json:"client_secret"`
	}
	var f struct {
		c
		Installed, Web c
	}
	if json.Unmarshal(b, &f) != nil {
		return "", ""
	}
	for _, x := range []c{f.Installed, f.Web, f.c} {
		if x.ID != "" && x.Secret != "" {
			return x.ID, x.Secret
		}
	}
	return "", ""
}

// ---------- login por código (o mesmo usado por TVs) ----------

type DeviceCode struct {
	Device   string `json:"device_code"`
	Code     string `json:"user_code"`
	URL      string `json:"verification_url"`
	Interval int    `json:"interval"`
	Expires  int    `json:"expires_in"`
}

type tokenReply struct {
	Access  string `json:"access_token"`
	Refresh string `json:"refresh_token"`
	Expires int    `json:"expires_in"`
	Scope   string `json:"scope"`
	Error   string `json:"error"`
	Desc    string `json:"error_description"`
}

func googleForm(p string, f url.Values, out any) error {
	r, err := davClient.PostForm(GoogleAuth+p, f)
	if err != nil {
		return fmt.Errorf("sem resposta do Google: %w", err)
	}
	defer r.Body.Close()
	b, err := io.ReadAll(io.LimitReader(r.Body, 1<<20))
	if err != nil {
		return err
	}
	if json.Unmarshal(b, out) != nil {
		return fmt.Errorf("resposta inesperada do Google (código %d)", r.StatusCode)
	}
	return nil
}

func googleMsg(code, desc string) error {
	switch code {
	case "invalid_client", "unauthorized_client":
		return errors.New("o Google não reconheceu o ID ou a chave do cliente. O tipo precisa ser \"TVs e dispositivos com entrada limitada\"")
	case "access_denied":
		return errors.New("o acesso foi recusado na página do Google")
	case "expired_token", "invalid_grant":
		return errors.New("o código venceu; peça outro")
	}
	return fmt.Errorf("o Google recusou: %s %s", code, desc)
}

func GoogleStart(id string) (DeviceCode, error) {
	var d struct {
		DeviceCode
		Error string `json:"error"`
		Desc  string `json:"error_description"`
	}
	if err := googleForm("/device/code", url.Values{"client_id": {id}, "scope": {googleScope}}, &d); err != nil {
		return d.DeviceCode, err
	}
	if d.Error != "" || d.Device == "" {
		return d.DeviceCode, googleMsg(d.Error, d.Desc)
	}
	d.Interval = max(d.Interval, 5)
	return d.DeviceCode, nil
}

// GooglePoll pergunta se a pessoa já autorizou. Devolve "" enquanto ainda não.
func GooglePoll(id, secret, device string) (refresh string, slow bool, err error) {
	var t tokenReply
	err = googleForm("/token", url.Values{"client_id": {id}, "client_secret": {secret}, "device_code": {device}, "grant_type": {"urn:ietf:params:oauth:grant-type:device_code"}}, &t)
	if err != nil || t.Error == "authorization_pending" {
		return "", false, err
	}
	if t.Error == "slow_down" {
		return "", true, nil
	}
	if t.Error != "" || t.Refresh == "" {
		return "", false, googleMsg(t.Error, t.Desc)
	}
	if t.Scope != "" && !slices.Contains(strings.Fields(t.Scope), googleScope) {
		return "", false, errors.New("faltou marcar a permissão do Google Drive na página do Google; tente de novo")
	}
	return t.Refresh, false, nil
}

func (s *DriveStore) token(bad string) (string, error) {
	s.tokenMu.Lock()
	defer s.tokenMu.Unlock()
	if s.access == bad {
		s.access = ""
	}
	if s.access != "" && time.Now().Before(s.exp) {
		return s.access, nil
	}
	var t tokenReply
	if err := googleForm("/token", url.Values{"client_id": {s.ID}, "client_secret": {s.Secret}, "refresh_token": {s.Refresh}, "grant_type": {"refresh_token"}}, &t); err != nil {
		return "", err
	}
	if t.Error == "invalid_grant" {
		return "", ErrLogin
	}
	if t.Access == "" {
		return "", googleMsg(t.Error, t.Desc)
	}
	s.access, s.exp = t.Access, time.Now().Add(time.Duration(t.Expires-60)*time.Second)
	return s.access, nil
}

// ---------- chamadas ----------

func (s *DriveStore) call(method, u, ctype string, body []byte) (int, []byte, http.Header, error) {
	renewed, bad := false, ""
	for try := 0; ; try++ {
		tk, err := s.token(bad)
		if err != nil {
			return 0, nil, nil, err
		}
		rq, err := http.NewRequest(method, u, bytes.NewReader(body))
		if err != nil {
			return 0, nil, nil, err
		}
		rq.Header.Set("Authorization", "Bearer "+tk)
		if ctype != "" {
			rq.Header.Set("Content-Type", ctype)
		}
		r, err := davClient.Do(rq)
		if err != nil {
			return 0, nil, nil, fmt.Errorf("sem resposta do Google Drive: %w", err)
		}
		b, err := io.ReadAll(io.LimitReader(r.Body, MaxBlob))
		r.Body.Close()
		if err != nil {
			return 0, nil, nil, err
		}
		t := string(b)
		switch {
		case r.StatusCode == 401 && !renewed:
			renewed, bad = true, tk
			continue
		case r.StatusCode == 401:
			return 0, nil, nil, ErrLogin
		case r.StatusCode == 403 && strings.Contains(t, "storageQuotaExceeded"):
			return 0, nil, nil, errors.New("seu Google Drive está sem espaço")
		case r.StatusCode == 403 && strings.Contains(t, "accessNotConfigured"):
			return 0, nil, nil, errors.New("ative a Google Drive API no seu projeto do Google Cloud e espere alguns minutos")
		case (r.StatusCode == 429 || r.StatusCode >= 500 || r.StatusCode == 403 && strings.Contains(t, "ateLimitExceeded")) && try < 4:
			time.Sleep(time.Second << try) // Google ocupado: espera 1, 2, 4, 8 s
			continue
		}
		return r.StatusCode, b, r.Header, nil
	}
}

func driveErr(op string, c int) error {
	return fmt.Errorf("o Google Drive recusou %s (código %d)", op, c)
}

type driveFile struct {
	ID      string `json:"id"`
	Name    string `json:"name"`
	Trashed bool   `json:"trashed"`
	Props   struct {
		Stp string `json:"stp"`
	} `json:"appProperties"`
}

// query devolve os arquivos que batem com a busca, do mais antigo para o mais novo.
func (s *DriveStore) query(expr, fields string) ([]driveFile, error) {
	var out []driveFile
	page := ""
	for {
		q := url.Values{"q": {expr}, "fields": {"nextPageToken,files(" + fields + ")"}, "orderBy": {"createdTime"}, "pageSize": {"1000"}, "spaces": {"drive"}}
		if page != "" {
			q.Set("pageToken", page)
		}
		c, b, _, err := s.call("GET", GoogleAPI+"/drive/v3/files?"+q.Encode(), "", nil)
		if err != nil {
			return nil, err
		}
		var r struct {
			Next  string      `json:"nextPageToken"`
			Files []driveFile `json:"files"`
		}
		if c != 200 || json.Unmarshal(b, &r) != nil {
			return nil, driveErr("procurar", c)
		}
		s.mu.Lock()
		for _, f := range r.Files {
			if !s.gone[f.ID] {
				out = append(out, f)
			}
		}
		s.mu.Unlock()
		if page = r.Next; page == "" {
			return out, nil
		}
	}
}

// find devolve os arquivos com a etiqueta.
func (s *DriveStore) find(key, p string) ([]driveFile, error) {
	return s.query(fmt.Sprintf("appProperties has { key='%s' and value='%s' } and trashed = false", key, pathTag(p)), "id,name")
}

// index lê, uma vez só, o código de todos os arquivos do SaveTide. Poupa uma busca por arquivo.
func (s *DriveStore) index() error {
	s.all.Lock()
	defer s.all.Unlock()
	s.mu.Lock()
	done := s.tags != nil
	s.mu.Unlock()
	if done {
		return nil
	}
	fs, err := s.query("trashed = false", "id,name,appProperties")
	if err != nil {
		return err
	}
	tags := map[string]string{}
	for _, f := range fs {
		if t := f.Props.Stp; t != "" && tags[t] == "" { // repetido? vale o mais antigo
			tags[t] = f.ID
		}
	}
	s.mu.Lock()
	s.tags, s.seen = tags, time.Now()
	s.mu.Unlock()
	return nil
}

// essential: perder de vista um destes criaria um histórico novo por engano. O código deles fica
// guardado neste dispositivo, porque a busca do Google pode demorar a mostrar arquivos recém-criados.
func (s *DriveStore) essential(p string) bool {
	return p == "savetide.json" || p == "devices/"+s.Me+".json"
}

func (s *DriveStore) remember(p, id string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.ids[p] = id
	if s.essential(p) && s.IDsFile != "" {
		keep := map[string]string{"savetide.json": s.ids["savetide.json"], "devices/" + s.Me + ".json": s.ids["devices/"+s.Me+".json"]}
		b, _ := json.Marshal(keep)
		WriteAtomic(s.IDsFile, b)
	}
}

func (s *DriveStore) forget(p, id string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.ids[p] == id {
		delete(s.ids, p)
	}
	if s.tags[pathTag(p)] == id {
		delete(s.tags, pathTag(p))
	}
}

// alive confere se o arquivo ainda existe e não foi para a lixeira.
func (s *DriveStore) alive(id string) (bool, error) {
	if id == "" {
		return false, nil
	}
	c, b, _, err := s.call("GET", GoogleAPI+"/drive/v3/files/"+url.PathEscape(id)+"?fields=id,trashed", "", nil)
	if err != nil {
		return false, err
	}
	if c == 404 {
		return false, nil
	}
	if c != 200 {
		return false, driveErr("abrir o cofre", c)
	}
	var f driveFile
	return json.Unmarshal(b, &f) != nil || !f.Trashed, nil
}

// load lê os códigos guardados neste dispositivo, na primeira vez.
func (s *DriveStore) load() error {
	s.first.Lock()
	defer s.first.Unlock()
	if s.ids != nil {
		return nil
	}
	ids := map[string]string{}
	if b, err := os.ReadFile(s.IDsFile); err == nil {
		json.Unmarshal(b, &ids)
	}
	var keys []string
	for k := range ids {
		keys = append(keys, k)
	}
	ok := make([]bool, len(keys))
	if err := each(len(keys), 4, func(i int) (err error) { ok[i], err = s.alive(ids[keys[i]]); return }); err != nil {
		return err
	}
	for i, k := range keys {
		if !ok[i] {
			delete(ids, k)
		}
	}
	s.mu.Lock()
	s.ids = ids
	s.mu.Unlock()
	return nil
}

func (s *DriveStore) known(p string) string {
	s.mu.Lock()
	defer s.mu.Unlock()
	if id := s.ids[p]; id != "" {
		return id
	}
	if s.essential(p) {
		return ""
	}
	return s.tags[pathTag(p)]
}

// lookup acha o código do arquivo. Com create, confia na lista completa se ela acabou de ser lida.
func (s *DriveStore) lookup(p string, create bool) (string, error) {
	if err := s.load(); err != nil {
		return "", err
	}
	if id := s.known(p); id != "" {
		return id, nil
	}
	if !s.essential(p) {
		if err := s.index(); err != nil {
			return "", err
		}
		if id := s.known(p); id != "" {
			return id, nil
		}
		s.mu.Lock()
		fresh := time.Since(s.seen) < 2*time.Minute
		s.mu.Unlock()
		if create && fresh {
			return "", nil
		}
	}
	fs, err := s.find("stp", p) // criado depois da lista, por outro dispositivo?
	if err != nil || len(fs) == 0 {
		return "", err
	}
	s.remember(p, fs[0].ID) // repetido? todos os dispositivos escolhem o mais antigo
	return fs[0].ID, nil
}

// folder acha ou cria a pasta.
func (s *DriveStore) folder(p string) (string, error) {
	if p == "." {
		p = ""
	}
	l, _ := s.dirs.LoadOrStore(p, new(sync.Mutex))
	l.(*sync.Mutex).Lock()
	defer l.(*sync.Mutex).Unlock()
	if id, err := s.lookup(p+"/", true); id != "" || err != nil {
		return id, err
	}
	meta := map[string]any{"name": "SaveTide", "mimeType": "application/vnd.google-apps.folder", "appProperties": map[string]string{"stp": pathTag(p + "/")}}
	if p != "" {
		up, err := s.folder(path.Dir(p))
		if err != nil {
			return "", err
		}
		meta["name"], meta["parents"] = path.Base(p), []string{up}
	}
	b, _ := json.Marshal(meta)
	c, r, _, err := s.call("POST", GoogleAPI+"/drive/v3/files?fields=id", "application/json; charset=UTF-8", b)
	if err != nil {
		return "", err
	}
	var f driveFile
	if c != 200 || json.Unmarshal(r, &f) != nil || f.ID == "" {
		return "", driveErr("criar pasta", c)
	}
	s.remember(p+"/", f.ID)
	return f.ID, nil
}

func (s *DriveStore) List(dir string) ([]string, error) {
	if err := s.load(); err != nil {
		return nil, err
	}
	fs, err := s.find("std", dir)
	if err != nil {
		return nil, err
	}
	var out []string
	for _, f := range fs {
		if slices.Contains(out, f.Name) {
			continue
		}
		if p := dir + "/" + f.Name; s.known(p) == "" {
			s.remember(p, f.ID)
		}
		out = append(out, f.Name)
	}
	if me := s.Me + ".json"; dir == "devices" && !slices.Contains(out, me) {
		// Recém-criado (a busca demora a mostrar) ou removido do cofre por outro dispositivo?
		if id := s.known("devices/" + me); id != "" {
			ok, err := s.alive(id)
			if err != nil {
				return nil, err
			}
			if ok {
				out = append(out, me)
			} else {
				s.forget("devices/"+me, id)
			}
		}
	}
	return out, nil
}

func (s *DriveStore) Get(p string) ([]byte, error) {
	s.mu.Lock()
	head := s.head
	s.mu.Unlock()
	if p == "savetide.json" && head != nil {
		return head, nil
	}
	id, err := s.lookup(p, false)
	if err != nil {
		return nil, err
	}
	if id == "" {
		return nil, ErrNotFound
	}
	c, b, _, err := s.call("GET", GoogleAPI+"/drive/v3/files/"+url.PathEscape(id)+"?alt=media", "", nil)
	if err != nil {
		return nil, err
	}
	if c == 404 {
		s.forget(p, id)
		return nil, ErrNotFound
	}
	if c != 200 {
		return nil, driveErr("baixar", c)
	}
	if p == "savetide.json" {
		s.mu.Lock()
		s.head = b
		s.mu.Unlock()
	}
	return b, nil
}

const octet = "application/octet-stream"

func (s *DriveStore) Put(p string, data []byte) error {
	id, err := s.lookup(p, true)
	if err != nil {
		return err
	}
	if id == "" {
		return s.Create(p, data)
	}
	c, _, _, err := s.call("PATCH", GoogleAPI+"/upload/drive/v3/files/"+url.PathEscape(id)+"?uploadType=media&fields=id", octet, data)
	if err == nil && c != 200 {
		err = driveErr("atualizar", c)
	}
	return err
}

// Create envia um arquivo novo.
func (s *DriveStore) Create(p string, data []byte) error {
	if err := s.load(); err != nil {
		return err
	}
	up, err := s.folder(path.Dir(p))
	if err != nil {
		return err
	}
	meta, _ := json.Marshal(map[string]any{"name": path.Base(p), "parents": []string{up}, "appProperties": map[string]string{"stp": pathTag(p), "std": pathTag(path.Dir(p))}})
	var c int
	var b []byte
	if len(data) <= 4<<20 {
		const sep = "savetide-7f3a91c2d4"
		body := slices.Concat([]byte("--"+sep+"\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n"), meta, []byte("\r\n--"+sep+"\r\nContent-Type: "+octet+"\r\n\r\n"), data, []byte("\r\n--"+sep+"--\r\n"))
		c, b, _, err = s.call("POST", GoogleAPI+"/upload/drive/v3/files?uploadType=multipart&fields=id", "multipart/related; boundary="+sep, body)
	} else { // arquivos grandes: o Google devolve um endereço próprio para o envio
		var h http.Header
		c, b, h, err = s.call("POST", GoogleAPI+"/upload/drive/v3/files?uploadType=resumable&fields=id", "application/json; charset=UTF-8", meta)
		if err == nil && c == 200 {
			loc := h.Get("Location")
			if !strings.HasPrefix(loc, GoogleAPI+"/") {
				return errors.New("resposta inesperada do Google Drive")
			}
			c, b, _, err = s.call("PUT", loc, octet, data)
		}
	}
	if err != nil {
		return err
	}
	var f driveFile
	if c != 200 && c != 201 || json.Unmarshal(b, &f) != nil || f.ID == "" {
		return driveErr("enviar", c)
	}
	s.remember(p, f.ID)
	return nil
}

// Delete manda para a lixeira do Drive: dá para recuperar por 30 dias.
func (s *DriveStore) Delete(p string) error {
	id, err := s.lookup(p, false)
	if err != nil || id == "" {
		return err
	}
	c, _, _, err := s.call("PATCH", GoogleAPI+"/drive/v3/files/"+url.PathEscape(id)+"?fields=id", "application/json", []byte(`{"trashed":true}`))
	if err == nil && c != 200 && c != 404 {
		err = driveErr("apagar", c)
	}
	if err == nil {
		s.mu.Lock()
		if s.gone == nil {
			s.gone = map[string]bool{}
		}
		s.gone[id] = true
		s.mu.Unlock()
		s.forget(p, id)
	}
	return err
}
