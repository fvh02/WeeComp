// Package bau: Spiel → statische Analyse → C++ → tvOS-Programm → signierte IPA.
package bau

import (
	"archive/zip"
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"image"
	_ "image/jpeg"
	"image/png"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"slices"
	"sort"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"
	"weecomp/intern/seed"
	"weecomp/intern/statusseite"

	"howett.net/plist"

	"weecomp/intern/analyse"
	"weecomp/intern/car"
	"weecomp/intern/disc"
	"weecomp/intern/symbol"
)

type Auftrag struct {
	Spiel     string // Pfad zur RVZ/ISO/WBFS
	Ausgabe   string // Ordner für die IPA
	SDK       string
	Clang     string
	Rcodesign string
	Profil    string // .mobileprovision
	P12       string
	P12Pass   string
	Steuerung string // gc | wiimote | seitlich; leer = aus dem Seed
	Seed      string // gewünschter Seed (Hash oder Anfang); leer = empfohlener Seed des Spiels
	MitSpiel  bool   // Spiel in die IPA packen
	Miis      string // RFL_DB.dat des Nutzers (leer = keine); die App übernimmt sie beim ersten Start
	Jobs      int
	Plattform string // "" oder "tvos" = Apple TV, "ios" = iPhone und iPad
}

func (a Auftrag) iOS() bool { return a.Plattform == "ios" }

// kitName: Bausatz-Ordner der Plattform (bausatz, bausatz-lto bzw. bausatz-ios, bausatz-ios-lto)
func kitName(a Auftrag, name string) string {
	if a.iOS() {
		return strings.Replace(name, "bausatz", "bausatz-ios", 1)
	}
	return name
}

// Ereignis: Fortschritt für die Oberfläche
type Ereignis struct {
	Schritt int     `json:"schritt"` // 0..6
	Anteil  float64 `json:"anteil"`  // 0..1 innerhalb des Schritts
	Text    string  `json:"text"`
	Fertig  bool    `json:"fertig"`
	Fehler  string  `json:"fehler,omitempty"`
	IPA     string  `json:"ipa,omitempty"`
}

var Schritte = []string{"Read game", "Find code", "Translate", "Compile", "Link", "Icon", "Package"}

type Bausatz struct {
	ID            string            `json:"id"`
	Art           string            `json:"art"`
	Compile       []string          `json:"compile"`
	Link          []string          `json:"link"`
	Eingaben      []string          `json:"eingaben"`
	Ordner        string            `json:"-"`
	Profil        string            `json:"-"` // PGO-Profil aus dem Seed ({PROFIL})
	Cache         string            `json:"-"` // ThinLTO-Cache ({CACHE})
	Seed          string            `json:"-"` // Hash des verwendeten Seeds
	Umgebung      map[string]string `json:"-"` // aus dem Seed, für die App (Info.plist WRUmgebung)
	Pipelines     string            `json:"-"` // Pipeline-Liste aus dem Seed (<Spiel-ID>.uidcache in der App)
	Vertexformate string            `json:"-"` // gx-alpha: aufgezeichnete Eckpunkt-Formate aus dem Seed
	GenOpt        bool              `json:"-"` // Seed "generator": ["fpr"] → weecomp-gen --opt
}

// BausatzLaden: „bausatz“ (normal) oder „bausatz-lto“ neben der Programmdatei
func BausatzLaden(name string) (*Bausatz, error) {
	o := filepath.Join(ProgrammOrdner(), name)
	d, err := os.ReadFile(filepath.Join(o, "bausatz.json"))
	if err != nil {
		return nil, errors.New("kit missing")
	}
	b := &Bausatz{Ordner: o}
	return b, json.Unmarshal(d, b)
}

func (b *Bausatz) ersetzen(l []string, sdk string) []string {
	out := make([]string, len(l))
	for i, a := range l {
		a = strings.ReplaceAll(a, "{SDK}", sdk)
		a = strings.ReplaceAll(a, "{KIT}", b.Ordner)
		a = strings.ReplaceAll(a, "{PROFIL}", b.Profil)
		a = strings.ReplaceAll(a, "{CACHE}", b.Cache)
		out[i] = a
	}
	return out
}

// seedDatei: Zusatzdatei des Seeds (wie das Profil gesucht oder geladen); leer, wenn keine oder nicht ladbar
func seedDatei(ctx context.Context, d *seed.Profil) string {
	if d == nil {
		return ""
	}
	p, err := seed.ProfilPfad(ctx, d,
		[]string{filepath.Join(ProgrammOrdner(), "profile"), filepath.Join(Datenordner(), "profile")},
		filepath.Join(Datenordner(), "profile"))
	if err != nil {
		return ""
	}
	return p
}

// gxFormateSchreiben (gx-alpha): aus den aufgezeichneten Eckpunkt-Formaten (je Zeile TVtxDesc low, high,
// VAT g0, g1, g2 als Hex) die vorab übersetzten Eckpunkt-Lader erzeugen (wie werkzeuge/gx-formate.py)
func gxFormateSchreiben(liste, ziel string) (int, error) {
	d, err := os.ReadFile(liste)
	if err != nil {
		return 0, err
	}
	var b strings.Builder
	b.WriteString("// Erzeugt von WeeComp – vorab übersetzte Eckpunkt-Lader (gx-alpha)\n#include <iterator>\n\n" +
		"#include \"VideoCommon/VertexLoaderAOTStufen.h\"\n\nnamespace\n{\nconstexpr VertexLoaderAOT::Eintrag formate[] = {\n")
	gesehen := map[string]bool{}
	n := 0
	for _, z := range strings.Split(string(d), "\n") {
		f := strings.Fields(z)
		if len(f) != 5 || gesehen[strings.Join(f, " ")] {
			continue
		}
		for _, x := range f {
			if _, err := strconv.ParseUint(x, 16, 32); err != nil {
				return 0, fmt.Errorf("vertex formats: %q", z)
			}
		}
		gesehen[strings.Join(f, " ")] = true
		fmt.Fprintf(&b, "    WIIRECOMP_VTX_FORMAT(0x%su, 0x%su, 0x%su, 0x%su, 0x%su),\n", f[0], f[1], f[2], f[3], f[4])
		n++
	}
	if n == 0 {
		return 0, nil
	}
	b.WriteString("};\n}  // namespace\n\nnamespace VertexLoaderAOT\n{\nextern const Eintrag* const g_formate = formate;\n" +
		"extern const std::size_t g_formate_anzahl = std::size(formate);\n}  // namespace VertexLoaderAOT\n")
	return n, os.WriteFile(ziel, []byte(b.String()), 0o644)
}

// pipelinesPfad: Pipeline-Liste des Seeds (wie das Profil gesucht oder geladen); leer, wenn keine
// oder nicht ladbar (dann kompiliert die App die Pipelines wie bisher erst beim ersten Bedarf)
func pipelinesPfad(ctx context.Context, s *seed.Seed) string {
	if s.Pipelines == nil {
		return ""
	}
	p, err := seed.ProfilPfad(ctx, s.Pipelines,
		[]string{filepath.Join(ProgrammOrdner(), "profile"), filepath.Join(Datenordner(), "profile")},
		filepath.Join(Datenordner(), "profile"))
	if err != nil {
		return ""
	}
	return p
}

// seedBausatz wählt den Seed und lädt den Bausatz dazu. Fehlt etwas für den LTO-Weg (Bausatz, Clang-Version,
// Profil), wird mit dem normalen Bausatz gebaut und ein Hinweis zurückgegeben.
func seedBausatz(ctx context.Context, id string, a *Auftrag) (*Bausatz, *seed.Seed, string, error) {
	seed.Aktualisieren(ctx, filepath.Join(Datenordner(), "seeds")) // offline: zuletzt geladene oder mitgelieferte
	h, s, err := seed.Waehlen(id, a.Seed, seed.PlattformName(a.Plattform))
	if err != nil {
		return nil, nil, "", err
	}
	if a.Steuerung == "" {
		a.Steuerung = s.Steuerung
	}
	if a.Steuerung == "" {
		a.Steuerung = "gc"
	}
	grund := ""
	if s.Bausatz.Art == "lto" {
		kit, err := BausatzLaden(kitName(*a, "bausatz-lto"))
		switch {
		case err != nil:
			grund = "LTO kit missing"
		case s.ClangMin > 0 && clangHauptversion(a.Clang) < s.ClangMin:
			grund = fmt.Sprintf("LTO kit needs clang %d or newer", s.ClangMin)
		case s.Profil != nil:
			p, err := seed.ProfilPfad(ctx, s.Profil,
				[]string{filepath.Join(ProgrammOrdner(), "profile"), filepath.Join(Datenordner(), "profile")},
				filepath.Join(Datenordner(), "profile"))
			if err != nil {
				grund = "PGO profile missing (" + err.Error() + ")"
			}
			kit.Profil = p
		}
		if grund == "" {
			kit.Cache = filepath.Join(Datenordner(), "lto-cache")
			kit.Seed = h
			kit.Umgebung = s.Umgebung
			kit.Pipelines = pipelinesPfad(ctx, s)
			kit.Vertexformate = seedDatei(ctx, s.Vertexformate)
			kit.GenOpt = slices.Contains(s.Generator, "fpr")
			hinweis := ""
			if s.Bausatz.ID != "" && kit.ID != s.Bausatz.ID {
				hinweis = "kit differs from the seed"
			}
			return kit, s, hinweis, nil
		}
	}
	kit, err := BausatzLaden(kitName(*a, "bausatz"))
	if err != nil {
		return nil, nil, "", err
	}
	kit.Seed = h
	kit.Umgebung = s.Umgebung
	kit.Pipelines = pipelinesPfad(ctx, s)
	kit.Vertexformate = seedDatei(ctx, s.Vertexformate)
	kit.GenOpt = slices.Contains(s.Generator, "fpr")
	if grund != "" {
		grund += ", using the normal kit (slower)"
	} else if s.Bausatz.ID != "" && kit.ID != s.Bausatz.ID {
		grund = "kit differs from the seed"
	}
	return kit, s, grund, nil
}

// Info: Kopfdaten eines Spiels für die Liste
type Info struct {
	ID, Name string
	Groesse  int64
}

func SpielInfo(pfad string) (*Info, error) {
	a, err := disc.Oeffnen(pfad)
	if err != nil {
		return nil, err
	}
	defer a.Schliessen()
	st, _ := os.Stat(pfad)
	return &Info{a.ID, a.Name, st.Size()}, nil
}

// GameTDB ist manchmal sehr langsam; ohne Limit hängt der ganze Build am Cover
var coverClient = &http.Client{Timeout: 90 * time.Second}

// CoverLaden: GameTDB, ganze Hülle in hoher Auflösung bevorzugt; Ergebnis im Datenordner zwischengespeichert
func CoverLaden(ctx context.Context, id string) (image.Image, error) {
	cache := filepath.Join(Datenordner(), "cover", id+".png")
	if f, err := os.Open(cache); err == nil {
		defer f.Close()
		img, _, err := image.Decode(f)
		return img, err
	}
	for _, art := range []string{"coverfullHQ", "coverfull", "coverHQ", "cover"} {
		for _, sprache := range []string{"EN", "DE", "US", "FR", "JA"} {
			url := fmt.Sprintf("https://art.gametdb.com/wii/%s/%s/%s.png", art, sprache, id)
			req, _ := http.NewRequestWithContext(ctx, "GET", url, nil)
			req.Header.Set("User-Agent", "WeeComp")
			r, err := coverClient.Do(req)
			if err != nil {
				return nil, err
			}
			d, _ := io.ReadAll(r.Body)
			r.Body.Close()
			if r.StatusCode != 200 {
				continue
			}
			img, _, err := image.Decode(bytes.NewReader(d))
			if err != nil {
				continue
			}
			os.MkdirAll(filepath.Dir(cache), 0o755)
			os.WriteFile(cache, d, 0o644)
			return img, nil
		}
	}
	return nil, errors.New("no cover found")
}

func Ausfuehren(ctx context.Context, a Auftrag, melden func(Ereignis)) (ipa string, err error) {
	m := func(s int, anteil float64, f string, x ...any) {
		melden(Ereignis{Schritt: s, Anteil: anteil, Text: fmt.Sprintf(f, x...)})
	}
	if !SDKGueltig(a.SDK) {
		if a.iOS() {
			return "", errors.New("iOS SDK missing")
		}
		return "", errors.New("tvOS SDK missing")
	}
	// Signierung vor dem stundenlangen Kompilieren prüfen, nicht erst beim Packen
	if a.Profil == "" {
		return "", errors.New("provisioning profile missing")
	}
	if pr, err := ProfilLesen(a.Profil); err != nil {
		return "", fmt.Errorf("provisioning profile: %v", err)
	} else if a.iOS() && !pr.IOS {
		return "", errors.New("provisioning profile is not for iOS")
	} else if !a.iOS() && !pr.TVOS {
		return "", errors.New("provisioning profile is not for tvOS")
	}
	if a.P12 == "" {
		return "", errors.New("certificate (.p12) missing")
	}
	if _, err := os.Stat(a.P12); err != nil {
		return "", fmt.Errorf("certificate: %v", err)
	}
	if a.Rcodesign == "" {
		return "", errors.New("rcodesign missing")
	}
	if a.Jobs <= 0 {
		a.Jobs = runtime.NumCPU()
	}

	// 0: Spiel lesen
	m(0, 0, "")
	d, err := disc.Oeffnen(a.Spiel)
	if err != nil {
		return "", err
	}
	id, name := d.ID, NameAusDatei(a.Spiel, d.Name)
	dol, err := d.MainDol()
	if err != nil {
		d.Schliessen()
		return "", err
	}
	rels := map[string][]byte{}
	var pfade []string // für die Statusseite
	for _, e := range d.Dateien() {
		pfade = append(pfade, e.Pfad)
		if strings.HasSuffix(e.Pfad, ".rel") {
			if rels[e.Pfad], err = d.Lesen(e); err != nil {
				d.Schliessen()
				return "", err
			}
		}
	}
	d.Schliessen()
	kit, _, hinweis, err := seedBausatz(ctx, id, &a)
	if err != nil {
		return "", err
	}
	if hinweis != "" {
		hinweis = " · " + hinweis
	}
	m(0, 1, "%s · %s · seed %s%s", id, name, kit.Seed, hinweis)

	arbeit := filepath.Join(Datenordner(), "arbeit", id)
	os.MkdirAll(arbeit, 0o755)

	// 1: Code suchen
	m(1, 0, "")
	erg, err := analyse.Analysieren(dol, rels, analyse.Bekannt[id])
	if err != nil {
		return "", err
	}
	aufz := filepath.Join(arbeit, "statisch.bin")
	if err := os.WriteFile(aufz, erg.Aufzeichnung, 0o644); err != nil {
		return "", err
	}
	m(1, 1, "%d instructions · %d entry points", erg.Woerter, erg.Einstiege)

	// 2: Übersetzen
	if err := ctx.Err(); err != nil {
		return "", err
	}
	m(2, 0, "")
	gen := filepath.Join(arbeit, "gen")
	genArgs := []string{id, gen, aufz}
	if kit.GenOpt {
		genArgs = append([]string{"--opt"}, genArgs...)
	}
	cmd := exec.CommandContext(ctx, filepath.Join(ProgrammOrdner(), exe("weecomp-gen")), genArgs...)
	cmd.Dir = kit.Ordner // InterpInline.namen
	versteckt(cmd)
	out, err := cmd.CombinedOutput()
	if err != nil {
		return "", fmt.Errorf("translate: %v %s", err, letzteZeile(out))
	}
	if kit.Vertexformate != "" {
		if _, err := gxFormateSchreiben(kit.Vertexformate, filepath.Join(gen, "gx_formate.cpp")); err != nil {
			return "", err
		}
	}
	quellen, _ := filepath.Glob(filepath.Join(gen, "*.cpp"))
	sort.Strings(quellen)
	m(2, 1, "%s", zeileMit(out, "blocks"))

	// 3: Kompilieren (parallel, unveränderte Dateien überspringen)
	obj := filepath.Join(arbeit, "obj")
	os.MkdirAll(obj, 0o755)
	flags := kit.ersetzen(kit.Compile, a.SDK)
	// Cache-Schlüssel: Quelle + Befehle + Profil (sonst passen Objekte nach einem Profilwechsel nicht zum Bausatz)
	befehle := sha256.Sum256([]byte(strings.Join(flags, "\x00") + dateiHash(kit.Profil) + kit.ID))
	befehlsHash := hex.EncodeToString(befehle[:8])
	var fertig atomic.Int64
	var ersterFehler error
	var fmu sync.Mutex
	arbeiten := make(chan string)
	var wg sync.WaitGroup
	start := time.Now()
	// Helfer im LAN (anderer PC mit eingeschaltetem „Share computing power“, gleiche clang-Hauptversion)
	var helfer []HelferInfo
	fremdKerne := 0
	if v := clangHauptversion(a.Clang); v > 0 {
		for _, h := range HelferSuchen(ctx) {
			if h.Clang == v {
				helfer = append(helfer, h)
				fremdKerne += h.Kerne
			}
		}
	}
	profilHash := ""
	if kit.Profil != "" {
		profilHash = dateiHash(kit.Profil)
	}
	zusatz := ""
	if fremdKerne > 0 {
		zusatz = fmt.Sprintf(" · +%d cores", fremdKerne)
	}
	// eine Datei kompilieren, lokal (h == nil) oder beim Helfer; false = Helfer nicht mehr verwenden
	kompilieren := func(q string, h *HelferInfo) bool {
		o := filepath.Join(obj, strings.TrimSuffix(filepath.Base(q), ".cpp")+".o")
		hs := dateiHash(q) + "-" + befehlsHash
		if alt, _ := os.ReadFile(o + ".hash"); string(alt) == hs {
			if _, err := os.Stat(o); err == nil {
				n := fertig.Add(1)
				m(3, float64(n)/float64(len(quellen)), "%d / %d%s", n, len(quellen), zusatz)
				return true
			}
		}
		weiter := true
		var err error
		var out []byte
		if h != nil {
			// Fehler beim Helfer (Netz, abgeschaltet, Compilerfehler): diese Datei lokal
			if err = fernKompilieren(ctx, *h, a.Clang, flags, kit.Profil, profilHash, q, o); err != nil && ctx.Err() == nil {
				weiter = false
				h = nil
			}
		}
		if h == nil {
			c := exec.CommandContext(ctx, a.Clang, append(append([]string{}, flags...), "-c", q, "-o", o)...)
			versteckt(c)
			out, err = c.CombinedOutput()
		}
		if err != nil {
			fmu.Lock()
			if ersterFehler == nil {
				ersterFehler = fmt.Errorf("%s: %v %s", filepath.Base(q), err, letzteZeile(out))
			}
			fmu.Unlock()
			return weiter
		}
		os.WriteFile(o+".hash", []byte(hs), 0o644)
		n := fertig.Add(1)
		rest := time.Duration(float64(time.Since(start)) / float64(n) * float64(int64(len(quellen))-n))
		m(3, float64(n)/float64(len(quellen)), "%d / %d · %s left%s", n, len(quellen), dauer(rest), zusatz)
		return weiter
	}
	for j := 0; j < a.Jobs; j++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for q := range arbeiten {
				kompilieren(q, nil)
			}
		}()
	}
	for _, h := range helfer {
		for j := 0; j < h.Kerne; j++ {
			wg.Add(1)
			go func() {
				defer wg.Done()
				for q := range arbeiten {
					if !kompilieren(q, &h) {
						return
					}
				}
			}()
		}
	}
	for _, q := range quellen {
		if ctx.Err() != nil || ersterFehler != nil {
			break
		}
		arbeiten <- q
	}
	close(arbeiten)
	wg.Wait()
	if err := ctx.Err(); err != nil {
		return "", err
	}
	if ersterFehler != nil {
		return "", ersterFehler
	}

	// 4: Linken
	m(4, 0, "")
	bin := filepath.Join(arbeit, "WeeComp")
	args := kit.ersetzen(kit.Link, a.SDK)
	args = append(args, "-o", bin)
	for _, q := range quellen {
		args = append(args, filepath.Join(obj, strings.TrimSuffix(filepath.Base(q), ".cpp")+".o"))
	}
	args = append(args, kit.ersetzen(kit.Eingaben, a.SDK)...)
	// lange Befehlszeilen (Windows: 32 KB) über eine Antwortdatei
	rsp := filepath.Join(arbeit, "link.rsp")
	var sb strings.Builder
	for _, x := range args {
		sb.WriteString(`"` + strings.ReplaceAll(filepath.ToSlash(x), `"`, `\"`) + `"` + "\n")
	}
	os.WriteFile(rsp, []byte(sb.String()), 0o644)
	c := exec.CommandContext(ctx, a.Clang, "@"+rsp)
	versteckt(c)
	if out, err := c.CombinedOutput(); err != nil {
		return "", fmt.Errorf("link: %v %s", err, letzteZeile(out))
	}
	st, _ := os.Stat(bin)
	m(4, 1, "%d MB", st.Size()>>20)

	// 5: Symbol aus dem Cover
	m(5, 0, "")
	var bilder map[string]image.Image
	var startbild image.Image
	if cov, err := CoverLaden(ctx, id); err == nil {
		vorn := symbol.MitWeeComp(symbol.Vorderseite(cov))
		if a.iOS() {
			bilder = symbol.IOSBilder(vorn)
		} else {
			bilder = symbol.Bilder(vorn)
		}
		startbild = symbol.Startbild(vorn)
		m(5, 1, "GameTDB")
	} else {
		m(5, 1, "no cover")
	}

	// 6: Packen und signieren
	m(6, 0, "")
	ipa, err = packen(ctx, a, kit, id, name, bin, bilder, startbild, func(f float64, t string) { m(6, f, "%s", t) })
	if err != nil {
		return "", err
	}
	// Statusseite neben der IPA (Fehler hier lassen den Bau nicht scheitern)
	statusseite.Schreiben(strings.TrimSuffix(ipa, ".ipa")+".md", name, id, pfade)
	melden(Ereignis{Schritt: 6, Anteil: 1, Fertig: true, IPA: ipa, Text: filepath.Base(ipa)})
	return ipa, nil
}

func packen(ctx context.Context, a Auftrag, kit *Bausatz, id, name, bin string, bilder map[string]image.Image,
	startbild image.Image, m func(float64, string)) (string, error) {
	tmp, err := os.MkdirTemp(filepath.Join(Datenordner(), "arbeit"), "app-")
	if err != nil {
		return "", err
	}
	defer os.RemoveAll(tmp)
	app := filepath.Join(tmp, "Payload", "WeeComp.app")
	os.MkdirAll(app, 0o755)
	if err := dateiKopieren(bin, filepath.Join(app, "WeeComp"), 0o755); err != nil {
		return "", err
	}
	if err := kopieren(filepath.Join(kit.Ordner, "Sys"), filepath.Join(app, "Sys")); err != nil {
		return "", err
	}

	// Profil → Team, Bundle-ID, Berechtigungen
	prof, err := ProfilLesen(a.Profil)
	if err != nil {
		return "", err
	}
	bid := prof.BundleID(id)
	ent := prof.Entitlements
	ent["application-identifier"] = prof.Team + "." + bid
	dateiKopieren(a.Profil, filepath.Join(app, "embedded.mobileprovision"), 0o644)
	if a.Miis != "" {
		if err := MiiDatenbankPruefen(a.Miis); err != nil {
			return "", err
		}
		if err := dateiKopieren(a.Miis, filepath.Join(app, "miis.dat"), 0o644); err != nil {
			return "", err
		}
	}
	if kit.Pipelines != "" {
		if err := dateiKopieren(kit.Pipelines, filepath.Join(app, id+".uidcache"), 0o644); err != nil {
			return "", err
		}
	}

	var info map[string]any
	vorlage, _ := os.ReadFile(filepath.Join(kit.Ordner, "Info.plist"))
	if _, err := plist.Unmarshal(vorlage, &info); err != nil {
		return "", err
	}
	info["CFBundleIdentifier"] = bid
	info["CFBundleDisplayName"] = anzeigename(name)
	info["CFBundleVersion"] = time.Now().Format("200601021504")
	if a.iOS() {
		info["DTPlatformName"] = "iphoneos"
		info["DTSDKName"] = "iphoneos27.2"
	} else {
		info["DTPlatformName"] = "appletvos"
		info["DTSDKName"] = "appletvos27.2"
	}
	info["DTPlatformVersion"] = "27.2"
	info["UILaunchScreen"] = map[string]any{}
	info["UIUserInterfaceStyle"] = "Dark"
	info["WRSteuerung"] = a.Steuerung
	info["WRSeed"] = kit.Seed
	info["WRBausatz"] = kit.ID
	if len(kit.Umgebung) > 0 {
		info["WRUmgebung"] = kit.Umgebung
	}
	if bilder != nil && a.iOS() {
		// iPhone/iPad: lose App-Symbole statt eines Assets.car
		for n, b := range bilder {
			if f, err := os.Create(filepath.Join(app, n)); err == nil {
				png.Encode(f, b)
				f.Close()
			}
		}
		info["CFBundleIcons"] = map[string]any{"CFBundlePrimaryIcon": map[string]any{
			"CFBundleIconFiles": []string{"AppIcon60x60"}}}
		info["CFBundleIcons~ipad"] = map[string]any{"CFBundlePrimaryIcon": map[string]any{
			"CFBundleIconFiles": []string{"AppIcon60x60", "AppIcon76x76", "AppIcon83.5x83.5"}}}
	} else if bilder != nil {
		v, err := os.ReadFile(filepath.Join(kit.Ordner, "vorlage.car"))
		if err == nil {
			if c, err := car.Ersetzen(v, bilder); err == nil {
				os.WriteFile(filepath.Join(app, "Assets.car"), c, 0o644)
				info["CFBundleIcons"] = map[string]any{"CFBundlePrimaryIcon": "App Icon"}
				info["TVTopShelfImage"] = map[string]any{"TVTopShelfPrimaryImage": "Top Shelf Image",
					"TVTopShelfPrimaryImageWide": "Top Shelf Image Wide"}
			}
		}
	}
	if startbild != nil {
		f, _ := os.Create(filepath.Join(app, "cover.png"))
		png.Encode(f, startbild)
		f.Close()
	}
	pl, _ := plist.MarshalIndent(info, plist.XMLFormat, "  ")
	os.WriteFile(filepath.Join(app, "Info.plist"), pl, 0o644)
	if a.MitSpiel {
		m(0.1, "Copying game")
		ext := strings.ToLower(filepath.Ext(a.Spiel))
		if err := dateiKopieren(a.Spiel, filepath.Join(app, "spiel"+ext), 0o644); err != nil {
			return "", err
		}
	}

	m(0.3, "Signing")
	entp, _ := plist.MarshalIndent(ent, plist.XMLFormat, "  ")
	entDatei := filepath.Join(tmp, "ent.plist")
	os.WriteFile(entDatei, entp, 0o644)
	args := []string{"sign", "--entitlements-xml-file", entDatei}
	if strings.HasSuffix(a.P12, ".pem") { // aus WeeComps Zertifikatsanfrage
		args = append(args, "--pem-file", a.P12)
	} else if a.P12 != "" {
		args = append(args, "--p12-file", a.P12, "--p12-password", a.P12Pass)
	}
	args = append(args, app)
	c := exec.CommandContext(ctx, a.Rcodesign, args...)
	versteckt(c)
	if out, err := c.CombinedOutput(); err != nil {
		return "", fmt.Errorf("sign: %v %s", err, letzteZeile(out))
	}

	m(0.5, "Writing IPA")
	os.MkdirAll(a.Ausgabe, 0o755)
	ipa := filepath.Join(a.Ausgabe, dateiname(name)+".ipa")
	if a.iOS() {
		ipa = filepath.Join(a.Ausgabe, dateiname(name)+" iPad.ipa")
	}
	if err := zipSchreiben(filepath.Join(tmp, "Payload"), ipa, func(f float64) { m(0.5+0.5*f, "Writing IPA") }); err != nil {
		return "", err
	}
	return ipa, nil
}

func zipSchreiben(payload, ziel string, fortschritt func(float64)) error {
	var gesamt, bisher int64
	filepath.Walk(payload, func(p string, i os.FileInfo, err error) error {
		if err == nil && !i.IsDir() {
			gesamt += i.Size()
		}
		return nil
	})
	f, err := os.Create(ziel + ".tmp")
	if err != nil {
		return err
	}
	z := zip.NewWriter(f)
	err = filepath.Walk(payload, func(p string, i os.FileInfo, err error) error {
		if err != nil || i.IsDir() {
			return err
		}
		rel, _ := filepath.Rel(filepath.Dir(payload), p)
		h, _ := zip.FileInfoHeader(i)
		h.Name = filepath.ToSlash(rel)
		h.Method = zip.Deflate
		if strings.HasPrefix(filepath.Base(p), "spiel.") {
			h.Method = zip.Store
		}
		w, err := z.CreateHeader(h)
		if err != nil {
			return err
		}
		r, err := os.Open(p)
		if err != nil {
			return err
		}
		defer r.Close()
		n, err := io.Copy(w, r)
		bisher += n
		if gesamt > 0 {
			fortschritt(float64(bisher) / float64(gesamt))
		}
		return err
	})
	if err == nil {
		err = z.Close()
	}
	f.Close()
	if err != nil {
		os.Remove(ziel + ".tmp")
		return err
	}
	os.Remove(ziel)
	return os.Rename(ziel+".tmp", ziel)
}

func dateiHash(p string) string {
	f, err := os.Open(p)
	if err != nil {
		return ""
	}
	defer f.Close()
	h := sha256.New()
	io.Copy(h, f)
	return hex.EncodeToString(h.Sum(nil))
}

func letzteZeile(b []byte) string {
	z := strings.Split(strings.TrimSpace(string(b)), "\n")
	if len(z) == 0 {
		return ""
	}
	return z[len(z)-1]
}

func zeileMit(b []byte, s string) string {
	for _, z := range strings.Split(string(b), "\n") {
		if strings.Contains(z, s) {
			return strings.TrimSpace(z)
		}
	}
	return ""
}

func dauer(d time.Duration) string {
	if d < time.Minute {
		return "< 1 min"
	}
	if d < time.Hour {
		return fmt.Sprintf("%d min", int(d.Minutes()))
	}
	return fmt.Sprintf("%d h %02d min", int(d.Hours()), int(d.Minutes())%60)
}

// NameAusDatei: „Mario Kart Wii (Europe) (En,Fr).rvz“ → „Mario Kart Wii“, sonst Name aus dem Disc-Kopf
func NameAusDatei(pfad, ersatz string) string {
	n := strings.TrimSuffix(filepath.Base(pfad), filepath.Ext(pfad))
	if i := strings.Index(n, " ("); i > 0 {
		n = n[:i]
	}
	n = strings.ReplaceAll(n, " - ", " ")
	if n = strings.TrimSpace(n); n == "" || n == strings.ToUpper(n) && len(n) <= 6 {
		return ersatz
	}
	return n
}

// anzeigename: „MarioKartWii“ aus dem Disc-Kopf bleibt so; Großbuchstaben-Namen werden nicht verändert
func anzeigename(n string) string {
	if n == "" {
		return "WeeComp"
	}
	return n
}

func dateiname(n string) string {
	r := strings.NewReplacer("/", "-", "\\", "-", ":", "-", "*", "", "?", "", "\"", "", "<", "", ">", "", "|", "")
	return strings.TrimSpace(r.Replace(n))
}

// MiiDatenbankPruefen: RFL_DB.dat einer Wii oder aus Dolphin (Wii/shared2/menu/FaceLib/RFL_DB.dat)
func MiiDatenbankPruefen(pfad string) error {
	f, err := os.Open(pfad)
	if err != nil {
		return err
	}
	defer f.Close()
	st, err := f.Stat()
	if err != nil {
		return err
	}
	kopf := make([]byte, 4)
	if _, err := io.ReadFull(f, kopf); err != nil || string(kopf) != "RNOD" || st.Size() < 4+100*0x4A {
		return errors.New("not a Mii database (RFL_DB.dat)")
	}
	return nil
}
