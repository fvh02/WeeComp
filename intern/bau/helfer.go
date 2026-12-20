package bau

// Helfer: ein anderer PC mit WeeComp kompiliert einen Teil der Dateien mit. Läuft dort nur, solange der
// Schalter „Share computing power“ an ist. Der bauende PC schickt vorverarbeitete Quellen (clang -E), der
// Helfer braucht also nur clang derselben Hauptversion, keinen Bausatz und kein SDK.

import (
	"bytes"
	"compress/gzip"
	"context"
	"crypto/rand"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"time"
)

const HelferPort = 47120

type HelferInfo struct {
	Adresse string `json:"-"`
	ID      string `json:"id"` // je Start zufällig: derselbe Helfer unter mehreren Adressen zählt einmal
	Kerne   int    `json:"kerne"`
	Clang   int    `json:"clang"`
}

// ---------- Helfer-Seite ----------

var (
	helferMu     sync.Mutex
	helferServer *http.Server
	helferUDP    net.PacketConn
)

// erlaubte Compiler-Schalter: Präprozessor-Schalter sind schon angewandt, Pfade und Plugins sind verboten
var helferFlag = regexp.MustCompile(`^(--target=[\w.-]+|-O[0-3sz]|-std=c\+\+\d+|-flto=thin|-f(no-)?[a-z][a-z-]*(=hidden)?|` +
	`-m(tvos|ios|iphoneos|appletvos)-version-min=[\d.]+|-march=[\w+.-]+|-mcpu=[\w.-]+|-w|-arch|arm64)$`)
var helferName = regexp.MustCompile(`^[\w.-]+\.cpp$`)
var helferHash = regexp.MustCompile(`^[0-9a-f]{64}$`)

// lokales Netz: privat, Tailscale (100.64/10) oder diese Maschine
func imLAN(adresse string) bool {
	h, _, _ := net.SplitHostPort(adresse)
	ip := net.ParseIP(h)
	_, cgnat, _ := net.ParseCIDR("100.64.0.0/10")
	return ip != nil && (ip.IsPrivate() || ip.IsLoopback() || ip.IsLinkLocalUnicast() || cgnat.Contains(ip))
}

// HelferAn startet (clang != "") oder stoppt (clang == "") den Helfer
func HelferAn(clang string) error {
	helferMu.Lock()
	defer helferMu.Unlock()
	if helferServer != nil {
		helferServer.Close()
		helferUDP.Close()
		helferServer, helferUDP = nil, nil
	}
	if clang == "" {
		return nil
	}
	id := make([]byte, 8)
	rand.Read(id)
	info := HelferInfo{ID: hex.EncodeToString(id), Kerne: runtime.NumCPU(), Clang: clangHauptversion(clang)}
	if info.Clang == 0 {
		return errors.New("clang missing")
	}
	ordner := filepath.Join(Datenordner(), "helfer")
	os.RemoveAll(ordner)
	os.MkdirAll(filepath.Join(ordner, "profile"), 0o755)
	platz := make(chan struct{}, info.Kerne)

	mux := http.NewServeMux()
	mux.HandleFunc("GET /info", func(w http.ResponseWriter, r *http.Request) { json.NewEncoder(w).Encode(info) })
	mux.HandleFunc("PUT /profil/{hash}", func(w http.ResponseWriter, r *http.Request) {
		h := r.PathValue("hash")
		if !helferHash.MatchString(h) {
			http.Error(w, "bad hash", 400)
			return
		}
		z, err := gzip.NewReader(io.LimitReader(r.Body, 1<<30))
		if err != nil {
			http.Error(w, err.Error(), 400)
			return
		}
		ziel := filepath.Join(ordner, "profile", h+".profdata")
		f, err := os.CreateTemp(filepath.Dir(ziel), "neu-")
		if err == nil {
			_, err = io.Copy(f, z)
			f.Close()
		}
		if err == nil && dateiHash(f.Name()) != h {
			err = errors.New("hash mismatch")
		}
		if err == nil {
			err = os.Rename(f.Name(), ziel)
		}
		if err != nil {
			os.Remove(f.Name())
			http.Error(w, err.Error(), 400)
			return
		}
	})
	mux.HandleFunc("POST /kompilieren", func(w http.ResponseWriter, r *http.Request) {
		name := r.URL.Query().Get("name")
		var flags []string
		if json.Unmarshal([]byte(r.Header.Get("X-Flags")), &flags) != nil || !helferName.MatchString(name) {
			http.Error(w, "bad request", 400)
			return
		}
		for _, f := range flags {
			if !helferFlag.MatchString(f) {
				http.Error(w, "flag not allowed: "+f, 400)
				return
			}
		}
		if p := r.URL.Query().Get("profil"); p != "" {
			pf := filepath.Join(ordner, "profile", p+".profdata")
			if _, err := os.Stat(pf); !helferHash.MatchString(p) || err != nil {
				http.Error(w, "profile missing", 409)
				return
			}
			flags = append(flags, "-fprofile-use="+pf)
		}
		platz <- struct{}{}
		defer func() { <-platz }()
		tmp, err := os.MkdirTemp(ordner, "job-")
		if err != nil {
			http.Error(w, err.Error(), 500)
			return
		}
		defer os.RemoveAll(tmp)
		z, err := gzip.NewReader(io.LimitReader(r.Body, 2<<30))
		if err != nil {
			http.Error(w, err.Error(), 400)
			return
		}
		// SDK-Version (Modul-Flag „SDK Version“) liest clang aus SDKSettings.json im -isysroot
		if sdk := r.Header.Get("X-SDK-Settings"); sdk != "" {
			j, err := base64.StdEncoding.DecodeString(sdk)
			if err != nil || !json.Valid(j) {
				http.Error(w, "bad SDK settings", 400)
				return
			}
			os.MkdirAll(filepath.Join(tmp, "sdk"), 0o755)
			os.WriteFile(filepath.Join(tmp, "sdk", "SDKSettings.json"), j, 0o644)
			flags = append(flags, "-isysroot", "sdk")
		}
		f, _ := os.Create(filepath.Join(tmp, name))
		_, err = io.Copy(f, z)
		f.Close()
		if err != nil {
			http.Error(w, err.Error(), 400)
			return
		}
		// gleicher Dateiname wie auf dem bauenden PC: PGO-Namen lokaler Funktionen hängen davon ab
		args := append(flags, "-x", "c++-cpp-output", "-c", name, "-o", "aus.o")
		c := exec.CommandContext(r.Context(), clang, args...)
		c.Dir = tmp
		versteckt(c)
		if out, err := c.CombinedOutput(); err != nil {
			http.Error(w, fmt.Sprintf("%v %s", err, letzteZeile(out)), 422)
			return
		}
		o, err := os.Open(filepath.Join(tmp, "aus.o"))
		if err != nil {
			http.Error(w, err.Error(), 500)
			return
		}
		defer o.Close()
		gz := gzip.NewWriter(w)
		io.Copy(gz, o)
		gz.Close()
	})

	l, err := net.Listen("tcp", fmt.Sprintf(":%d", HelferPort))
	if err != nil {
		return err
	}
	u, err := net.ListenPacket("udp4", fmt.Sprintf(":%d", HelferPort))
	if err != nil {
		l.Close()
		return err
	}
	helferServer = &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if !imLAN(r.RemoteAddr) {
			http.Error(w, "forbidden", 403)
			return
		}
		mux.ServeHTTP(w, r)
	})}
	helferUDP = u
	go helferServer.Serve(l)
	// Suche per Broadcast beantworten
	go func() {
		b := make([]byte, 64)
		for {
			n, von, err := u.ReadFrom(b)
			if err != nil {
				return
			}
			if string(b[:n]) == "WEECOMP-HELFER?" && imLAN(von.String()) {
				u.WriteTo([]byte(fmt.Sprintf("WEECOMP-HELFER %d %d %d", HelferPort, info.Kerne, info.Clang)), von)
			}
		}
	}()
	return nil
}

// ---------- Seite des bauenden PCs ----------

func eigeneAdressen() map[string]bool {
	m := map[string]bool{}
	as, _ := net.InterfaceAddrs()
	for _, a := range as {
		if n, ok := a.(*net.IPNet); ok {
			m[n.IP.String()] = true
		}
	}
	return m
}

// HelferSuchen: jede Adresse der eigenen /24-Netze und der üblichen Heimnetze direkt auf dem Helfer-Port anfragen
// (geht auch aus Docker-Containern, wo kein Broadcast hinauskommt), dazu Broadcast und WEECOMP_HELFER="ip[:port],…"
func HelferSuchen(ctx context.Context) []HelferInfo {
	gefunden := map[string]HelferInfo{}
	var mu sync.Mutex
	var wg sync.WaitGroup
	cl := &http.Client{Timeout: 2 * time.Second}
	eigen := eigeneAdressen()
	kandidaten := map[string]bool{}
	for _, a := range strings.Split(os.Getenv("WEECOMP_HELFER"), ",") {
		if a = strings.TrimSpace(a); a != "" {
			if !strings.Contains(a, ":") {
				a += ":" + strconv.Itoa(HelferPort)
			}
			kandidaten[a] = true
		}
	}
	// shortcut: nur /24-Netze; feste Heimnetze, weil ein Container das LAN des Hosts nicht kennt
	netze := map[string]bool{"192.168.178": true, "192.168.0": true, "192.168.1": true}
	for ip := range eigen {
		if p := net.ParseIP(ip).To4(); p != nil && p.IsPrivate() && !strings.HasPrefix(ip, "172.") {
			netze[fmt.Sprintf("%d.%d.%d", p[0], p[1], p[2])] = true
		}
	}
	for n := range netze {
		for i := 1; i < 255; i++ {
			if ip := fmt.Sprintf("%s.%d", n, i); !eigen[ip] {
				kandidaten[net.JoinHostPort(ip, strconv.Itoa(HelferPort))] = true
			}
		}
	}
	if u, err := net.ListenPacket("udp4", ":0"); err == nil {
		u.WriteTo([]byte("WEECOMP-HELFER?"), &net.UDPAddr{IP: net.IPv4bcast, Port: HelferPort})
		u.SetReadDeadline(time.Now().Add(800 * time.Millisecond))
		b := make([]byte, 64)
		for {
			n, von, err := u.ReadFrom(b)
			if err != nil {
				break
			}
			var port int
			if _, err := fmt.Sscanf(string(b[:n]), "WEECOMP-HELFER %d", &port); err != nil {
				continue
			}
			if ip := von.(*net.UDPAddr).IP.String(); !eigen[ip] {
				kandidaten[net.JoinHostPort(ip, strconv.Itoa(port))] = true
			}
		}
		u.Close()
	}
	for a := range kandidaten {
		wg.Add(1)
		go func() {
			defer wg.Done()
			c, err := (&net.Dialer{Timeout: 500 * time.Millisecond}).DialContext(ctx, "tcp", a)
			if err != nil {
				return
			}
			c.Close()
			r, err := cl.Get("http://" + a + "/info")
			if err != nil {
				return
			}
			defer r.Body.Close()
			var i HelferInfo
			if json.NewDecoder(r.Body).Decode(&i) == nil && i.Kerne > 0 {
				i.Adresse = a
				k := i.ID
				if k == "" {
					k = a
				}
				mu.Lock()
				if _, da := gefunden[k]; !da || !strings.HasPrefix(a, "172.") {
					gefunden[k] = i // LAN-Adresse vor Docker-Brücke
				}
				mu.Unlock()
			}
		}()
	}
	wg.Wait()
	var l []HelferInfo
	for _, i := range gefunden {
		l = append(l, i)
	}
	return l
}

// helferFlags: Schalter für den Helfer (ohne Präprozessor-Schalter, SDK-Pfade und Profil)
func helferFlags(flags []string) []string {
	var l []string
	for i := 0; i < len(flags); i++ {
		f := flags[i]
		switch {
		case f == "-isysroot":
			i++
		case strings.HasPrefix(f, "-D"), strings.HasPrefix(f, "-I"), strings.HasPrefix(f, "--sysroot"),
			strings.HasPrefix(f, "-fprofile-use"):
		default:
			l = append(l, f)
		}
	}
	return l
}

var helferClient = &http.Client{Timeout: 2 * time.Hour}

// fernKompilieren: q vorverarbeiten, beim Helfer kompilieren lassen, Objekt nach o schreiben
func fernKompilieren(ctx context.Context, h HelferInfo, clang string, flags []string, profil, profilHash, q, o string) error {
	c := exec.CommandContext(ctx, clang, append(append([]string{}, flags...), "-E", q)...)
	versteckt(c)
	var fehler bytes.Buffer
	c.Stderr = &fehler
	pre, err := c.Output()
	if err != nil {
		return fmt.Errorf("preprocess: %v %s", err, letzteZeile(fehler.Bytes()))
	}
	var body bytes.Buffer
	gz := gzip.NewWriter(&body)
	gz.Write(pre)
	gz.Close()
	fl, _ := json.Marshal(helferFlags(flags))
	var sdk []byte
	for i, f := range flags {
		if f == "-isysroot" && i+1 < len(flags) {
			sdk, _ = os.ReadFile(filepath.Join(flags[i+1], "SDKSettings.json"))
		}
	}
	url := fmt.Sprintf("http://%s/kompilieren?name=%s", h.Adresse, filepath.Base(q))
	if profil != "" {
		url += "&profil=" + profilHash
	}
	for versuch := 0; ; versuch++ {
		req, _ := http.NewRequestWithContext(ctx, "POST", url, bytes.NewReader(body.Bytes()))
		req.Header.Set("X-Flags", string(fl))
		if sdk != nil {
			req.Header.Set("X-SDK-Settings", base64.StdEncoding.EncodeToString(sdk))
		}
		r, err := helferClient.Do(req)
		if err != nil {
			return err
		}
		if r.StatusCode == 409 && versuch == 0 {
			r.Body.Close()
			if err := profilSenden(ctx, h, profil, profilHash); err != nil {
				return err
			}
			continue
		}
		defer r.Body.Close()
		if r.StatusCode != 200 {
			t, _ := io.ReadAll(io.LimitReader(r.Body, 4096))
			return fmt.Errorf("%s: %s", h.Adresse, strings.TrimSpace(string(t)))
		}
		z, err := gzip.NewReader(r.Body)
		if err != nil {
			return err
		}
		f, err := os.Create(o + ".tmp")
		if err != nil {
			return err
		}
		_, err = io.Copy(f, z)
		f.Close()
		if err != nil {
			os.Remove(o + ".tmp")
			return err
		}
		return os.Rename(o+".tmp", o)
	}
}

var (
	profilSendenMu sync.Mutex
	profilGesendet = map[string]bool{}
)

// profilSenden: PGO-Profil einmal pro Helfer übertragen (parallele Aufträge warten aufeinander)
func profilSenden(ctx context.Context, h HelferInfo, profil, hash string) error {
	profilSendenMu.Lock()
	defer profilSendenMu.Unlock()
	if profilGesendet[h.Adresse+hash] {
		return nil
	}
	f, err := os.Open(profil)
	if err != nil {
		return err
	}
	defer f.Close()
	pr, pw := io.Pipe()
	go func() {
		gz := gzip.NewWriter(pw)
		_, err := io.Copy(gz, f)
		if err == nil {
			err = gz.Close()
		}
		pw.CloseWithError(err)
	}()
	req, _ := http.NewRequestWithContext(ctx, "PUT", "http://"+h.Adresse+"/profil/"+hash, pr)
	r, err := helferClient.Do(req)
	if err != nil {
		return err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		t, _ := io.ReadAll(io.LimitReader(r.Body, 4096))
		return fmt.Errorf("profile upload: %s", strings.TrimSpace(string(t)))
	}
	profilGesendet[h.Adresse+hash] = true
	return nil
}
