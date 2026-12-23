package core

import (
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"path"
	"path/filepath"
	"regexp"
	"strings"
	"time"
)

/*
Capas do SteamGridDB.

De onde vem o nome usado na busca:
  - PPSSPP: do PARAM.SFO que o jogo grava junto do save (nome oficial);
  - emuladores com um arquivo por jogo: do nome do arquivo, sem (USA), [!], _1 etc.;
  - cartões de memória com vários jogos (Mcd001.ps2) e pastas únicas: não há como saber, fica sem capa.

A capa escolhida vai para o cofre (covers/...) e vale em todos os dispositivos. Quem tem a capa mais
recente ganha, pelo mesmo contador usado nas versões. As regras de nome são iguais às de covers.cpp.
*/

var SGDBApi = "https://www.steamgriddb.com/api/v2" // trocado só nos testes

type Cover struct {
	H    string `json:"h,omitempty"` // deitada
	V    string `json:"v,omitempty"` // em pé
	Game int64  `json:"game,omitempty"`
	Name string `json:"name,omitempty"`
	None bool   `json:"none,omitempty"` // já procurei e não achei; não insiste sozinho
	Off  bool   `json:"off,omitempty"`  // a pessoa preferiu a imagem do save
	At   int64  `json:"at"`
}

type SGDBKey struct {
	Key string `json:"key"`
	At  int64  `json:"at"`
}

type SGDBGame struct {
	ID   int64  `json:"id"`
	Name string `json:"name"`
}

type SGDBImage struct {
	ID       int64  `json:"id"`
	Thumb    string `json:"thumb"`
	URL      string `json:"url,omitempty"`
	Width    int    `json:"width"`
	Height   int    `json:"height"`
	Animated bool   `json:"animated,omitempty"`
}

// ---------- nomes ----------

var (
	tags     = regexp.MustCompile(`\([^)]*\)|\[[^\]]*\]|\{[^}]*\}`)
	slot     = regexp.MustCompile(`_[0-9]$`)
	noGame   = regexp.MustCompile(`(?i)^(mcd[0-9]|shared_card|memcard|tudo$|[a-z]{4}[-_ ]?[0-9]{5}|[a-z]{4}_[0-9]{3}\.[0-9]{2})`)
	numerals = map[string]string{"ii": "2", "iii": "3", "iv": "4", "v": "5", "vi": "6", "vii": "7", "viii": "8", "ix": "9", "x": "10", "xi": "11", "xii": "12", "xiii": "13"}
)

// CoverQuery limpa o título para a busca. "" = não dá para saber que jogo é.
func CoverQuery(title string) string {
	t := path.Base(title)
	if noGame.MatchString(t) {
		return ""
	}
	t = slot.ReplaceAllString(strings.TrimSpace(t), "")
	t = tags.ReplaceAllString(t, " ")
	for _, s := range []string{"™", "®", "©"} {
		t = strings.ReplaceAll(t, s, "")
	}
	t = strings.ReplaceAll(t, "×", " x ") // HUNTER×HUNTER
	t = strings.Join(strings.Fields(strings.ReplaceAll(t, "_", " ")), " ")
	if a, b, ok := strings.Cut(t, ", The"); ok {
		t = "The " + a + b
	}
	if len(t) < 2 {
		return ""
	}
	return t
}

// words separa o nome em palavras comparáveis: sem acento, pontuação ou maiúsculas, e com II = 2.
func words(s string) []string {
	var b strings.Builder
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch {
		case c >= 'A' && c <= 'Z':
			b.WriteByte(c + 32)
		case c >= 'a' && c <= 'z' || c >= '0' && c <= '9':
			b.WriteByte(c)
		case c == '\'':
		case c == 0xC3 && i+1 < len(s): // letras acentuadas do português, espanhol etc.
			i++
			d := s[i] | 0x20
			const m = "aaaaaa?ceeeeiiii?nooooo?ouuuu???"
			if d >= 0xA0 && d <= 0xBF && m[d-0xA0] != '?' {
				b.WriteByte(m[d-0xA0])
			}
		case c >= 0x80:
			b.WriteByte(c)
		default:
			b.WriteByte(' ')
		}
	}
	w := strings.Fields(b.String())
	for i := range w {
		if n := numerals[w[i]]; n != "" {
			w[i] = n
		}
	}
	return w
}

// BestGame escolhe o resultado certo ou nenhum: capa errada é pior que sem capa.
// Os números precisam bater, para "God of War" nunca virar "God of War II".
func BestGame(q string, gs []SGDBGame) (SGDBGame, bool) {
	want := words(q)
	best, score := SGDBGame{}, 0.0
	for _, g := range gs {
		have := words(g.Name)
		if strings.Join(have, " ") == strings.Join(want, " ") {
			return g, true
		}
		count := func(a, b []string) (hit int, ok bool) {
			in := map[string]bool{}
			for _, x := range b {
				in[x] = true
			}
			ok = true
			for _, x := range a {
				if in[x] {
					hit++
				} else if x[0] >= '0' && x[0] <= '9' {
					ok = false
				}
			}
			return
		}
		h, ok1 := count(want, have)
		_, ok2 := count(have, want)
		if s := 2 * float64(h) / float64(len(want)+len(have)+1); ok1 && ok2 && s > score {
			best, score = g, s
		}
	}
	return best, score >= 0.6
}

// ---------- API ----------

var sgClient = &http.Client{Timeout: 20 * time.Second, Transport: netTransport}

func sgdb(key, p string, out any) error {
	rq, err := http.NewRequest("GET", SGDBApi+p, nil)
	if err != nil {
		return err
	}
	rq.Header.Set("Authorization", "Bearer "+key)
	rq.Header.Set("User-Agent", "SaveTide")
	var r *http.Response
	for try := 0; ; try++ {
		if r, err = sgClient.Do(rq); err != nil {
			return fmt.Errorf("o SteamGridDB não respondeu: %w", err)
		}
		if r.StatusCode != 429 && r.StatusCode < 500 || try == 2 {
			break
		}
		r.Body.Close() // site ocupado: espera um pouco
		time.Sleep(time.Second << try)
	}
	defer r.Body.Close()
	if r.StatusCode == 401 || r.StatusCode == 403 {
		return errors.New("o SteamGridDB não aceitou a chave")
	}
	if r.StatusCode == 404 {
		return nil // sem resultado
	}
	if r.StatusCode != 200 {
		return fmt.Errorf("o SteamGridDB recusou (código %d)", r.StatusCode)
	}
	var w struct {
		Data json.RawMessage `json:"data"`
	}
	if err = json.NewDecoder(io.LimitReader(r.Body, 8<<20)).Decode(&w); err == nil && len(w.Data) > 0 {
		err = json.Unmarshal(w.Data, out)
	}
	if err != nil {
		return errors.New("resposta inesperada do SteamGridDB")
	}
	return nil
}

func SGDBSearch(key, q string) (g []SGDBGame, err error) {
	err = sgdb(key, "/search/autocomplete/"+url.PathEscape(strings.ReplaceAll(q, "/", " ")), &g)
	return
}

// orient diz o formato pela proporção: 'v' em pé, 'h' deitada, 's' quase quadrada.
func orient(w, h int) byte {
	switch {
	case h*100 > w*115:
		return 'v'
	case w*100 > h*115:
		return 'h'
	}
	return 's'
}

// SGDBGrids lista as capas estáticas de um formato, de qualquer tamanho (a capa automática usa a primeira).
func SGDBGrids(key string, game int64, tall bool) ([]SGDBImage, error) {
	return sgdbList(key, game, tall, false)
}

// sgdbList junta, nesta ordem: capas no formato pedido (qualquer tamanho), as animadas, os banners largos
// (só para a deitada) e por fim as quadradas, que servem nos dois formatos. Animada usa o arquivo inteiro,
// porque a miniatura delas pode vir parada.
func sgdbList(key string, game int64, tall, anim bool) ([]SGDBImage, error) {
	var lists [3][]SGDBImage
	paths := []string{fmt.Sprintf("/grids/game/%d?types=static&nsfw=false&humor=false", game), "", ""}
	if anim {
		paths[1] = fmt.Sprintf("/grids/game/%d?types=animated&nsfw=false&humor=false", game)
	}
	if !tall {
		paths[2] = fmt.Sprintf("/heroes/game/%d?types=static&nsfw=false&humor=false", game)
	}
	err := each(3, 3, func(i int) error {
		if paths[i] == "" {
			return nil
		}
		return sgdb(key, paths[i], &lists[i])
	})
	if err != nil && len(lists[0]) == 0 {
		return nil, err
	}
	want := byte('h')
	if tall {
		want = 'v'
	}
	var out, sq []SGDBImage
	add := func(x SGDBImage, heroes bool) {
		if x.Animated && x.URL != "" {
			x.Thumb = x.URL
		}
		if !sgdbHost(x.Thumb) {
			return
		}
		switch o := orient(x.Width, x.Height); {
		case o == want:
			out = append(out, x)
		case o == 's' && !heroes:
			sq = append(sq, x)
		}
	}
	for i, l := range lists {
		for _, x := range l {
			x.Animated = i == 1
			add(x, i == 2)
		}
	}
	return append(out, sq...), nil
}

func sgdbHost(u string) bool {
	p, err := url.Parse(u)
	if err != nil {
		return false
	}
	b, _ := url.Parse(SGDBApi)
	return p.Scheme == "https" && (strings.HasSuffix(p.Host, ".steamgriddb.com") || p.Host == "s3.amazonaws.com" && strings.HasPrefix(p.Path, "/steamgriddb/")) || p.Scheme == b.Scheme && p.Host == b.Host
}

// ImageExt reconhece o formato pelos primeiros bytes; "" = não é imagem.
func ImageExt(b []byte) string {
	s := string(b[:min(len(b), 12)])
	switch {
	case strings.HasPrefix(s, "\xff\xd8\xff"):
		return ".jpg"
	case strings.HasPrefix(s, "\x89PNG"):
		return ".png"
	case len(s) == 12 && s[:4] == "RIFF" && s[8:] == "WEBP":
		return ".webp"
	case strings.HasPrefix(s, "GIF8"):
		return ".gif"
	}
	return ""
}

// SGDBDownload só aceita endereços do próprio SteamGridDB e só devolve imagem de verdade.
func SGDBDownload(u string) ([]byte, error) {
	if !sgdbHost(u) {
		return nil, errors.New("endereço de imagem recusado")
	}
	c := http.Client{Timeout: 30 * time.Second, Transport: netTransport, CheckRedirect: func(r *http.Request, v []*http.Request) error {
		if len(v) > 3 || !sgdbHost(r.URL.String()) {
			return errors.New("redirecionamento recusado")
		}
		return nil
	}}
	rq, err := http.NewRequest("GET", u, nil)
	if err != nil {
		return nil, err
	}
	rq.Header.Set("User-Agent", "SaveTide")
	r, err := c.Do(rq)
	if err != nil {
		return nil, err
	}
	defer r.Body.Close()
	b, err := io.ReadAll(io.LimitReader(r.Body, 16<<20+1)) // capas animadas passam de 4 MB
	if err != nil || r.StatusCode != 200 || len(b) > 16<<20 || ImageExt(b) == "" {
		return nil, errors.New("não consegui baixar a imagem")
	}
	return b, nil
}

// ---------- no cofre ----------

func (g *Engine) sgKey() (string, error) {
	g.mu.Lock()
	defer g.mu.Unlock()
	if g.vault == nil || g.vault.SGDB.Key == "" {
		return "", errors.New("conecte o SteamGridDB em Ajustes, Capas")
	}
	return g.vault.SGDB.Key, nil
}

// SetSGDB testa e guarda a chave no cofre, para os outros dispositivos não precisarem digitar. "" desconecta.
func (g *Engine) SetSGDB(key string) error {
	if key = strings.TrimSpace(key); key != "" {
		if r, err := SGDBSearch(key, "Zelda"); err != nil {
			return err
		} else if len(r) == 0 {
			return errors.New("a chave respondeu, mas a busca voltou vazia; tente de novo")
		}
	}
	if err := g.begin(); err != nil {
		return err
	}
	defer g.mu.Unlock()
	defer g.remember()
	old := g.vault.Me.SGDB
	g.vault.Me.SGDB = &SGDBKey{key, g.vault.Seq + 1}
	if err := g.vault.save(); err != nil {
		g.vault.Me.SGDB = old
		return err
	}
	g.vault.merge()
	return nil
}

type found struct {
	k    string
	c    Cover
	h, v []byte
}

// AutoCovers procura capas para os jogos que ainda não têm. Roda sem travar a tela.
func (g *Engine) AutoCovers(retry bool) (int, error) {
	if !g.covering.TryLock() {
		return 0, nil
	}
	defer g.covering.Unlock()
	key, err := g.sgKey()
	if err != nil {
		return 0, err
	}
	items, _, _, _, err := g.Items()
	if err != nil {
		return 0, err
	}
	names := map[string]string{} // save states do PPSSPP só têm o código; o nome vem do save normal
	for _, i := range items {
		if CoverQuery(i.Title) != "" {
			names[i.Key] = i.Title
		}
	}
	var todo []Item
	for _, i := range items {
		if i.Cover == nil || retry && i.Cover.None {
			todo = append(todo, i)
		}
	}
	fs, ok := make([]found, len(todo)), make([]bool, len(todo))
	err = each(len(todo), 4, func(n int) error {
		i := todo[n]
		q := CoverQuery(i.Title)
		if q == "" {
			q = CoverQuery(names[i.Key])
		}
		f := found{k: i.Emu + "/" + i.Key, c: Cover{None: true}}
		if q != "" {
			gs, e := SGDBSearch(key, q)
			if e != nil {
				return e
			}
			if b, ok := BestGame(q, gs); ok {
				if f, e = fetchCover(key, f.k, b, "", ""); e != nil {
					return e
				}
			}
		}
		fs[n], ok[n] = f, true
		return nil
	})
	var out []found
	for n, f := range fs {
		if ok[n] {
			out = append(out, f)
		}
	}
	n, e := g.storeCovers(out)
	if err == nil {
		err = e
	}
	return n, err
}

// fetchCover baixa as duas versões. Com h ou v vazios, usa a mais bem votada do SteamGridDB.
func fetchCover(key, k string, game SGDBGame, h, v string) (found, error) {
	f := found{k: k, c: Cover{Game: game.ID, Name: game.Name}}
	err := each(2, 2, func(i int) error {
		u, dst := h, &f.h
		if i == 1 {
			u, dst = v, &f.v
		}
		if u == "" {
			im, err := SGDBGrids(key, game.ID, i == 1)
			if err != nil || len(im) == 0 {
				return err
			}
			u = im[0].Thumb
		}
		b, err := SGDBDownload(u)
		*dst = b
		return err
	})
	if err != nil {
		return f, err
	}
	f.c.None = f.h == nil && f.v == nil
	return f, nil
}

func (g *Engine) storeCovers(fs []found) (int, error) {
	if len(fs) == 0 {
		return 0, nil
	}
	type up struct {
		p string
		b []byte
	}
	var ups []up
	for i := range fs { // os nomes são inéditos, então dá para enviar tudo junto antes de travar
		f := &fs[i]
		emu, key, _ := strings.Cut(f.k, "/")
		dir := "covers/" + clean(emu) + "/" + clean(key)
		if f.h != nil {
			f.c.H = dir + "/h-" + NewID(5) + ImageExt(f.h)
			ups = append(ups, up{f.c.H, f.h})
		}
		if f.v != nil {
			f.c.V = dir + "/v-" + NewID(5) + ImageExt(f.v)
			ups = append(ups, up{f.c.V, f.v})
		}
	}
	g.mu.Lock()
	st, err := g.opened()
	g.mu.Unlock()
	if err != nil {
		return 0, err
	}
	if err = each(len(ups), 6, func(i int) error {
		WriteAtomic(filepath.Join(g.Dir, "capas", pathTag(ups[i].p)), ups[i].b) // já fica pronta para a tela
		return putNew(st, ups[i].p, ups[i].b)
	}); err != nil {
		return 0, err
	}
	if err := g.begin(); err != nil {
		return 0, err
	}
	defer g.mu.Unlock()
	defer g.remember()
	if g.store != st {
		return 0, errors.New("o cofre mudou no meio da busca; tente de novo")
	}
	v, n := g.vault, 0
	if v.Me.Covers == nil {
		v.Me.Covers = map[string]Cover{}
	}
	for _, f := range fs {
		v.Seq++
		f.c.At = v.Seq
		v.Me.Covers[f.k] = f.c
		if !f.c.None && !f.c.Off {
			n++
		}
	}
	if err := v.save(); err != nil {
		return 0, err
	}
	v.merge()
	return n, nil
}

// PickCover grava a capa escolhida à mão na tela do PC.
func (g *Engine) PickCover(emu, key string, game SGDBGame, h, v string) error {
	k, err := g.sgKey()
	if err != nil {
		return err
	}
	f, err := fetchCover(k, emu+"/"+key, game, h, v)
	if err != nil {
		return err
	}
	if f.c.None {
		return errors.New("este jogo não tem capa no SteamGridDB")
	}
	_, err = g.storeCovers([]found{f})
	return err
}

// DropCover volta para a imagem do próprio save.
func (g *Engine) DropCover(emu, key string) error {
	_, err := g.storeCovers([]found{{k: emu + "/" + key, c: Cover{Off: true}}})
	return err
}

// CoverImage devolve uma capa que esteja em uso no cofre.
func (g *Engine) CoverImage(p string) ([]byte, error) {
	g.mu.Lock()
	ok := false
	var st Store
	if g.vault != nil {
		st = g.vault.St
		for _, c := range g.vault.Covers {
			ok = ok || p != "" && (c.H == p || c.V == p)
		}
	}
	g.mu.Unlock()
	if !ok {
		return nil, ErrNotFound
	}
	return g.image(st, p)
}

func (g *Engine) HasSGDB() bool { k, _ := g.sgKey(); return k != "" }

func (g *Engine) SearchCovers(q string) ([]SGDBGame, error) {
	k, err := g.sgKey()
	if err != nil {
		return nil, err
	}
	r, err := SGDBSearch(k, strings.TrimSpace(q))
	if r == nil {
		r = []SGDBGame{}
	}
	return r, err
}

// CoverChoices lista até 60 opções de cada formato, com as animadas e outros tamanhos.
func (g *Engine) CoverChoices(id int64) (map[string][]SGDBImage, error) {
	k, err := g.sgKey()
	if err != nil {
		return nil, err
	}
	var out [2][]SGDBImage
	err = each(2, 2, func(i int) error {
		im, err := sgdbList(k, id, i == 1, true)
		out[i] = append([]SGDBImage{}, im[:min(len(im), 60)]...)
		return err
	})
	return map[string][]SGDBImage{"h": out[0], "v": out[1]}, err
}
