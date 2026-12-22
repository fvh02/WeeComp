// Package seed beschreibt, wie eine IPA gebaut wird (Bausatz, PGO-Profil, Compiler, Steuerung, App-Einstellungen).
// Ein Seed ist eine JSON-Datei in seeds/; ihr Name ist der Hash über den Inhalt (ohne „ergebnis“). Gleicher Seed =
// gleicher Bauweg. seeds/index.json teilt die Seeds in „official“ (getestet, freigegeben) und „experimental“.
// Das Tool holt Index und Seeds von GitHub (Zwischenspeicher im Datenordner), sonst gelten die mitgelieferten.
package seed

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"time"
)

const (
	HashLaenge = 12
	Quelle     = "https://raw.githubusercontent.com/fvh02/WeeComp/main/seeds/"
	// Profile der Seeds hängen am GitHub-Release „seeds“
	ProfilQuelle  = "https://github.com/fvh02/WeeComp/releases/download/seeds/"
	Offiziell     = "official"
	Experimentell = "experimental"
)

var (
	// Mitgeliefert: der Ordner seeds/ (von main per go:embed gesetzt)
	Dateien fs.FS
	// Cache: Ordner mit von GitHub geladenen Seeds (hat Vorrang vor den mitgelieferten)
	Cache string
	mu    sync.Mutex
)

type Seed struct {
	Name     string   `json:"name"`
	Getestet bool     `json:"getestet"`
	Spiele   []string `json:"spiele,omitempty"` // leer: alle Spiele
	// Plattform: "ios" (iPhone und iPad) oder "tvos" (Apple TV); leer: beide
	Plattform string `json:"plattform,omitempty"`
	Bausatz  Bausatz  `json:"bausatz"`
	ClangMin int      `json:"clang_min,omitempty"`
	Profil   *Profil  `json:"profil,omitempty"`
	// Pipelines: Liste der Grafik-Pipelines (Dolphin-UID-Cache), die die App vor dem Start kompiliert;
	// liegt wie das Profil im Release „seeds“
	Pipelines *Profil `json:"pipelines,omitempty"`
	// Vertexformate (gx-alpha): auf dem Server aufgezeichnete Eckpunkt-Formate; WeeComp erzeugt daraus vorab
	// übersetzte Eckpunkt-Lader (gx_formate.cpp). Liegt wie das Profil im Release „seeds“
	Vertexformate *Profil `json:"vertexformate,omitempty"`
	// Generator: Optionen des Übersetzers; "fpr" = Gleitkomma-Register als lokale Variablen, schnelle
	// Paired-Singles (weecomp-gen --opt). Leer: Übersetzung wie bisher
	Generator []string `json:"generator,omitempty"`
	Steuerung string   `json:"steuerung,omitempty"`
	// Umgebung: Umgebungsvariablen, die die App vor dem Start setzt (z. B. WIIRECOMP_THP)
	Umgebung map[string]string `json:"umgebung,omitempty"`
	// App und Analyse: dokumentierte Einstellungen des Weges (Teil des Hashs)
	App     map[string]any `json:"app,omitempty"`
	Analyse map[string]any `json:"analyse,omitempty"`
	// Ergebnis: Messwerte und Hinweise, nicht Teil des Hashs
	Ergebnis map[string]any `json:"ergebnis,omitempty"`
}

type Bausatz struct {
	Art string `json:"art"`          // lto | normal
	ID  string `json:"id,omitempty"` // bausatz.json „id“, mit dem der Seed entstand
}

type Profil struct {
	Datei    string         `json:"datei"`
	SHA256   string         `json:"sha256"`
	Aufnahme map[string]any `json:"aufnahme,omitempty"`
}

// Index: Kanal → Hashes
type Index map[string][]string

// Eintrag: ein Seed zur Auswahl in der Oberfläche
type Eintrag struct {
	Hash     string `json:"hash"`
	Name     string `json:"name"`
	Kanal    string `json:"kanal"`
	Getestet bool   `json:"getestet"`
	// Plattform: leer = für alle Geräte
	Plattform string `json:"plattform,omitempty"`
}

// Hash: SHA-256 über das JSON ohne „ergebnis“, Schlüssel sortiert, ohne Leerraum; die ersten 12 Hex-Zeichen
func Hash(roh []byte) (string, error) {
	var m map[string]any
	if err := json.Unmarshal(roh, &m); err != nil {
		return "", err
	}
	delete(m, "ergebnis")
	k, err := json.Marshal(m) // encoding/json sortiert Map-Schlüssel
	if err != nil {
		return "", err
	}
	s := sha256.Sum256(k)
	return hex.EncodeToString(s[:])[:HashLaenge], nil
}

func roh(name string) ([]byte, error) {
	mu.Lock()
	c := Cache
	mu.Unlock()
	if c != "" {
		if d, err := os.ReadFile(filepath.Join(c, name)); err == nil {
			return d, nil
		}
	}
	if Dateien == nil {
		return nil, fs.ErrNotExist
	}
	return fs.ReadFile(Dateien, name)
}

func lesen(hash string) (*Seed, error) {
	d, err := roh(hash + ".json")
	if err != nil {
		return nil, fmt.Errorf("seed %s not found", hash)
	}
	if h, _ := Hash(d); h != hash {
		return nil, fmt.Errorf("seed %s: content does not match its hash", hash)
	}
	var s Seed
	if err := json.Unmarshal(d, &s); err != nil {
		return nil, fmt.Errorf("seed %s: %v", hash, err)
	}
	return &s, nil
}

func indexLesen() Index {
	var i Index
	if d, err := roh("index.json"); err == nil {
		json.Unmarshal(d, &i)
	}
	return i
}

func passt(s *Seed, id, plattform string) bool {
	if plattform != "" && s.Plattform != "" && s.Plattform != plattform {
		return false
	}
	if len(s.Spiele) == 0 {
		return true
	}
	for _, x := range s.Spiele {
		if x == id {
			return true
		}
	}
	return false
}

// PlattformName: Plattform eines Bauauftrags für die Seed-Auswahl ("" = Apple TV)
func PlattformName(p string) string {
	if p == "" {
		return "tvos"
	}
	return p
}

// Auswahl: alle Seeds für eine Spiel-ID und Plattform ("" = alle Plattformen), offizielle zuerst; innerhalb
// eines Kanals plattformspezifische vor spielspezifischen vor allgemeinen
func Auswahl(id, plattform string) []Eintrag {
	var out []Eintrag
	for _, kanal := range []string{Offiziell, Experimentell} {
		var liste []Eintrag
		rang := map[string]int{}
		for _, h := range indexLesen()[kanal] {
			s, err := lesen(h)
			if err != nil || !passt(s, id, plattform) {
				continue
			}
			liste = append(liste, Eintrag{h, s.Name, kanal, s.Getestet, s.Plattform})
			r := 2
			if s.Plattform != "" {
				r = 0
			} else if len(s.Spiele) > 0 {
				r = 1
			}
			rang[h] = r
		}
		sort.SliceStable(liste, func(i, j int) bool { return rang[liste[i].Hash] < rang[liste[j].Hash] })
		out = append(out, liste...)
	}
	return out
}

// Verfuegbar: steht der Seed für Spiel und Plattform zur Auswahl?
func Verfuegbar(id, plattform, hash string) bool {
	for _, e := range Auswahl(id, plattform) {
		if e.Hash == hash {
			return true
		}
	}
	return false
}

// Waehlen: gewünschter Seed (muss im Index stehen und zu Spiel und Plattform passen), sonst der erste aus Auswahl
func Waehlen(id, wunsch, plattform string) (string, *Seed, error) {
	liste := Auswahl(id, plattform)
	if len(liste) == 0 {
		return "", nil, errors.New("no seed for this game")
	}
	h := liste[0].Hash
	if wunsch = strings.ToLower(strings.TrimSpace(wunsch)); wunsch != "" {
		h = ""
		for _, e := range liste {
			if e.Hash == wunsch {
				h = wunsch
			}
		}
		if h == "" {
			return "", nil, fmt.Errorf("seed %s is not available for %s on %s", wunsch, id, plattform)
		}
	}
	s, err := lesen(h)
	return h, s, err
}

func holen(ctx context.Context, url string) ([]byte, error) {
	req, _ := http.NewRequestWithContext(ctx, "GET", url, nil)
	req.Header.Set("User-Agent", "WeeComp")
	r, err := http.DefaultClient.Do(req)
	if err != nil {
		return nil, err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return nil, fmt.Errorf("%s: %s", url, r.Status)
	}
	return io.ReadAll(io.LimitReader(r.Body, 1<<20))
}

// Aktualisieren: Index und fehlende Seeds von GitHub in den Cache laden. Seeds, deren Inhalt nicht zum Namen
// passt, werden verworfen; der Index wird erst geschrieben, wenn alle seine Seeds da sind.
func Aktualisieren(ctx context.Context, cache string) error {
	if os.Getenv("WEECOMP_SEEDS_OFFLINE") != "" { // nur mitgelieferte Seeds (Opt-Build, Tests)
		return errors.New("offline")
	}
	ctx, stop := context.WithTimeout(ctx, 20*time.Second)
	defer stop()
	os.MkdirAll(cache, 0o755)
	mu.Lock()
	Cache = cache
	mu.Unlock()
	d, err := holen(ctx, Quelle+"index.json")
	if err != nil {
		return err
	}
	var i Index
	if err := json.Unmarshal(d, &i); err != nil {
		return fmt.Errorf("index.json: %v", err)
	}
	for _, hs := range i {
		for _, h := range hs {
			if len(h) != HashLaenge || strings.Trim(h, "0123456789abcdef") != "" {
				return fmt.Errorf("index.json: invalid seed %q", h)
			}
			if _, err := os.Stat(filepath.Join(cache, h+".json")); err == nil {
				continue
			}
			s, err := holen(ctx, Quelle+h+".json")
			if err != nil {
				return err
			}
			if got, _ := Hash(s); got != h {
				return fmt.Errorf("seed %s: content does not match its hash", h)
			}
			if err := os.WriteFile(filepath.Join(cache, h+".json"), s, 0o644); err != nil {
				return err
			}
		}
	}
	return os.WriteFile(filepath.Join(cache, "index.json"), d, 0o644)
}

// ProfilPfad: Profil des Seeds aus den Ordnern suchen, sonst vom Release „seeds“ in ziel laden; SHA-256 geprüft
func ProfilPfad(ctx context.Context, p *Profil, ordner []string, ziel string) (string, error) {
	if p.Datei == "" || strings.ContainsAny(p.Datei, `/\`) {
		return "", errors.New("invalid profile name")
	}
	for _, o := range ordner {
		f := filepath.Join(o, p.Datei)
		if dateiSHA256(f) == p.SHA256 {
			return f, nil
		}
	}
	req, _ := http.NewRequestWithContext(ctx, "GET", ProfilQuelle+p.Datei, nil)
	req.Header.Set("User-Agent", "WeeComp")
	r, err := http.DefaultClient.Do(req)
	if err != nil {
		return "", err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return "", fmt.Errorf("profile %s: %s", p.Datei, r.Status)
	}
	os.MkdirAll(ziel, 0o755)
	f := filepath.Join(ziel, p.Datei)
	tmp := f + ".tmp"
	w, err := os.Create(tmp)
	if err != nil {
		return "", err
	}
	_, err = io.Copy(w, r.Body)
	w.Close()
	if err != nil {
		os.Remove(tmp)
		return "", err
	}
	if dateiSHA256(tmp) != p.SHA256 {
		os.Remove(tmp)
		return "", fmt.Errorf("profile %s: checksum mismatch", p.Datei)
	}
	return f, os.Rename(tmp, f)
}

func dateiSHA256(p string) string {
	f, err := os.Open(p)
	if err != nil {
		return ""
	}
	defer f.Close()
	h := sha256.New()
	io.Copy(h, f)
	return hex.EncodeToString(h.Sum(nil))
}

// Alle: Hashes aller verfügbaren Seeds (Index aus Cache oder mitgeliefert)
func Alle() []string {
	var out []string
	for _, hs := range indexLesen() {
		out = append(out, hs...)
	}
	sort.Strings(out)
	return out
}

// Speichern: JSON-Datei als Seed ablegen (Name = Hash); liefert den Hash
func Speichern(quelle, ordner string) (string, error) {
	d, err := os.ReadFile(quelle)
	if err != nil {
		return "", err
	}
	var s Seed
	if err := json.Unmarshal(d, &s); err != nil {
		return "", err
	}
	h, err := Hash(d)
	if err != nil {
		return "", err
	}
	return h, os.WriteFile(path.Join(ordner, h+".json"), d, 0o644)
}
