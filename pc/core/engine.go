package core

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"sort"
	"strings"
	"sync"
	"time"
)

type Config struct {
	DeviceID      string     `json:"deviceId"`
	DeviceName    string     `json:"deviceName"`
	VaultKind     string     `json:"vaultKind"` // "gdrive", "folder" ou "webdav"
	VaultPath     string     `json:"vaultPath"`
	DavURL        string     `json:"davUrl"`
	DavUser       string     `json:"davUser"`
	DavPass       string     `json:"davPass"`
	GoogleID      string     `json:"googleId"`
	GoogleSecret  string     `json:"googleSecret"`
	GoogleRefresh string     `json:"googleRefresh"`
	Emulators     []Emulator `json:"emulators"`
	Keep          int        `json:"keep"` // versões guardadas por jogo; 0 = todas
	AutoPush      bool       `json:"autoPush"`
	AutoPull      bool       `json:"autoPull"`
	LanOn         bool       `json:"lanOn"`
	LanPort       int        `json:"lanPort"`
	LanCode       string     `json:"lanCode"`
	Background    bool       `json:"background"`
	Theme         string     `json:"theme"`
	Motion        bool       `json:"motion"`
	BigText       bool       `json:"bigText"`
	Lang          string     `json:"lang"` // "pt", "en" ou "" (segue o sistema)
	Music         bool       `json:"music"`
	Volume        int        `json:"volume"`  // 0 a 100
	Updates       bool       `json:"updates"` // avisar ao abrir quando houver versão nova
	Thumb         string     `json:"thumb"`   // miniaturas: "v" capa em pé, "h" deitada, "save" imagem do save
	Ready         bool       `json:"ready"`   // passou pela configuração inicial
}

// Item é uma linha da tela: um jogo, com o lado local e o lado do cofre.
type Item struct {
	Emu      string   `json:"emu"`
	Key      string   `json:"key"`
	Title    string   `json:"title"`
	State    string   `json:"state"`
	HasIcon  bool     `json:"hasIcon"`
	Cover    *Cover   `json:"cover"`
	LocalAt  int64    `json:"localAt"`
	LocalSz  int64    `json:"localSize"`
	HasLocal bool     `json:"hasLocal"`
	Here     bool     `json:"here"` // o emulador está configurado neste dispositivo
	SyncAt   int64    `json:"syncAt"`
	Revs     []RevOut `json:"revs"`
}

type RevOut struct {
	Rev
	Device  string `json:"device"`
	Pinned  bool   `json:"pinned"`
	Note    string `json:"note"`
	Current bool   `json:"current"` // igual ao que está neste dispositivo agora
}

type base struct {
	Hash string `json:"hash"`
	At   int64  `json:"at"`
}

type Engine struct {
	covering sync.Mutex // uma busca de capas por vez
	mu       sync.Mutex
	Dir      string // pasta de configuração
	Cfg      Config
	cache    HashCache
	bases    map[string]base // "cofre|emu/jogo" -> última sincronização

	gen    int   // muda a cada alteração; uma leitura antiga nunca passa por cima de uma nova
	stale  bool  // mostrando a cópia guardada da última vez, antes de falar com a internet
	fail   error // por que a última leitura não funcionou
	snap   []byte
	tried  bool  // já tentou abrir o cofre nesta execução
	store  Store // reaproveitada entre leituras: guarda login e códigos do Drive
	vault  *Vault
	locals map[string]map[string]*Local
	errs   map[string]string // erro por emulador
}

func NewEngine(dir string) (*Engine, error) {
	g := &Engine{Dir: dir, bases: map[string]base{}}
	g.Cfg = Config{Keep: 20, LanOn: true, LanPort: 8787, Theme: "mare", Motion: true, Thumb: "v", Music: true, Volume: 35, Updates: true, VaultKind: "gdrive"}
	b, err := os.ReadFile(filepath.Join(dir, "config.json"))
	if err == nil {
		if err = json.Unmarshal(b, &g.Cfg); err != nil {
			return nil, fmt.Errorf("config.json ilegível em %s: %w", dir, err)
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return nil, err
	}
	if b, err = os.ReadFile(filepath.Join(dir, "sync.json")); err == nil {
		json.Unmarshal(b, &g.bases) // se estiver ruim, o pior caso é perguntar em vez de decidir
	}
	if g.bases == nil {
		g.bases = map[string]base{}
	}
	if g.Cfg.DeviceID == "" {
		g.Cfg.DeviceID = NewID(6)
		g.Cfg.DeviceName, _ = os.Hostname()
	}
	if g.Cfg.DeviceName == "" {
		g.Cfg.DeviceName = "PC"
	}
	if g.Cfg.LanCode == "" {
		g.Cfg.LanCode = NewCode()
	}
	return g, g.saveCfg()
}

// NewCode cria o código de 8 números que o Switch usa para entrar.
func NewCode() string {
	out := ""
	for len(out) < 8 {
		for _, c := range NewID(8) {
			if c >= '0' && c <= '9' && len(out) < 8 {
				out += string(c)
			}
		}
	}
	return out
}

func (g *Engine) saveCfg() error {
	b, _ := json.MarshalIndent(g.Cfg, "", "  ")
	return WriteAtomic(filepath.Join(g.Dir, "config.json"), b)
}

func (g *Engine) Config() Config {
	g.mu.Lock()
	defer g.mu.Unlock()
	c := g.Cfg
	c.Emulators = append([]Emulator{}, c.Emulators...)
	return c
}

// SetConfig altera a configuração e refaz a leitura.
func (g *Engine) SetConfig(f func(*Config) error) error {
	g.mu.Lock()
	defer g.mu.Unlock()
	c := g.Cfg
	if err := f(&c); err != nil {
		return err
	}
	seen := map[string]bool{}
	for i := range c.Emulators {
		e := &c.Emulators[i]
		e.Path = filepath.Clean(e.Path)
		if e.ID == "" || e.ID != Slug(e.ID) || seen[e.ID] {
			return fmt.Errorf("identificador de emulador inválido ou repetido: %q", e.ID)
		}
		if _, ok := map[string]bool{KindPSP: true, KindFolders: true, KindFiles: true, KindSingle: true, KindSwitch: true}[e.Kind]; !ok {
			return errors.New("tipo de pasta desconhecido")
		}
		if !filepath.IsAbs(e.Path) || filepath.Dir(e.Path) == e.Path {
			return errors.New("escolha uma pasta de saves, não a raiz do disco")
		}
		// O cofre dentro da pasta de saves (ou o contrário) criaria cópias de cópias.
		if c.VaultKind == "folder" && c.VaultPath != "" && (inside(c.VaultPath, e.Path) || inside(e.Path, c.VaultPath)) {
			return fmt.Errorf("a pasta do cofre e a de %s não podem ficar uma dentro da outra", e.Name)
		}
		seen[e.ID] = true
	}
	old := g.Cfg
	g.Cfg = c
	g.gen++
	if old.place() != c.place() || c.GoogleRefresh != old.GoogleRefresh || c.DavPass != old.DavPass {
		g.vault, g.store, g.tried, g.fail = nil, nil, false, nil // outro cofre ou outra conta
		os.Remove(g.snapFile())
		g.snap = nil
	} else if g.vault != nil && (old.DeviceName != c.DeviceName || !slices.Equal(old.Emulators, c.Emulators)) {
		me := g.me()
		g.vault.Me.Name, g.vault.Me.Emulators, g.vault.dirty = me.Name, me.Emulators, true
		g.vault.merge()
		g.scan()
	}
	return g.saveCfg()
}

// place identifica o cofre: se mudar, nada do que está na memória vale.
func (c Config) place() string {
	return strings.Join([]string{c.VaultKind, c.VaultPath, c.DavURL, c.DavUser, c.GoogleID, c.DeviceID}, "\n")
}

func inside(a, b string) bool {
	if runtime.GOOS == "windows" {
		a, b = strings.ToLower(a), strings.ToLower(b)
	}
	r, err := filepath.Rel(b, a)
	return err == nil && (r == "." || filepath.IsLocal(r))
}

// Slug transforma "Meu Emulador" em "meu-emulador".
func Slug(s string) string {
	out := []rune{}
	for _, r := range strings.ToLower(s) {
		if r >= 'a' && r <= 'z' || r >= '0' && r <= '9' {
			out = append(out, r)
		} else if len(out) > 0 && out[len(out)-1] != '-' {
			out = append(out, '-')
		}
	}
	return strings.Trim(string(out), "-")
}

func (g *Engine) openStore() (Store, error) {
	c := g.Cfg
	if c.VaultKind == "gdrive" {
		if c.GoogleRefresh == "" {
			return nil, errors.New("entre com o Google em Ajustes, Cofre")
		}
		return &DriveStore{ID: c.GoogleID, Secret: c.GoogleSecret, Refresh: c.GoogleRefresh, Me: c.DeviceID, IDsFile: filepath.Join(g.Dir, "gdrive.json")}, nil
	}
	if c.VaultKind == "webdav" {
		if c.DavURL == "" {
			return nil, errors.New("falta o endereço da nuvem WebDAV")
		}
		return &DavStore{URL: c.DavURL, User: c.DavUser, Pass: c.DavPass}, nil
	}
	if c.VaultPath == "" {
		return nil, errors.New("escolha onde guardar o cofre")
	}
	return FolderStore{c.VaultPath}, nil
}

// me descreve este dispositivo para o cofre.
func (g *Engine) me() Journal {
	me := Journal{ID: g.Cfg.DeviceID, Name: g.Cfg.DeviceName, Platform: runtime.GOOS, Emulators: []EmuInfo{}}
	for _, e := range g.Cfg.Emulators {
		if e.Enabled {
			me.Emulators = append(me.Emulators, EmuInfo{e.ID, e.Name, e.Kind})
		}
	}
	return me
}

func (g *Engine) opened() (Store, error) {
	if g.store == nil {
		st, err := g.openStore()
		if err != nil {
			return nil, err
		}
		g.store = st
	}
	return g.store, nil
}

// refresh relê o cofre com tudo travado. Refresh faz o mesmo sem travar a tela.
func (g *Engine) refresh() error {
	st, err := g.opened()
	if err != nil {
		g.tried = true
		return err
	}
	v, err := Open(st, g.me())
	return g.install(v, err)
}

func (g *Engine) install(v *Vault, err error) error {
	g.gen++
	g.tried = true
	g.fail = err
	if err != nil {
		g.stale = g.vault != nil // sem internet: mantém a última lista na tela
		return err
	}
	g.vault, g.stale = v, false
	g.scan()
	err = v.Announce()
	g.remember()
	return err
}

// Refresh relê o cofre. A internet é consultada sem travar o resto do programa; se algo mudou
// enquanto isso (um envio, por exemplo), a leitura é descartada, porque o outro já leu de novo.
func (g *Engine) Refresh() error {
	g.mu.Lock()
	st, err := g.opened()
	me, gen := g.me(), g.gen
	if err != nil {
		g.tried = true
		g.mu.Unlock()
		return err
	}
	g.mu.Unlock()
	v, err := Open(st, me)
	g.mu.Lock()
	defer g.mu.Unlock()
	if g.gen != gen && g.vault != nil && !g.stale {
		return nil
	}
	if g.gen != gen { // mudou o cofre no meio: lê de novo, agora com tudo parado
		return g.refresh()
	}
	return g.install(v, err)
}

// begin relê o cofre e trava o motor para uma mudança. Quem chama precisa destravar se não houver erro.
func (g *Engine) begin() error {
	if err := g.Refresh(); err != nil {
		return err
	}
	g.mu.Lock()
	if g.vault == nil || g.stale {
		if err := g.refresh(); err != nil {
			g.mu.Unlock()
			return err
		}
	}
	g.gen++
	return nil
}

// ---------- cópia para abrir na hora ----------

type snapshot struct {
	Place   string    `json:"place"`
	ID      string    `json:"id"`
	Me      Journal   `json:"me"`
	Devices []Journal `json:"devices"`
}

func (g *Engine) snapFile() string { return filepath.Join(g.Dir, "cofre.json") }

// remember guarda os diários para a próxima abertura mostrar a lista sem esperar a internet.
func (g *Engine) remember() {
	if g.Cfg.VaultKind == "folder" {
		return
	}
	if b, err := json.Marshal(snapshot{g.Cfg.place(), g.vault.ID, g.vault.Me, g.vault.Devices}); err == nil && !bytes.Equal(b, g.snap) {
		g.snap = b
		WriteAtomic(g.snapFile(), b)
	}
}

// recall mostra a última lista conhecida. Nenhuma decisão é tomada com ela: toda ação relê o cofre antes.
func (g *Engine) recall() bool {
	var s snapshot
	b, err := os.ReadFile(g.snapFile())
	if err != nil || json.Unmarshal(b, &s) != nil || s.Place != g.Cfg.place() || s.ID == "" {
		return false
	}
	st, err := g.opened()
	if err != nil {
		return false
	}
	me := g.me()
	s.Me.Name, s.Me.Emulators = me.Name, me.Emulators
	g.vault, g.stale = &Vault{St: st, ID: s.ID, Me: s.Me, Devices: s.Devices}, true
	g.vault.merge()
	g.scan()
	return true
}

// Stale diz se a tela está mostrando a última cópia conhecida, e o motivo se a leitura falhou.
func (g *Engine) Stale() (bool, error) { g.mu.Lock(); defer g.mu.Unlock(); return g.stale, g.fail }

func (g *Engine) scan() {
	g.locals, g.errs = map[string]map[string]*Local{}, map[string]string{}
	for _, e := range g.Cfg.Emulators {
		if !e.Enabled {
			continue
		}
		l, err := Scan(e, &g.cache)
		if err != nil {
			g.errs[e.ID] = err.Error()
			continue // sem leitura não há decisão: nada deste emulador será sincronizado
		}
		g.locals[e.ID] = l
	}
}

func (g *Engine) emu(id string) (Emulator, bool) {
	for _, e := range g.Cfg.Emulators {
		if e.ID == id && e.Enabled {
			return e, true
		}
	}
	return Emulator{}, false
}

func (g *Engine) baseKey(k string) string { return g.vault.ID + "|" + k }

func (g *Engine) setBase(k, hash string) {
	b := g.bases[g.baseKey(k)]
	if b.Hash == hash {
		return
	}
	g.bases[g.baseKey(k)] = base{hash, time.Now().UnixMilli()}
	d, _ := json.Marshal(g.bases)
	WriteAtomic(filepath.Join(g.Dir, "sync.json"), d)
}

func (g *Engine) state(emu, key string) (string, *Local) {
	l := g.locals[emu][key]
	k, h := emu+"/"+key, ""
	if l != nil {
		h = l.Hash
	}
	return g.vault.Compare(k, h, g.bases[g.baseKey(k)].Hash), l
}

// Items monta a lista mostrada na tela.
func (g *Engine) Items() ([]Item, map[string]string, []string, []Journal, error) {
	g.mu.Lock()
	defer g.mu.Unlock()
	if g.vault == nil && (g.tried || !g.recall()) {
		if err := g.refresh(); err != nil {
			return nil, nil, nil, nil, err
		}
	}
	keys := map[string][2]string{}
	for emu, ls := range g.locals {
		for key := range ls {
			keys[emu+"/"+key] = [2]string{emu, key}
		}
	}
	for k := range g.vault.Items {
		emu, key, _ := strings.Cut(k, "/")
		keys[k] = [2]string{emu, key}
	}
	out := []Item{}
	for k, p := range keys {
		_, here := g.emu(p[0])
		if here && g.locals[p[0]] == nil {
			here = false // pasta ilegível agora
		}
		st, l := g.state(p[0], p[1])
		it := Item{Emu: p[0], Key: p[1], Title: p[1], State: st, Here: here, SyncAt: g.bases[g.baseKey(k)].At, Revs: []RevOut{}}
		for _, r := range g.vault.Items[k] {
			it.Revs = append(it.Revs, RevOut{*r, r.Device, r.Mark.Pinned, r.Mark.Note, l != nil && l.Hash == r.Hash})
			it.HasIcon = it.HasIcon || r.Icon != ""
		}
		if c, ok := g.vault.Covers[k]; ok {
			it.Cover = &c
		}
		if len(it.Revs) > 0 {
			it.Title = it.Revs[0].Title
		}
		if l != nil {
			it.HasLocal, it.LocalAt, it.LocalSz = true, l.SavedAt, l.Size
			it.HasIcon = it.HasIcon || l.Icon != ""
			if l.Title != l.Key {
				it.Title = l.Title
			}
			if st == Synced {
				it.LocalAt = it.Revs[0].SavedAt // o horário do jogo, não o da cópia
				g.setBase(k, l.Hash)
			}
		}
		out = append(out, it)
	}
	sort.Slice(out, func(i, j int) bool { return out[i].newest() > out[j].newest() })
	return out, g.errs, g.vault.Warnings, append([]Journal{g.vault.Me}, g.vault.Devices...), nil
}

func (i Item) newest() int64 {
	if len(i.Revs) > 0 {
		return max(i.LocalAt, i.Revs[0].SavedAt)
	}
	return i.LocalAt
}

// send envia os arquivos de um save, sem registrar ainda.
func (g *Engine) send(emu, key string, auto bool) (Rev, error) {
	e, ok := g.emu(emu)
	l := g.locals[emu][key]
	if !ok || l == nil {
		return Rev{}, errors.New("não há save deste jogo neste dispositivo")
	}
	var icon []byte
	if l.Icon != "" {
		if b, err := os.ReadFile(l.Icon); err == nil && len(b) < 1<<20 {
			icon = b
		}
	}
	return g.vault.upload(e, l, icon, auto)
}

func (g *Engine) push(emu, key string, auto bool) error {
	r, err := g.send(emu, key, auto)
	if err == nil {
		_, err = g.vault.add(r)
	}
	if err == nil && !auto {
		g.sent(r)
	}
	return err
}

func (g *Engine) sent(r Rev) {
	g.locals[r.Emu][r.Game].Hash = r.Hash
	g.setBase(r.Emu+"/"+r.Game, r.Hash)
}

// pull baixa uma versão. got, se vier, é o zip já baixado.
func (g *Engine) pull(emu, key, id string, got []byte) error {
	e, ok := g.emu(emu)
	if !ok || g.locals[emu] == nil {
		return errors.New("configure a pasta deste emulador neste dispositivo primeiro")
	}
	if Running(emu) {
		return fmt.Errorf("feche o %s antes de baixar, senão ele pode gravar por cima", e.Name)
	}
	k := emu + "/" + key
	r := g.vault.Find(id)
	if id == "" && len(g.vault.Items[k]) > 0 {
		r = g.vault.Items[k][0]
	}
	if r == nil || r.Emu != emu || r.Game != key {
		return errors.New("versão não encontrada; atualize a lista")
	}
	b, err := got, error(nil)
	if b == nil {
		b, err = g.vault.St.Get(r.Blob)
	}
	if err != nil {
		return err
	}
	files, err := Unpack(e.Kind, key, r.Hash, b)
	if err != nil {
		return err
	}
	l := g.locals[emu][key]
	// O save atual só existe aqui? Guarda no cofre antes de substituir.
	if l != nil && l.Hash != r.Hash && !g.savedAlive(k, l.Hash) {
		if err = g.push(emu, key, true); err != nil {
			return fmt.Errorf("não consegui guardar o save atual antes de trocar, então parei: %w", err)
		}
	}
	target := e
	if e.Kind == KindSwitch { // grava na pasta do save que o emulador já criou
		dir := ""
		if l != nil {
			dir = l.Dir
		} else if m, err := switchSaves(SwitchBase(e.Path)); err == nil {
			dir = m[key]
		}
		if dir == "" {
			return fmt.Errorf("abra o jogo uma vez no %s, para ele criar o save; depois baixe daqui", e.Name)
		}
		target = Emulator{ID: e.ID, Name: e.Name, Kind: e.Kind, Path: dir}
	}
	if err = Replace(target, l, files); err != nil {
		return err
	}
	g.setBase(k, r.Hash)
	if g.vault.Items[k][0].Hash != r.Hash {
		_, err = g.vault.Promote(r)
	}
	g.scan()
	return err
}

func (g *Engine) savedAlive(k, hash string) bool {
	for _, r := range g.vault.Items[k] {
		if r.Hash == hash {
			return true
		}
	}
	return false
}

// Push, Pull e SyncAll sempre releem o cofre antes, para não decidir com informação velha.
func (g *Engine) Push(emu, key string) error {
	if err := g.begin(); err != nil {
		return err
	}
	defer g.mu.Unlock()
	defer g.remember()
	r, err := g.send(emu, key, false)
	if err != nil {
		return err
	}
	return g.register([]Rev{r})
}

// register anota no diário, de uma vez só, as versões já enviadas e apaga as que passaram do limite.
func (g *Engine) register(rs []Rev) error {
	if len(rs) == 0 {
		return nil
	}
	g.vault.hold = true
	for _, r := range rs {
		g.vault.add(r)
	}
	for _, r := range rs {
		g.vault.Prune(r.Emu+"/"+r.Game, g.Cfg.Keep)
	}
	if err := g.vault.flush(); err != nil {
		g.vault.Me.Revs = slices.DeleteFunc(g.vault.Me.Revs, func(o Rev) bool { return slices.ContainsFunc(rs, func(r Rev) bool { return r.ID == o.ID }) })
		g.vault.trash = nil
		g.vault.merge()
		g.stale = true // relê tudo antes da próxima ação
		return err
	}
	for _, r := range rs {
		g.sent(r)
	}
	return nil
}

func (g *Engine) Pull(emu, key, id string) error {
	if err := g.begin(); err != nil {
		return err
	}
	defer g.mu.Unlock()
	defer g.remember()
	return g.pull(emu, key, id, nil)
}

// RemoveDevice tira um dispositivo do cofre sem perder o que ele enviou.
func (g *Engine) RemoveDevice(id string) error {
	if err := g.begin(); err != nil {
		return err
	}
	defer g.mu.Unlock()
	defer g.remember()
	return g.vault.Remove(id)
}

type SyncResult struct {
	Sent      int      `json:"sent"`
	Received  int      `json:"received"`
	Conflicts int      `json:"conflicts"`
	Errors    []string `json:"errors"`
}

// SyncAll resolve sozinho o que é óbvio. Conflitos ficam para a pessoa escolher.
func (g *Engine) SyncAll(doPush, doPull, newGames bool) (SyncResult, error) {
	res := SyncResult{Errors: []string{}}
	if err := g.begin(); err != nil {
		return res, err
	}
	defer g.mu.Unlock()
	type job struct{ emu, key, st string }
	var jobs []job
	for emu, ls := range g.locals {
		keys := map[string]bool{}
		for k := range ls {
			keys[k] = true
		}
		for k := range g.vault.Items {
			if em, key, _ := strings.Cut(k, "/"); em == emu {
				keys[key] = true
			}
		}
		for k := range keys {
			st, _ := g.state(emu, k)
			jobs = append(jobs, job{emu, k, st})
		}
	}
	fail := func(j job, err error) { res.Errors = append(res.Errors, j.key+": "+err.Error()) }
	var up, down []job
	for _, j := range jobs {
		switch j.st {
		case LocalNewer, LocalOnly:
			if doPush {
				up = append(up, j)
			}
		case CloudOnly:
			// Já esteve aqui e sumiu: provavelmente foi apagado de propósito. Não ressuscita.
			if doPull && newGames && g.bases[g.baseKey(j.emu+"/"+j.key)].Hash == "" {
				down = append(down, j)
			}
		case CloudNewer:
			if doPull {
				down = append(down, j)
			}
		case Conflict:
			res.Conflicts++
		}
	}
	if len(up)+len(down) == 0 {
		return res, nil
	}
	defer g.remember()
	// Envia os arquivos ao mesmo tempo e anota tudo numa gravação só.
	revs, errs := make([]Rev, len(up)), make([]error, len(up))
	each(len(up), 4, func(i int) error { revs[i], errs[i] = g.send(up[i].emu, up[i].key, false); return nil })
	var good []Rev
	for i, j := range up {
		if errs[i] != nil {
			fail(j, errs[i])
		} else {
			good = append(good, revs[i])
		}
	}
	if err := g.register(good); err != nil {
		return res, err
	}
	res.Sent = len(good)
	// Baixa de quatro em quatro, para não juntar muitos saves na memória; a troca é um jogo por vez.
	for len(down) > 0 {
		n := min(len(down), 4)
		got := make([][]byte, n)
		each(n, n, func(i int) error { // se falhar aqui, pull tenta de novo e explica o erro
			if rs := g.vault.Items[down[i].emu+"/"+down[i].key]; len(rs) > 0 {
				got[i], _ = g.vault.St.Get(rs[0].Blob)
			}
			return nil
		})
		for i, j := range down[:n] {
			if err := g.pull(j.emu, j.key, "", got[i]); err != nil {
				fail(j, err)
			} else {
				res.Received++
			}
		}
		down = down[n:]
	}
	return res, nil
}

func (g *Engine) Mark(id string, pinned *bool, note *string, del bool) error {
	if err := g.begin(); err != nil {
		return err
	}
	defer g.mu.Unlock()
	defer g.remember()
	r := g.vault.Find(id)
	if r == nil {
		return errors.New("versão não encontrada; atualize a lista")
	}
	// Apagar a atual faria os dispositivos voltarem para uma versão velha sem ninguém pedir.
	if del && g.vault.Items[r.Emu+"/"+r.Game][0].ID == id {
		return errors.New("esta é a versão atual; torne outra a atual antes de apagar")
	}
	return g.vault.SetMark([]string{id}, func(m *Mark) {
		if pinned != nil {
			m.Pinned = *pinned
		}
		if note != nil {
			m.Note = *note
		}
		m.Deleted = m.Deleted || del
	})
}

// Icon devolve a imagem do jogo, do save local ou do cofre.
func (g *Engine) Icon(emu, key string) ([]byte, error) {
	g.mu.Lock()
	if l := g.locals[emu][key]; l != nil && l.Icon != "" {
		defer g.mu.Unlock()
		return os.ReadFile(l.Icon)
	}
	p := ""
	var st Store
	if g.vault != nil {
		st = g.vault.St
		for _, r := range g.vault.Items[emu+"/"+key] {
			if r.Icon != "" {
				p = r.Icon
				break
			}
		}
	}
	g.mu.Unlock()
	if p == "" {
		return nil, ErrNotFound
	}
	return g.image(st, p)
}

// image lê uma imagem do cofre, com cópia local para abrir rápido e sem internet. Não trava o motor.
func (g *Engine) image(st Store, p string) ([]byte, error) {
	f := filepath.Join(g.Dir, "capas", pathTag(p))
	if b, err := os.ReadFile(f); err == nil && ImageExt(b) != "" {
		return b, nil
	}
	b, err := st.Get(p)
	if err != nil || ImageExt(b) == "" {
		return nil, ErrNotFound
	}
	WriteAtomic(f, b)
	return b, nil
}
