package core

import (
	"context"
	"crypto/subtle"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"net/http"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"golang.org/x/net/webdav"
)

// Lan deixa o Switch falar com a pasta do cofre pelo Wi-Fi de casa, via WebDAV simples.
type Lan struct {
	srv     *http.Server
	udp     net.PacketConn
	Changes atomic.Int64 // sobe quando outro dispositivo grava algo
	LastBy  atomic.Value
	mu      sync.Mutex
	fails   map[string][]time.Time
}

func (l *Lan) Stop() {
	if l.srv != nil {
		c, f := context.WithTimeout(context.Background(), 3*time.Second)
		l.srv.Shutdown(c)
		f()
		l.srv = nil
	}
	if l.udp != nil {
		l.udp.Close()
		l.udp = nil
	}
}

// Start liga a conexão da rede. Com google != nil, o cofre está no Drive e o PC só entrega ao Switch
// os dados do cliente Google (nunca o login), para ninguém digitar textos longos no console.
func (l *Lan) Start(root, code, name string, port int, google []byte) error {
	l.Stop()
	l.fails = map[string][]time.Time{}
	ln, err := net.Listen("tcp", fmt.Sprintf(":%d", port))
	if err != nil {
		return fmt.Errorf("a porta %d está ocupada por outro programa", port)
	}
	st := FolderStore{root}
	dav := &webdav.Handler{FileSystem: webdav.Dir(root), LockSystem: webdav.NewMemLS()}
	l.srv = &http.Server{ReadHeaderTimeout: 10 * time.Second, Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		ip, _, _ := net.SplitHostPort(r.RemoteAddr)
		if a := net.ParseIP(ip); a == nil || !(a.IsPrivate() || a.IsLoopback() || a.IsLinkLocalUnicast()) {
			http.Error(w, "só na rede de casa", 403)
			return
		}
		if l.blocked(ip) {
			http.Error(w, "muitas tentativas; espere um minuto", 429)
			return
		}
		_, pass, _ := r.BasicAuth()
		if subtle.ConstantTimeCompare([]byte(pass), []byte(code)) != 1 {
			if pass != "" {
				l.fail(ip)
			}
			w.Header().Set("WWW-Authenticate", `Basic realm="SaveTide"`)
			http.Error(w, "código errado", 401)
			return
		}
		p := strings.TrimPrefix(r.URL.Path, "/")
		if google != nil {
			if r.Method != "GET" || p != "google.json" {
				http.Error(w, "o cofre fica no Google Drive", 404)
				return
			}
			w.Write(google)
			return
		}
		switch r.Method {
		case "PUT":
			// Recebe tudo antes de gravar: se o Wi-Fi cair no meio, nada fica pela metade.
			b, err := io.ReadAll(http.MaxBytesReader(w, r.Body, MaxBlob))
			if err != nil || (r.ContentLength >= 0 && int64(len(b)) != r.ContentLength) {
				http.Error(w, "envio incompleto", 400)
				return
			}
			if err = st.Put(p, b); err != nil {
				http.Error(w, err.Error(), 500)
				return
			}
			if strings.HasPrefix(p, "devices/") {
				var j Journal
				if json.Unmarshal(b, &j) == nil {
					l.LastBy.Store(j.Name)
				}
				l.Changes.Add(1)
			}
			w.WriteHeader(201)
		case "GET", "HEAD", "PROPFIND", "MKCOL", "DELETE", "OPTIONS":
			if r.Method == "DELETE" && !strings.HasPrefix(p, "saves/") {
				http.Error(w, "não permitido", 403)
				return
			}
			dav.ServeHTTP(w, r)
		default:
			http.Error(w, "não permitido", 405)
		}
	})}
	go l.srv.Serve(ln)

	// Descoberta: o Switch grita "SAVETIDE?" na rede e o PC responde nome e porta.
	if u, err := net.ListenPacket("udp4", fmt.Sprintf(":%d", port)); err == nil {
		l.udp = u
		go func() {
			buf := make([]byte, 64)
			for {
				n, from, err := u.ReadFrom(buf)
				if err != nil {
					return
				}
				if string(buf[:n]) == "SAVETIDE?" {
					b, _ := json.Marshal(map[string]any{"app": "savetide", "name": name, "port": port})
					u.WriteTo(b, from)
				}
			}
		}()
	}
	return nil
}

func (l *Lan) blocked(ip string) bool {
	l.mu.Lock()
	defer l.mu.Unlock()
	var keep []time.Time
	for _, t := range l.fails[ip] {
		if time.Since(t) < time.Minute {
			keep = append(keep, t)
		}
	}
	l.fails[ip] = keep
	return len(keep) >= 8
}

func (l *Lan) fail(ip string) {
	l.mu.Lock()
	l.fails[ip] = append(l.fails[ip], time.Now())
	l.mu.Unlock()
}

// LanIPs lista os endereços deste PC na rede de casa, o mais provável primeiro.
func LanIPs() []string {
	var out []string
	if c, err := net.Dial("udp4", "192.0.2.1:9"); err == nil { // não envia nada; só pergunta a rota
		out = append(out, c.LocalAddr().(*net.UDPAddr).IP.String())
		c.Close()
	}
	as, _ := net.InterfaceAddrs()
	for _, a := range as {
		if n, ok := a.(*net.IPNet); ok && n.IP.To4() != nil && n.IP.IsPrivate() && (len(out) == 0 || n.IP.String() != out[0]) {
			out = append(out, n.IP.String())
		}
	}
	return out
}
