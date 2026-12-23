// SaveTide para PC. Abre uma janela própria (WebView2) e, fora do Windows, o navegador.
package main

import (
	"crypto/subtle"
	"embed"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"slices"
	"sort"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"savetide/core"
)

const Version = "0.9.1"

const help = `SaveTide ` + Version + ` - saves de emulador entre PC e Nintendo Switch

Uso: SaveTide.exe [opções]

  (sem opções)      abre a janela
  --background      inicia sem janela; o Switch continua conseguindo conectar
  --sync            sincroniza tudo uma vez, mostra o resultado e sai
  --list            lista os jogos e a situação de cada um
  --config PASTA    usa outra pasta de configuração
  --update          busca uma versão nova no GitHub, instala e sai
  --browser         abre no navegador em vez da janela própria
  --version         mostra a versão
  --help            mostra esta ajuda

Idioma: Ajustes, Aparência (português ou inglês).

Usage: SaveTide.exe [options]

  (no options)      open the window
  --background      start without a window; the Switch can still connect
  --sync            sync everything once, print the result and exit
  --list            list the games and their status
  --config FOLDER   use another settings folder
  --update          look for a new version on GitHub, install it and exit
  --browser         open in the browser instead of its own window
  --version         print the version
  --help            print this help

Language: Settings, Appearance (Portuguese or English).
`

//go:embed ui
var uiFS embed.FS

type app struct {
	g     *core.Engine
	lan   core.Lan
	token string
	mu    sync.Mutex
	lanE  string
	auto  core.SyncResult
	autoN int
	quit  chan struct{}

	relaunch []string     // como reabrir depois de atualizar
	updated  bool         // acabou de ser atualizado
	upPct    atomic.Int32 // andamento da atualização, 0 a 100
	upBusy   atomic.Bool

	appID, appSecret string // cadastro do app no Google, vindo do google.json ao lado do programa
}

// loadClient lê o google.json que acompanha o programa. Com ele, quem usa só clica em "Entrar com o Google".
// Aproveita e copia o arquivo para a pasta que vai para o Switch.
func (a *app) loadClient() {
	exe, err := os.Executable()
	if err != nil {
		return
	}
	dir := filepath.Dir(exe)
	fs, _ := filepath.Glob(filepath.Join(dir, "client_secret*.json"))
	for _, f := range append([]string{filepath.Join(dir, "google.json")}, fs...) {
		b, err := os.ReadFile(f)
		if err != nil {
			continue
		}
		if a.appID, a.appSecret = core.ClientFromJSON(b); a.appID == "" {
			continue
		}
		sw := filepath.Join(dir, "switch", "savetide")
		if st, err := os.Stat(sw); err == nil && st.IsDir() {
			j, _ := json.Marshal(map[string]string{"client_id": a.appID, "client_secret": a.appSecret})
			if old, _ := os.ReadFile(filepath.Join(sw, "google.json")); string(old) != string(j) {
				core.WriteAtomic(filepath.Join(sw, "google.json"), j)
			}
		}
		return
	}
}

func main() {
	cfgDir, _ := os.UserConfigDir()
	dir := flag.String("config", filepath.Join(cfgDir, "SaveTide"), "")
	bg := flag.Bool("background", false, "")
	doSync := flag.Bool("sync", false, "")
	list := flag.Bool("list", false, "")
	browser := flag.Bool("browser", false, "")
	ver := flag.Bool("version", false, "")
	update := flag.Bool("update", false, "")
	restarted := flag.Bool("restarted", false, "") // uso interno: reaberto depois de atualizar
	flag.Usage = func() { console(); fmt.Print(help) }
	flag.Parse()
	if *ver || *doSync || *list || *update {
		console()
	}
	if *ver {
		fmt.Println("SaveTide", Version)
		return
	}
	os.MkdirAll(*dir, 0o755)
	// Só uma cópia por vez: a segunda apenas mostra a janela da primeira.
	lock, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		fatal(err)
	}
	run := filepath.Join(*dir, "runtime.json")
	for i := 0; *restarted && i < 40 && alive(run) != ""; i++ { // espera a versão antiga fechar
		time.Sleep(250 * time.Millisecond)
	}
	if *restarted {
		time.Sleep(time.Second) // a janela antiga ainda solta os arquivos dela
	}
	if exe, err := os.Executable(); err == nil {
		go core.CleanUpdate(exe)
	}
	if u := alive(run); u != "" {
		if *doSync || *list || *update {
			fmt.Println("O SaveTide já está aberto; use a janela dele. / SaveTide is already open; use its window.")
			os.Exit(1)
		}
		if !*bg {
			show(u, *browser, *dir)
		}
		return
	}
	if *update {
		os.Exit(updateCLI())
	}
	g, err := core.NewEngine(*dir)
	if err != nil {
		fatal(err)
	}
	if *doSync || *list {
		os.Exit(cli(g, *doSync))
	}
	a := &app{updated: *restarted, relaunch: []string{"--restarted", "--config", *dir}, g: g, token: core.NewID(16), quit: make(chan struct{})}
	if *browser {
		a.relaunch = append(a.relaunch, "--browser")
	}
	a.loadClient()
	url := fmt.Sprintf("http://%s/?t=%s", lock.Addr(), a.token)
	b, _ := json.Marshal(map[string]string{"url": url})
	os.WriteFile(run, b, 0o600)
	defer os.Remove(run)
	a.startLan()
	go http.Serve(lock, a.routes(lock.Addr().String()))
	go a.loop()
	if !*bg {
		blocking := show(url, *browser, *dir)
		if blocking && !g.Config().Background {
			a.lan.Stop()
			return
		}
	}
	<-a.quit
	a.lan.Stop()
}

func updateCLI() int {
	u, err := core.LatestUpdate()
	if err != nil {
		fmt.Println("Erro:", err)
		return 1
	}
	if !core.Newer(u.Version, Version) {
		fmt.Println("SaveTide", Version, "já é a versão mais nova. / is already the newest version.")
		return 0
	}
	exe, err := os.Executable()
	if err == nil {
		err = u.Install(exe, func(_, _ int64) {})
	}
	if err != nil {
		fmt.Println("Erro:", err)
		return 1
	}
	fmt.Println("Atualizado / updated:", Version, "->", u.Version)
	return 0
}

// upgrade instala a última versão e reabre o programa.
func (a *app) upgrade() error {
	if !a.upBusy.CompareAndSwap(false, true) {
		return errors.New("a atualização já está em andamento")
	}
	defer a.upBusy.Store(false)
	a.upPct.Store(0)
	u, err := core.LatestUpdate()
	if err != nil {
		return err
	}
	if !core.Newer(u.Version, Version) {
		return errors.New("esta já é a versão mais nova")
	}
	exe, err := os.Executable()
	if err != nil {
		return err
	}
	if err := u.Install(exe, func(d, t int64) { a.upPct.Store(int32(d * 100 / max(t, 1))) }); err != nil {
		return err
	}
	go func() {
		time.Sleep(700 * time.Millisecond) // deixa a tela mostrar que terminou
		a.g.Pause()                        // nunca no meio de uma troca de save
		if err := exec.Command(exe, a.relaunch...).Start(); err != nil {
			message("SaveTide atualizado. Abra de novo. / Updated. Please open it again.")
		}
		a.lan.Stop()
		os.Remove(filepath.Join(a.g.Dir, "runtime.json"))
		os.Exit(0)
	}()
	return nil
}

func cli(g *core.Engine, sync bool) int {
	if sync {
		r, err := g.SyncAll(true, true, true)
		if err != nil {
			fmt.Println("Erro:", err)
			return 1
		}
		fmt.Printf("Enviados: %d  Baixados: %d  Precisam de escolha: %d\n", r.Sent, r.Received, r.Conflicts)
		for _, e := range r.Errors {
			fmt.Println("  Erro:", e)
		}
		return min(len(r.Errors), 1)
	}
	if err := g.Refresh(); err != nil {
		fmt.Println("Erro:", err)
		return 1
	}
	it, errs, _, _, err := g.Items()
	if err != nil {
		fmt.Println("Erro:", err)
		return 1
	}
	for _, i := range it {
		fmt.Printf("%-12s %-10s %-12s %s (%d versões)\n", i.Emu, i.Key, i.State, i.Title, len(i.Revs))
	}
	for e, m := range errs {
		fmt.Println("Aviso:", e, m)
	}
	return 0
}

func fatal(err error) {
	message("SaveTide não conseguiu iniciar / could not start:\n\n" + err.Error())
	log.Fatal(err)
}

func alive(run string) string {
	b, err := os.ReadFile(run)
	var r struct{ URL string }
	if err != nil || json.Unmarshal(b, &r) != nil || r.URL == "" {
		return ""
	}
	base, _, _ := strings.Cut(r.URL, "/?")
	c := http.Client{Timeout: 800 * time.Millisecond}
	res, err := c.Get(base + "/ping")
	if err != nil {
		return ""
	}
	defer res.Body.Close()
	if res.Header.Get("X-SaveTide") == "" {
		return ""
	}
	return r.URL
}

func (a *app) startLan() {
	c := a.g.Config()
	a.lan.Stop()
	e := ""
	if c.LanOn && c.VaultKind == "gdrive" && c.GoogleRefresh != "" {
		b, _ := json.Marshal(map[string]string{"client_id": c.GoogleID, "client_secret": c.GoogleSecret})
		if err := a.lan.Start("", c.LanCode, c.DeviceName, c.LanPort, b); err != nil {
			e = err.Error()
		}
	} else if c.LanOn && c.VaultKind == "folder" && c.VaultPath != "" {
		if err := os.MkdirAll(c.VaultPath, 0o755); err != nil {
			e = err.Error()
		} else if err := a.lan.Start(c.VaultPath, c.LanCode, c.DeviceName, c.LanPort, nil); err != nil {
			e = err.Error()
		}
	}
	a.mu.Lock()
	a.lanE = e
	a.mu.Unlock()
}

// loop faz a sincronização automática, se a pessoa ligou.
func (a *app) loop() {
	last := int64(-1)
	for n := 0; ; n++ {
		time.Sleep(5 * time.Second)
		c := a.g.Config()
		now := a.lan.Changes.Load()
		if !c.Ready || !(c.AutoPush || c.AutoPull) || (n%6 != 0 && now == last) {
			continue
		}
		last = now
		r, err := a.g.SyncAll(c.AutoPush, c.AutoPull, c.AutoPull)
		if err == nil && r.Sent+r.Received > 0 {
			a.mu.Lock()
			a.auto = r
			a.autoN++
			a.mu.Unlock()
		}
	}
}

type req struct {
	Emu, Key, Rev, Path string
	Pinned              *bool
	Note                *string
	Delete              bool
	Config              json.RawMessage
	URL, User, Pass     string
	ID, Secret          string
	Game                core.SGDBGame
	H, V                string
	Retry               bool
}

func (a *app) routes(host string) http.Handler {
	mux := http.NewServeMux()
	sub, _ := fs.Sub(uiFS, "ui")
	static := http.FileServer(http.FS(sub))
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) { static.ServeHTTP(w, r) })
	mux.HandleFunc("/ping", func(w http.ResponseWriter, r *http.Request) { w.Header().Set("X-SaveTide", Version) })
	api := func(p string, f func(*req) (any, error)) {
		mux.HandleFunc("/api/"+p, func(w http.ResponseWriter, r *http.Request) {
			if r.Method != "POST" || subtle.ConstantTimeCompare([]byte(r.Header.Get("X-Token")), []byte(a.token)) != 1 {
				http.Error(w, "negado", 403)
				return
			}
			var q req
			if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, 1<<20)).Decode(&q); err != nil {
				http.Error(w, err.Error(), 400)
				return
			}
			v, err := f(&q)
			if err != nil {
				v = map[string]string{"error": err.Error()}
			} else if v == nil {
				v = map[string]bool{"ok": true}
			}
			w.Header().Set("Content-Type", "application/json")
			json.NewEncoder(w).Encode(v)
		})
	}
	api("state", func(q *req) (any, error) { return a.state(), nil })
	api("refresh", func(q *req) (any, error) { a.g.Refresh(); return a.state(), nil })
	api("pulse", func(q *req) (any, error) {
		a.mu.Lock()
		defer a.mu.Unlock()
		by, _ := a.lan.LastBy.Load().(string)
		return map[string]any{"changes": a.lan.Changes.Load(), "by": by, "autoN": a.autoN, "auto": a.auto}, nil
	})
	api("push", func(q *req) (any, error) { return nil, a.g.Push(q.Emu, q.Key) })
	api("pull", func(q *req) (any, error) { return nil, a.g.Pull(q.Emu, q.Key, q.Rev) })
	api("sync", func(q *req) (any, error) { return a.g.SyncAll(true, true, true) })
	api("mark", func(q *req) (any, error) { return nil, a.g.Mark(q.Rev, q.Pinned, q.Note, q.Delete) })
	api("detect", func(q *req) (any, error) { return core.Detect(), nil })
	api("ls", func(q *req) (any, error) { return ls(q.Path) })
	api("resolve", func(q *req) (any, error) {
		p, err := core.CleanFolder(q.Path)
		if err != nil {
			return nil, err
		}
		return map[string]string{"path": core.SavesInside(q.ID, p)}, nil
	})
	api("mkdir", func(q *req) (any, error) {
		if !filepath.IsAbs(q.Path) {
			return nil, errors.New("caminho inválido")
		}
		return nil, os.MkdirAll(q.Path, 0o755)
	})
	api("testdav", func(q *req) (any, error) {
		if q.Pass == "" {
			q.Pass = a.g.Config().DavPass
		}
		_, err := (&core.DavStore{URL: q.URL, User: q.User, Pass: q.Pass}).List("devices")
		return nil, err
	})
	// Login do Google: pede um código, a pessoa autoriza no navegador ou celular, e o programa confere.
	var pend struct {
		core.DeviceCode
		id, secret string
	}
	api("gstart", func(q *req) (any, error) {
		id, sec := strings.TrimSpace(q.ID), strings.TrimSpace(q.Secret)
		if c := a.g.Config(); id == "" {
			id, sec = c.GoogleID, c.GoogleSecret
			if a.appID != "" {
				id, sec = a.appID, a.appSecret
			}
		}
		if !strings.HasSuffix(id, ".apps.googleusercontent.com") || sec == "" {
			return nil, errors.New("confira o ID (termina em .apps.googleusercontent.com) e a chave secreta")
		}
		d, err := core.GoogleStart(id)
		if err != nil {
			return nil, err
		}
		a.mu.Lock()
		pend.DeviceCode, pend.id, pend.secret = d, id, sec
		a.mu.Unlock()
		return map[string]any{"code": d.Code, "url": d.URL, "interval": d.Interval, "expires": d.Expires}, nil
	})
	api("gpoll", func(q *req) (any, error) {
		a.mu.Lock()
		p := pend
		a.mu.Unlock()
		if p.Device == "" {
			return nil, errors.New("peça um código primeiro")
		}
		tk, slow, err := core.GooglePoll(p.id, p.secret, p.Device)
		if err != nil || tk == "" {
			return map[string]bool{"done": false, "slow": slow}, err
		}
		if a.g.Config().GoogleID != p.id {
			os.Remove(filepath.Join(a.g.Dir, "gdrive.json"))
		}
		err = a.g.SetConfig(func(c *core.Config) error {
			c.VaultKind, c.GoogleID, c.GoogleSecret, c.GoogleRefresh = "gdrive", p.id, p.secret, tk
			return nil
		})
		a.mu.Lock()
		pend.Device = ""
		a.mu.Unlock()
		a.startLan()
		return map[string]bool{"done": true}, err
	})
	api("gopen", func(q *req) (any, error) {
		a.mu.Lock()
		u := pend.URL
		a.mu.Unlock()
		if !strings.HasPrefix(u, "https://www.google.com/") {
			return nil, errors.New("abra google.com/device no navegador")
		}
		openURL(u)
		return nil, nil
	})
	api("update", func(q *req) (any, error) {
		u, err := core.LatestUpdate()
		if err != nil {
			return nil, err
		}
		return map[string]any{"version": u.Version, "newer": core.Newer(u.Version, Version), "notes": u.Notes}, nil
	})
	api("upgrade", func(q *req) (any, error) { return nil, a.upgrade() })
	api("upstat", func(q *req) (any, error) { return map[string]int32{"pct": a.upPct.Load()}, nil })
	api("rmdevice", func(q *req) (any, error) { return nil, a.g.RemoveDevice(q.ID) })
	api("sgkey", func(q *req) (any, error) { return nil, a.g.SetSGDB(q.Key) })
	api("sgauto", func(q *req) (any, error) {
		n, err := a.g.AutoCovers(q.Retry)
		return map[string]int{"found": n}, err
	})
	api("sgsearch", func(q *req) (any, error) { return a.g.SearchCovers(q.Key) })
	api("sgimages", func(q *req) (any, error) { return a.g.CoverChoices(q.Game.ID) })
	api("sgpick", func(q *req) (any, error) { return nil, a.g.PickCover(q.Emu, q.Key, q.Game, q.H, q.V) })
	api("sgdrop", func(q *req) (any, error) { return nil, a.g.DropCover(q.Emu, q.Key) })
	api("link", func(q *req) (any, error) {
		u := map[string]string{
			"sgdb":    "https://www.steamgriddb.com/profile/preferences/api",
			"projeto": "https://console.cloud.google.com/projectcreate",
			"api":     "https://console.cloud.google.com/apis/library/drive.googleapis.com",
			"login":   "https://console.cloud.google.com/auth/overview",
			"publico": "https://console.cloud.google.com/auth/audience",
			"cliente": "https://console.cloud.google.com/auth/clients",
		}[q.Key]
		if u == "" {
			return nil, errors.New("link desconhecido")
		}
		openURL(u)
		return nil, nil
	})
	api("newcode", func(q *req) (any, error) {
		err := a.g.SetConfig(func(c *core.Config) error { c.LanCode = core.NewCode(); return nil })
		a.startLan()
		return nil, err
	})
	api("config", func(q *req) (any, error) {
		old := a.g.Config()
		err := a.g.SetConfig(func(c *core.Config) error {
			id, code, pass, gi, gs, gr := c.DeviceID, c.LanCode, c.DavPass, c.GoogleID, c.GoogleSecret, c.GoogleRefresh
			c.Emulators = nil // a lista recebida substitui a antiga por inteiro
			if err := json.Unmarshal(q.Config, c); err != nil {
				return err
			}
			if c.Emulators == nil {
				c.Emulators = old.Emulators
			}
			c.DeviceID, c.LanCode = id, code
			c.GoogleID, c.GoogleSecret, c.GoogleRefresh = gi, gs, gr // só o login muda estes
			if c.DavPass == "" {
				c.DavPass = pass
			}
			if c.LanPort < 1024 || c.LanPort > 65535 {
				return errors.New("a porta precisa ficar entre 1024 e 65535")
			}
			c.Volume = max(0, min(c.Volume, 100))
			if c.Keep < 0 {
				c.Keep = 0
			}
			if strings.TrimSpace(c.DeviceName) == "" {
				return errors.New("dê um nome a este dispositivo")
			}
			return nil
		})
		n := a.g.Config()
		if err == nil && (old.VaultKind != n.VaultKind || old.VaultPath != n.VaultPath || old.LanOn != n.LanOn || old.LanPort != n.LanPort || old.DeviceName != n.DeviceName) {
			a.startLan()
		}
		if err == nil && n.Ready && (old.DeviceName != n.DeviceName || !slices.Equal(old.Emulators, n.Emulators)) {
			go a.g.Refresh() // conta a novidade ao cofre sem fazer a pessoa esperar
		}
		if err == nil && old.Background != n.Background {
			autostart(n.Background)
		}
		return nil, err
	})
	api("open", func(q *req) (any, error) {
		c := a.g.Config()
		p := c.VaultPath
		for _, e := range c.Emulators {
			if e.ID == q.Emu {
				p = e.Path
			}
		}
		return nil, openFolder(p)
	})
	api("quit", func(q *req) (any, error) {
		go func() {
			time.Sleep(300 * time.Millisecond)
			a.lan.Stop()
			os.Remove(filepath.Join(a.g.Dir, "runtime.json"))
			os.Exit(0)
		}()
		return nil, nil
	})
	// Imagens: /cover = capa guardada no cofre; /sgimg = miniatura para escolher (só do SteamGridDB).
	img := func(p string, f func(string) ([]byte, error)) {
		mux.HandleFunc(p, func(w http.ResponseWriter, r *http.Request) {
			q := r.URL.Query()
			if subtle.ConstantTimeCompare([]byte(q.Get("t")), []byte(a.token)) != 1 {
				http.Error(w, "negado", 403)
				return
			}
			b, err := f(q.Get("p"))
			if err != nil {
				http.Error(w, "sem imagem", 404)
				return
			}
			w.Header().Set("Content-Type", map[string]string{".jpg": "image/jpeg", ".png": "image/png", ".webp": "image/webp", ".gif": "image/gif"}[core.ImageExt(b)])
			w.Header().Set("X-Content-Type-Options", "nosniff")
			w.Header().Set("Cache-Control", "max-age=86400")
			w.Write(b)
		})
	}
	img("/cover", a.g.CoverImage)
	img("/sgimg", core.SGDBDownload)
	mux.HandleFunc("/icon", func(w http.ResponseWriter, r *http.Request) {
		q := r.URL.Query()
		if q.Get("t") != a.token {
			http.Error(w, "negado", 403)
			return
		}
		b, err := a.g.Icon(q.Get("emu"), q.Get("key"))
		if err != nil {
			http.Error(w, "sem imagem", 404)
			return
		}
		w.Header().Set("Content-Type", "image/png")
		w.Header().Set("X-Content-Type-Options", "nosniff")
		w.Header().Set("Cache-Control", "max-age=600")
		w.Write(b)
	})
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Host != host { // impede que um site malicioso use o programa pelo navegador
			http.Error(w, "negado", 403)
			return
		}
		w.Header().Set("Content-Security-Policy", "default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:")
		w.Header().Set("Referrer-Policy", "no-referrer")
		mux.ServeHTTP(w, r)
	})
}

func (a *app) state() any {
	c := a.g.Config()
	hasPass, hasG, gid := c.DavPass != "", c.GoogleRefresh != "", c.GoogleID
	code := c.LanCode
	c.DavPass, c.LanCode, c.GoogleSecret, c.GoogleRefresh, c.GoogleID = "", "", "", "", ""
	out := map[string]any{"version": Version, "updated": a.updated, "config": c, "hasDavPass": hasPass, "google": hasG, "googleApp": a.appID != "", "googleId": gid, "platform": runtime.GOOS}
	a.mu.Lock()
	out["lan"] = map[string]any{"on": c.LanOn && (c.VaultKind == "folder" && c.VaultPath != "" || c.VaultKind == "gdrive" && hasG) && a.lanE == "", "ips": core.LanIPs(), "port": c.LanPort, "code": code, "error": a.lanE}
	a.mu.Unlock()
	names := map[string]string{}
	for _, p := range core.Presets() {
		names[p.ID] = p.Name
	}
	if c.Ready {
		it, errs, warn, devs, err := a.g.Items()
		if err != nil {
			out["error"] = err.Error()
		} else {
			type d struct {
				ID       string `json:"id"`
				Name     string `json:"name"`
				Platform string `json:"platform"`
				Updated  int64  `json:"updated"`
				Me       bool   `json:"me"`
				Sent     int    `json:"sent"`
			}
			ds := []d{}
			for _, j := range devs {
				own := 0
				for _, r := range j.Revs {
					if r.By == "" {
						own++
					}
				}
				ds = append(ds, d{j.ID, j.Name, j.Platform, j.Updated, j.ID == c.DeviceID, own})
				for _, e := range slices.Concat(j.Emulators, j.More) {
					if names[e.ID] == "" {
						names[e.ID] = e.Name
					}
				}
			}
			old, why := a.g.Stale()
			out["stale"] = old
			if old && why != nil {
				out["offline"] = why.Error()
			}
			out["sgdb"] = a.g.HasSGDB()
			out["items"], out["emuErrors"], out["warnings"], out["devices"] = it, errs, warn, ds
		}
	}
	for _, e := range c.Emulators {
		names[e.ID] = e.Name
	}
	out["emuNames"] = names
	return out
}

// ls alimenta o seletor de pastas da interface.
func ls(p string) (any, error) {
	type ent struct {
		Name string `json:"name"`
		Path string `json:"path"`
	}
	res := struct {
		Path   string `json:"path"`
		Parent string `json:"parent"`
		Dirs   []ent  `json:"dirs"`
		Files  int    `json:"files"`
	}{Dirs: []ent{}}
	if p == "" {
		h, _ := os.UserHomeDir()
		for _, s := range []string{h, filepath.Join(h, "Meu Drive"), filepath.Join(h, "My Drive"), filepath.Join(h, "OneDrive"), filepath.Join(h, "Dropbox"), filepath.Join(h, "Documents")} {
			if st, err := os.Stat(s); err == nil && st.IsDir() {
				res.Dirs = append(res.Dirs, ent{filepath.Base(s), s})
			}
		}
		if runtime.GOOS == "windows" {
			for c := 'A'; c <= 'Z'; c++ {
				d := string(c) + `:\`
				if _, err := os.Stat(d); err == nil {
					res.Dirs = append(res.Dirs, ent{d, d})
				}
			}
		} else {
			res.Dirs = append(res.Dirs, ent{"/", "/"})
		}
		return res, nil
	}
	p, err := core.CleanFolder(p)
	if err != nil {
		return nil, err
	}
	es, err := os.ReadDir(p)
	if err != nil {
		return nil, errors.New("não consegui abrir esta pasta")
	}
	for _, e := range es {
		// só as pastas do próprio Windows ("$Recycle.Bin" etc.) ficam de fora; ".programas" e outras com ponto aparecem
		if e.IsDir() && !strings.HasPrefix(e.Name(), "$") && e.Name() != "System Volume Information" {
			res.Dirs = append(res.Dirs, ent{e.Name(), filepath.Join(p, e.Name())})
		} else if !e.IsDir() {
			res.Files++
		}
	}
	sort.Slice(res.Dirs, func(i, j int) bool { return strings.ToLower(res.Dirs[i].Name) < strings.ToLower(res.Dirs[j].Name) })
	res.Path = p
	if d := filepath.Dir(p); d != p {
		res.Parent = d
	}
	return res, nil
}

func openFolder(p string) error {
	if st, err := os.Stat(p); err != nil || !st.IsDir() {
		return errors.New("pasta não encontrada")
	}
	if runtime.GOOS == "windows" {
		return exec.Command("explorer.exe", p).Start()
	}
	return exec.Command("xdg-open", p).Start()
}
