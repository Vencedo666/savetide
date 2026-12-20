package core

import (
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"path"
	"slices"
	"sort"
	"strings"
	"time"
)

/*
Formato do cofre (igual no PC, no Switch e no futuro app Android):

	savetide.json              identificação do cofre
	devices/<dispositivo>.json    diário de cada dispositivo; SÓ o dono escreve nele, então nunca há colisão
	saves/<emulador>/<jogo>/   todas as versões daquele jogo, em zip, mais icon.png

Juntando todos os diários se obtém o histórico completo. A ordem das versões usa um
contador (Seq) e não o relógio: um dispositivo com a hora errada não bagunça nada.
*/

const Format = 1

type Rev struct {
	ID           string `json:"id"`
	Seq          int64  `json:"seq"`
	Emu          string `json:"emu"`
	Game         string `json:"game"`
	Title        string `json:"title"`
	Hash         string `json:"hash"`
	Size         int64  `json:"size"`
	Files        int    `json:"files"`
	SavedAt      int64  `json:"savedAt"`   // quando o jogo gravou
	CreatedAt    int64  `json:"createdAt"` // quando foi transferido
	Blob         string `json:"blob"`
	Icon         string `json:"icon,omitempty"`
	RestoredFrom string `json:"restoredFrom,omitempty"`
	Auto         bool   `json:"auto,omitempty"` // cópia automática feita antes de substituir

	By string `json:"by,omitempty"` // veio de um dispositivo removido do cofre

	// Preenchidos ao juntar os diários; não vão para o arquivo.
	Device   string `json:"-"`
	DeviceID string `json:"-"`
	Mark     Mark   `json:"-"`
}

type Mark struct {
	Deleted bool   `json:"deleted,omitempty"`
	Pinned  bool   `json:"pinned,omitempty"`
	Note    string `json:"note,omitempty"`
	At      int64  `json:"at"`
}

type EmuInfo struct {
	ID   string `json:"id"`
	Name string `json:"name"`
	Kind string `json:"kind"`
}

type Journal struct {
	Format    int              `json:"format"`
	ID        string           `json:"id"`
	Name      string           `json:"name"`
	Platform  string           `json:"platform"`
	Updated   int64            `json:"updated"`
	Emulators []EmuInfo        `json:"emulators"`
	Revs      []Rev            `json:"revs"`
	Marks     map[string]Mark  `json:"marks"`
	Covers    map[string]Cover `json:"covers,omitempty"`
	SGDB      *SGDBKey         `json:"sgdb,omitempty"`
	More      []EmuInfo        `json:"more,omitempty"` // emuladores que só um dispositivo removido usava
}

// Vault é a visão do cofre depois de juntar os diários.
type Vault struct {
	St       Store
	ID       string
	Me       Journal
	Devices  []Journal
	Items    map[string][]*Rev // "emu/jogo" -> versões vivas, mais nova primeiro
	Known    map[string]bool   // "emu/jogo#hash" já visto, inclusive apagados
	Emus     map[string]EmuInfo
	Seq      int64
	Covers   map[string]Cover // "emu/jogo" -> capa valendo
	SGDB     SGDBKey
	Warnings []string
	dirty    bool // nome ou emuladores deste dispositivo mudaram

	hold    bool     // junta várias mudanças numa gravação só do diário
	pending bool     // há mudança esperando a gravação
	trash   []string // zips a apagar depois que o diário estiver salvo
}

func NewID(n int) string {
	b := make([]byte, n)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	return hex.EncodeToString(b)
}

func Open(st Store, me Journal) (*Vault, error) {
	v := &Vault{St: st}
	var head struct {
		Format int    `json:"format"`
		ID     string `json:"id"`
	}
	b, err := st.Get("savetide.json")
	if errors.Is(err, ErrNotFound) {
		head.Format, head.ID = Format, NewID(8)
		b, _ = json.Marshal(head)
		if err = st.Put("savetide.json", b); err != nil {
			return nil, err
		}
	} else if err != nil {
		return nil, err
	} else if json.Unmarshal(b, &head) != nil || head.ID == "" {
		return nil, errors.New("savetide.json do cofre está ilegível")
	}
	if head.Format > Format {
		return nil, errors.New("este cofre foi criado por uma versão mais nova do SaveTide; atualize o programa")
	}
	v.ID = head.ID
	names, err := st.List("devices")
	if err != nil {
		return nil, err
	}
	me.Format = Format
	v.dirty = true
	names = slices.DeleteFunc(names, func(n string) bool { return !strings.HasSuffix(n, ".json") || strings.HasPrefix(n, ".") })
	got, errs := make([]Journal, len(names)), make([]error, len(names))
	each(len(names), 8, func(i int) error { // todos os diários ao mesmo tempo
		b, err := st.Get("devices/" + names[i])
		if err == nil {
			err = json.Unmarshal(b, &got[i])
		}
		errs[i] = err
		return nil
	})
	for i, n := range names {
		mine, j, err := n == me.ID+".json", got[i], errs[i]
		if err != nil || j.ID+".json" != n { // ex.: cópia de conflito criada pela nuvem
			if mine {
				return nil, fmt.Errorf("não consegui ler o diário deste dispositivo no cofre: %v", err)
			}
			v.Warnings = append(v.Warnings, n)
			continue
		}
		if mine {
			v.dirty = j.Name != me.Name || !slices.Equal(j.Emulators, me.Emulators)
			j.Name, j.Platform, j.Emulators = me.Name, me.Platform, me.Emulators
			me = j
			continue
		}
		v.Devices = append(v.Devices, j)
	}
	v.Me = me
	v.merge()
	return v, nil
}

func (v *Vault) merge() {
	v.Items, v.Known, v.Emus = map[string][]*Rev{}, map[string]bool{}, map[string]EmuInfo{}
	v.Covers, v.SGDB = map[string]Cover{}, SGDBKey{}
	marks := map[string]Mark{}
	all := append([]Journal{v.Me}, v.Devices...)
	for _, j := range all {
		for k, c := range j.Covers {
			v.Seq = max(v.Seq, c.At)
			if o, ok := v.Covers[k]; !ok || c.At > o.At {
				v.Covers[k] = c
			}
		}
		if j.SGDB != nil && j.SGDB.At > v.SGDB.At {
			v.SGDB = *j.SGDB
			v.Seq = max(v.Seq, j.SGDB.At)
		}
		for _, e := range slices.Concat(j.Emulators, j.More) {
			if _, ok := v.Emus[e.ID]; !ok {
				v.Emus[e.ID] = e
			}
		}
		for id, m := range j.Marks {
			v.Seq = max(v.Seq, m.At)
			if o, ok := marks[id]; !ok || m.At > o.At {
				marks[id] = m
			}
		}
	}
	seen := map[string]bool{}
	for _, j := range all {
		for i := range j.Revs {
			r := j.Revs[i]
			if seen[r.ID] { // remoção de dispositivo interrompida no meio: está nos dois diários
				continue
			}
			seen[r.ID] = true
			r.Device, r.DeviceID, r.Mark = j.Name, j.ID, marks[r.ID]
			if r.By != "" {
				r.Device = r.By
			}
			v.Seq = max(v.Seq, r.Seq)
			k := r.Emu + "/" + r.Game
			v.Known[k+"#"+r.Hash] = true
			if !r.Mark.Deleted {
				v.Items[k] = append(v.Items[k], &r)
			}
		}
	}
	for _, rs := range v.Items {
		sort.Slice(rs, func(i, j int) bool {
			if rs[i].Seq != rs[j].Seq {
				return rs[i].Seq > rs[j].Seq
			}
			return rs[i].ID > rs[j].ID
		})
	}
}

func (v *Vault) save() error {
	if v.hold {
		v.pending = true
		return nil
	}
	v.Me.Updated = time.Now().UnixMilli()
	b, err := json.MarshalIndent(v.Me, "", " ")
	if err != nil {
		return err
	}
	if err = v.St.Put("devices/"+v.Me.ID+".json", b); err != nil {
		return err
	}
	v.pending = false
	t := v.trash
	v.trash = nil
	each(len(t), 6, func(i int) error { v.St.Delete(t[i]); return nil }) // se falhar, sobra só um zip órfão
	return nil
}

// flush grava de uma vez o que se acumulou com hold.
func (v *Vault) flush() error {
	v.hold = false
	if !v.pending {
		return nil
	}
	return v.save()
}

// Remove tira um dispositivo do cofre. As versões, anotações e capas dele passam para o diário deste.
func (v *Vault) Remove(id string) error {
	i := slices.IndexFunc(v.Devices, func(j Journal) bool { return j.ID == id })
	if i < 0 || id == v.Me.ID {
		return errors.New("este dispositivo não está mais no cofre; atualize a lista")
	}
	file := "devices/" + id + ".json"
	d := v.Devices[i]
	for try := 0; ; try++ {
		v.adopt(d)
		if err := v.save(); err != nil {
			return err
		}
		// Ele pode ter enviado algo enquanto isso: confere antes de apagar o diário dele.
		b, err := v.St.Get(file)
		if errors.Is(err, ErrNotFound) {
			break
		}
		var now Journal
		if err != nil || json.Unmarshal(b, &now) != nil {
			return errors.Join(errors.New("não consegui conferir o diário do dispositivo; tente de novo"), err)
		}
		if now.Updated == d.Updated && len(now.Revs) == len(d.Revs) {
			if err = v.St.Delete(file); err != nil {
				return err
			}
			break
		}
		if d = now; try > 3 {
			return errors.New("este dispositivo está sincronizando agora; tente de novo daqui a pouco")
		}
	}
	v.Devices = slices.Delete(v.Devices, i, i+1)
	v.merge()
	return nil
}

func (v *Vault) adopt(d Journal) {
	have := map[string]bool{}
	for _, r := range v.Me.Revs {
		have[r.ID] = true
	}
	for _, r := range d.Revs {
		if !have[r.ID] {
			if r.By == "" {
				r.By = d.Name
			}
			v.Me.Revs = append(v.Me.Revs, r)
		}
	}
	if v.Me.Marks == nil {
		v.Me.Marks = map[string]Mark{}
	}
	for id, m := range d.Marks {
		if o, ok := v.Me.Marks[id]; !ok || m.At > o.At {
			v.Me.Marks[id] = m
		}
	}
	if v.Me.Covers == nil {
		v.Me.Covers = map[string]Cover{}
	}
	for k, c := range d.Covers {
		if o, ok := v.Me.Covers[k]; !ok || c.At > o.At {
			v.Me.Covers[k] = c
		}
	}
	if d.SGDB != nil && (v.Me.SGDB == nil || d.SGDB.At > v.Me.SGDB.At) {
		v.Me.SGDB = d.SGDB
	}
	for _, e := range slices.Concat(d.Emulators, d.More) {
		if !slices.ContainsFunc(v.Me.More, func(o EmuInfo) bool { return o.ID == e.ID }) {
			v.Me.More = append(v.Me.More, e)
		}
	}
}

// Announce registra este dispositivo no cofre quando o nome ou os emuladores mudam.
func (v *Vault) Announce() error {
	if !v.dirty {
		return nil
	}
	v.dirty = false
	return v.save()
}

func clean(s string) string {
	s = strings.Map(func(r rune) rune {
		if r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' || r >= '0' && r <= '9' || strings.ContainsRune(" -_()[]", r) {
			return r
		}
		return '_'
	}, s)
	if len(s) > 80 {
		s = s[:80]
	}
	return strings.TrimSpace(s)
}

// Push guarda uma versão nova. icon pode ser nil.
func (v *Vault) Push(e Emulator, l *Local, icon []byte, auto bool) (*Rev, error) {
	r, err := v.upload(e, l, icon, auto)
	if err != nil {
		return nil, err
	}
	return v.add(r)
}

// upload envia os arquivos da versão, sem registrá-la ainda. Só lê o cofre, então vários podem rodar juntos.
func (v *Vault) upload(e Emulator, l *Local, icon []byte, auto bool) (Rev, error) {
	blob, hash, err := Pack(e, l)
	if err != nil {
		return Rev{}, err
	}
	k := e.ID + "/" + l.Key
	now := time.Now()
	r := Rev{ID: fmt.Sprintf("%d-%s", now.UnixMilli(), NewID(4)), Emu: e.ID, Game: l.Key, Title: l.Title,
		Hash: hash, Files: len(l.Files), SavedAt: l.SavedAt, CreatedAt: now.UnixMilli(), Auto: auto}
	for _, f := range l.Files {
		r.Size += f.Size
	}
	// Todas as versões do mesmo jogo ficam na mesma pasta.
	dir := "saves/" + clean(e.ID) + "/" + clean(l.Key)
	if l.Title != l.Key {
		dir = "saves/" + clean(e.ID) + "/" + clean(l.Title) + " [" + clean(l.Key) + "]"
	}
	for _, o := range v.Items[k] {
		dir = path.Dir(o.Blob)
		if r.Icon == "" {
			r.Icon = o.Icon
		}
		if o.Hash == hash { // conteúdo idêntico já guardado: reaproveita o zip
			r.Blob = o.Blob
		}
	}
	if r.Blob == "" {
		r.Blob = fmt.Sprintf("%s/%s_%s_%s.zip", dir, now.Format("2006-01-02_15-04-05"), clean(v.Me.Name), r.ID[len(r.ID)-4:])
		if err = putNew(v.St, r.Blob, blob); err != nil {
			return r, err
		}
	}
	if r.Icon == "" && len(icon) > 0 && v.St.Put(dir+"/icon.png", icon) == nil {
		r.Icon = dir + "/icon.png"
	}
	return r, nil
}

func (v *Vault) add(r Rev) (*Rev, error) {
	n := len(v.Me.Revs)
	r.Seq = v.Seq + 1
	v.Me.Revs = append(v.Me.Revs, r)
	if err := v.save(); err != nil {
		v.Me.Revs = v.Me.Revs[:n]
		return nil, err
	}
	v.merge()
	return v.Items[r.Emu+"/"+r.Game][0], nil
}

// Promote torna uma versão antiga a atual em todos os dispositivos, sem apagar nada.
func (v *Vault) Promote(o *Rev) (*Rev, error) {
	r := *o
	now := time.Now().UnixMilli()
	r.ID, r.CreatedAt, r.RestoredFrom, r.Auto, r.By = fmt.Sprintf("%d-%s", now, NewID(4)), now, o.ID, false, ""
	return v.add(r)
}

func (v *Vault) Find(id string) *Rev {
	for _, rs := range v.Items {
		for _, r := range rs {
			if r.ID == id {
				return r
			}
		}
	}
	return nil
}

// SetMark fixa, anota ou apaga versões. O zip só é apagado se nenhuma versão viva o usar.
func (v *Vault) SetMark(ids []string, f func(*Mark)) error {
	blobs := map[string]bool{}
	if v.Me.Marks == nil {
		v.Me.Marks = map[string]Mark{}
	}
	for _, id := range ids {
		r := v.Find(id)
		if r == nil {
			return errors.New("versão não encontrada; atualize a lista")
		}
		m := r.Mark
		f(&m)
		v.Seq++
		m.At = v.Seq
		v.Me.Marks[id] = m
		if m.Deleted {
			blobs[r.Blob] = true
		}
	}
	v.merge()
	for _, rs := range v.Items {
		for _, r := range rs {
			delete(blobs, r.Blob)
		}
	}
	for b := range blobs {
		if strings.HasPrefix(b, "saves/") {
			v.trash = append(v.trash, b) // só depois de o diário estar salvo
		}
	}
	return v.save()
}

// Prune mantém as `keep` versões mais novas do jogo; fixadas e a atual nunca são apagadas.
func (v *Vault) Prune(k string, keep int) error {
	if keep <= 0 {
		return nil
	}
	var ids []string
	for i, r := range v.Items[k] {
		if i >= keep && !r.Mark.Pinned {
			ids = append(ids, r.ID)
		}
	}
	if len(ids) == 0 {
		return nil
	}
	return v.SetMark(ids, func(m *Mark) { m.Deleted = true })
}

// ---------- Comparação ----------

const (
	Synced     = "synced"
	LocalNewer = "localNewer"
	CloudNewer = "cloudNewer"
	LocalOnly  = "localOnly"
	CloudOnly  = "cloudOnly"
	Conflict   = "conflict"
)

// Compare decide quem está mais atualizado. base = hash da última sincronização neste dispositivo.
// Não depende do relógio: só muda de lado quem realmente mudou.
func (v *Vault) Compare(k, local, base string) string {
	rs := v.Items[k]
	switch {
	case len(rs) == 0:
		return LocalOnly
	case local == "":
		return CloudOnly
	case local == rs[0].Hash:
		return Synced
	case base == rs[0].Hash:
		return LocalNewer
	case base == local, base == "" && v.Known[k+"#"+local]:
		return CloudNewer
	}
	return Conflict
}
