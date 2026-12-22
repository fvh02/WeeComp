package main

import (
	"bytes"
	"context"
	"crypto/rand"
	"embed"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"image"
	"image/png"
	"io/fs"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"weecomp/intern/seed"

	"github.com/sqweek/dialog"
	"golang.org/x/image/draw"

	"weecomp/intern/bau"
	"weecomp/intern/symbol"
)

//go:embed ui
var uiDateien embed.FS

// Ereignisse an alle offenen Oberflächen (Server-Sent Events)
type verteiler struct {
	mu     sync.Mutex
	hoerer map[chan []byte]bool
}

var events = &verteiler{hoerer: map[chan []byte]bool{}}

func (v *verteiler) senden(art string, daten any) {
	d, _ := json.Marshal(map[string]any{"art": art, "daten": daten})
	v.mu.Lock()
	defer v.mu.Unlock()
	for c := range v.hoerer {
		select {
		case c <- d:
		default:
		}
	}
}

// laufender Auftrag
var (
	auftragMu    sync.Mutex
	auftragStop  context.CancelFunc
	auftragSpiel string
	auftragPlattform string
	letzte       []bau.Ereignis
	ladenLaeuft  = map[string]float64{}
)

func werkzeugZustand() map[string]any {
	einstMu.Lock()
	e := einst
	einstMu.Unlock()
	z := map[string]any{}
	clang := e.Clang
	if clang == "" {
		clang = bau.ClangSuchen()
	}
	z["clang"] = clang
	z["rcodesign"] = bau.RcodesignSuchen()
	sdk := ""
	if bau.SDKGueltig(e.SDK) {
		sdk = e.SDK
	}
	z["sdk"] = sdk
	if p, err := bau.ProfilLesen(e.Profil); err == nil {
		z["profil"] = map[string]any{"name": p.Name, "appid": p.AppID, "team": p.Team, "tvos": p.TVOS, "pfad": e.Profil}
	}
	z["sdkIOS"] = ""
	if bau.SDKGueltig(e.SDKIOS) {
		z["sdkIOS"] = e.SDKIOS
	}
	if p, err := bau.ProfilLesen(e.ProfilIOS); err == nil {
		z["profilIOS"] = map[string]any{"name": p.Name, "appid": p.AppID, "pfad": e.ProfilIOS}
	}
	_, err0 := bau.BausatzLaden("bausatz-ios")
	_, err1 := bau.BausatzLaden("bausatz-ios-lto")
	z["bausatzIOS"] = err0 == nil || err1 == nil
	z["p12"] = e.P12
	z["miis"] = e.Miis
	_, err := bau.BausatzLaden("bausatz")
	z["bausatz"] = err == nil
	z["laden"] = ladenLaeuft
	for k, v := range appleZustand() {
		z[k] = v
	}
	return z
}

func serverStarten() (string, error) {
	// Seeds von GitHub holen (Oberfläche liest sie beim nächsten Laden)
	go seed.Aktualisieren(context.Background(), filepath.Join(bau.Datenordner(), "seeds"))
	if einst.Helfen && helfenSetzen(true) != nil {
		einst.Helfen = false
	}
	tok := make([]byte, 16)
	rand.Read(tok)
	token := hex.EncodeToString(tok)
	mux := http.NewServeMux()
	ui, _ := fs.Sub(uiDateien, "ui")
	mux.Handle("/", http.FileServer(http.FS(ui)))

	api := func(pfad string, f func(w http.ResponseWriter, r *http.Request)) {
		mux.HandleFunc(pfad, func(w http.ResponseWriter, r *http.Request) {
			if c, err := r.Cookie("t"); err != nil || c.Value != token {
				http.Error(w, "forbidden", 403)
				return
			}
			f(w, r)
		})
	}
	mux.HandleFunc("/start", func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Query().Get("t") != token {
			http.Error(w, "forbidden", 403)
			return
		}
		http.SetCookie(w, &http.Cookie{Name: "t", Value: token, Path: "/", HttpOnly: true, SameSite: http.SameSiteStrictMode})
		ziel := "/"
		if a := r.URL.Query().Get("a"); a != "" {
			ziel += "#" + a
		}
		http.Redirect(w, r, ziel, http.StatusFound)
	})

	api("/api/zustand", func(w http.ResponseWriter, r *http.Request) {
		einstMu.Lock()
		e := einst
		einstMu.Unlock()
		auftragMu.Lock()
		a := map[string]any{"spiel": auftragSpiel, "plattform": auftragPlattform, "ereignisse": letzte}
		auftragMu.Unlock()
		json.NewEncoder(w).Encode(map[string]any{
			"einstellungen": map[string]any{"ausgabe": e.Ausgabe, "jobs": e.Jobs, "mitSpiel": e.MitSpiel,
				"steuerung": e.Steuerung, "seeds": e.Seeds, "kerne": runtime.NumCPU(), "helfen": e.Helfen, "p12pass": e.P12Pass != "", "schluessel": e.Schluessel != ""},
			"seeds":  seedAuswahl(e.Spiele),
			"spiele": e.Spiele, "werkzeuge": werkzeugZustand(), "auftrag": a, "schritte": bau.Schritte})
	})

	api("/api/ereignisse", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/event-stream")
		w.Header().Set("Cache-Control", "no-cache")
		c := make(chan []byte, 64)
		events.mu.Lock()
		events.hoerer[c] = true
		events.mu.Unlock()
		defer func() {
			events.mu.Lock()
			delete(events.hoerer, c)
			events.mu.Unlock()
		}()
		fl := w.(http.Flusher)
		fmt.Fprint(w, ": hallo\n\n")
		fl.Flush()
		for {
			select {
			case <-r.Context().Done():
				return
			case d := <-c:
				fmt.Fprintf(w, "data: %s\n\n", d)
				fl.Flush()
			}
		}
	})

	api("/api/spiel/hinzufuegen", func(w http.ResponseWriter, r *http.Request) {
		pfad, err := dialog.File().Title("Add game").Filter("Wii games", "rvz", "iso", "wbfs", "wia").Load()
		if err != nil {
			w.WriteHeader(204)
			return
		}
		if err := spielHinzufuegen(pfad); err != nil {
			http.Error(w, err.Error(), 400)
			return
		}
		w.WriteHeader(204)
	})

	api("/api/spiel/entfernen", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Pfad string }
		json.NewDecoder(r.Body).Decode(&x)
		einstMu.Lock()
		var neu []Spiel
		for _, s := range einst.Spiele {
			if s.Pfad != x.Pfad {
				neu = append(neu, s)
			}
		}
		einst.Spiele = neu
		einstSpeichern()
		einstMu.Unlock()
		w.WriteHeader(204)
	})

	api("/api/einstellung", func(w http.ResponseWriter, r *http.Request) {
		var x map[string]any
		json.NewDecoder(r.Body).Decode(&x)
		einstMu.Lock()
		for k, v := range x {
			switch k {
			case "jobs":
				if f, ok := v.(float64); ok {
					einst.Jobs = int(f)
				}
			case "mitSpiel":
				einst.MitSpiel, _ = v.(bool)
			case "helfen":
				an, _ := v.(bool)
				if err := helfenSetzen(an); err != nil {
					einstMu.Unlock()
					http.Error(w, err.Error(), 400)
					return
				}
				einst.Helfen = an
			case "p12pass":
				einst.P12Pass, _ = v.(string)
			case "miis":
				if t, _ := v.(string); t == "" {
					einst.Miis = ""
				}
			case "schluessel":
				t, _ := v.(string)
				t = strings.ToLower(strings.Join(strings.Fields(t), ""))
				if schluesselSetzen(t) {
					einst.Schluessel = t
				} else {
					einstMu.Unlock()
					http.Error(w, "invalid key", 400)
					return
				}
			case "seeds":
				if m, ok := v.(map[string]any); ok {
					for id, s := range m {
						t, _ := s.(string)
						if t = strings.ToLower(strings.TrimSpace(t)); t == "" {
							delete(einst.Seeds, id)
						} else {
							einst.Seeds[id] = t
						}
					}
				}
			case "steuerung":
				if m, ok := v.(map[string]any); ok {
					for id, s := range m {
						einst.Steuerung[id], _ = s.(string)
					}
				}
			}
		}
		einstSpeichern()
		einstMu.Unlock()
		w.WriteHeader(204)
	})

	api("/api/waehlen", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Was string }
		json.NewDecoder(r.Body).Decode(&x)
		var pfad string
		var err error
		switch x.Was {
		case "sdk":
			pfad, err = dialog.Directory().Title("tvOS SDK (AppleTVOS.sdk)").Browse()
		case "sdkarchiv":
			pfad, err = dialog.File().Title("tvOS SDK archive").Filter("Archive", "gz", "tgz", "xz", "tar").Load()
		case "sdkios":
			pfad, err = dialog.Directory().Title("iOS SDK (iPhoneOS.sdk)").Browse()
		case "sdkiosarchiv":
			pfad, err = dialog.File().Title("iOS SDK archive").Filter("Archive", "gz", "tgz", "xz", "tar").Load()
		case "profil", "profilios":
			pfad, err = dialog.File().Title("Provisioning profile").Filter("Profile", "mobileprovision").Load()
		case "p12":
			pfad, err = dialog.File().Title("Certificate").Filter("Certificate", "cer", "p12", "pfx").Load()
		case "ausgabe":
			pfad, err = dialog.Directory().Title("Output folder").Browse()
		case "miis":
			pfad, err = dialog.File().Title("Mii database").Filter("Mii database", "dat").Load()
		case "clang":
			pfad, err = dialog.File().Title("clang++").Load()
		}
		if err != nil {
			w.WriteHeader(204)
			return
		}
		if strings.HasPrefix(x.Was, "sdk") {
			ios := strings.HasPrefix(x.Was, "sdkios")
			was := map[bool]string{false: "sdk", true: "sdkios"}[ios]
			go func() {
				ladenLaeuft[was] = 0
				events.senden("werkzeuge", werkzeugZustand())
				p, err := bau.SDKImportieren(pfad, ios)
				delete(ladenLaeuft, was)
				if err != nil {
					events.senden("fehler", "SDK: "+err.Error())
				} else {
					einstMu.Lock()
					if ios {
						einst.SDKIOS = p
					} else {
						einst.SDK = p
					}
					einstSpeichern()
					einstMu.Unlock()
				}
				events.senden("werkzeuge", werkzeugZustand())
			}()
			w.WriteHeader(204)
			return
		}
		einstMu.Lock()
		switch x.Was {
		case "profil":
			einst.Profil = pfad
		case "profilios":
			einst.ProfilIOS = pfad
		case "p12":
			if strings.EqualFold(filepath.Ext(pfad), ".cer") {
				p, err := cerZuPem(pfad)
				if err != nil {
					einstMu.Unlock()
					http.Error(w, err.Error(), 400)
					return
				}
				pfad, einst.P12Pass = p, ""
			}
			einst.P12 = pfad
		case "miis":
			if err := bau.MiiDatenbankPruefen(pfad); err != nil {
				einstMu.Unlock()
				http.Error(w, err.Error(), 400)
				return
			}
			einst.Miis = pfad
		case "ausgabe":
			einst.Ausgabe = pfad
		case "clang":
			einst.Clang = pfad
		}
		einstSpeichern()
		einstMu.Unlock()
		w.WriteHeader(204)
	})

	api("/api/oeffnen", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ URL string }
		json.NewDecoder(r.Body).Decode(&x)
		if !strings.HasPrefix(x.URL, "https://developer.apple.com/") {
			http.Error(w, "forbidden", 403)
			return
		}
		if runtime.GOOS == "windows" {
			exec.Command("rundll32", "url.dll,FileProtocolHandler", x.URL).Start()
		} else {
			exec.Command("xdg-open", x.URL).Start()
		}
		w.WriteHeader(204)
	})

	api("/api/zertifikat/anfrage", func(w http.ResponseWriter, r *http.Request) {
		csr, err := zertifikatAnfrage()
		if err != nil {
			http.Error(w, err.Error(), 500)
			return
		}
		pfad, err := dialog.File().Title("Certificate request").Filter("Certificate request", "certSigningRequest").SetStartFile("WeeComp.certSigningRequest").Save()
		if err != nil {
			w.WriteHeader(204)
			return
		}
		if err := os.WriteFile(pfad, csr, 0o644); err != nil {
			http.Error(w, err.Error(), 500)
			return
		}
		zeigen(pfad)
		w.WriteHeader(204)
	})

	api("/api/laden", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Was string }
		json.NewDecoder(r.Body).Decode(&x)
		if _, laeuft := ladenLaeuft[x.Was]; laeuft {
			w.WriteHeader(204)
			return
		}
		go func() {
			f := func(a float64) {
				ladenLaeuft[x.Was] = a
				events.senden("laden", map[string]any{"was": x.Was, "anteil": a})
			}
			f(0)
			var err error
			if x.Was == "llvm" {
				err = bau.LLVMLaden(context.Background(), f)
			} else {
				err = bau.RcodesignLaden(context.Background(), f)
			}
			delete(ladenLaeuft, x.Was)
			if err != nil {
				events.senden("fehler", err.Error())
			}
			events.senden("werkzeuge", werkzeugZustand())
		}()
		w.WriteHeader(204)
	})

	api("/api/bauen", func(w http.ResponseWriter, r *http.Request) {
		var x struct {
			Pfad      string
			Steuerung string
			Plattform string
		}
		json.NewDecoder(r.Body).Decode(&x)
		if err := bauenStarten(x.Pfad, x.Steuerung, x.Plattform); err != nil {
			http.Error(w, err.Error(), 409)
			return
		}
		w.WriteHeader(204)
	})

	api("/api/abbrechen", func(w http.ResponseWriter, r *http.Request) {
		auftragMu.Lock()
		if auftragStop != nil {
			auftragStop()
		}
		auftragMu.Unlock()
		w.WriteHeader(204)
	})

	api("/api/zeigen", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Pfad string }
		json.NewDecoder(r.Body).Decode(&x)
		zeigen(x.Pfad)
		w.WriteHeader(204)
	})

	appleRouten(api)

	api("/cover/", func(w http.ResponseWriter, r *http.Request) {
		id := strings.TrimSuffix(strings.TrimPrefix(r.URL.Path, "/cover/"), ".png")
		img, err := bau.CoverLaden(r.Context(), id)
		if err != nil {
			http.NotFound(w, r)
			return
		}
		vorn := symbol.MitWeeComp(symbol.Vorderseite(img))
		b := vorn.Bounds()
		h := 480
		z := image.NewNRGBA(image.Rect(0, 0, h*b.Dx()/b.Dy(), h))
		draw.CatmullRom.Scale(z, z.Bounds(), vorn, b, draw.Src, nil)
		var buf bytes.Buffer
		png.Encode(&buf, z)
		w.Header().Set("Content-Type", "image/png")
		w.Header().Set("Cache-Control", "max-age=86400")
		w.Write(buf.Bytes())
	})

	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return "", err
	}
	go http.Serve(l, mux)
	return fmt.Sprintf("http://%s/start?t=%s", l.Addr(), token), nil
}

func spielHinzufuegen(pfad string) error {
	info, err := bau.SpielInfo(pfad)
	if err != nil {
		return err
	}
	einstMu.Lock()
	defer einstMu.Unlock()
	for _, s := range einst.Spiele {
		if s.Pfad == pfad {
			return nil
		}
	}
	einst.Spiele = append(einst.Spiele, Spiel{Pfad: pfad, ID: info.ID, Name: bau.NameAusDatei(pfad, info.Name), Groesse: info.Groesse})
	if _, ok := einst.Steuerung[info.ID]; !ok {
		einst.Steuerung[info.ID] = "gc"
		if _, sd, err := seed.Waehlen(info.ID, "", ""); err == nil && sd.Steuerung != "" {
			einst.Steuerung[info.ID] = sd.Steuerung
		}
	}
	einstSpeichern()
	return nil
}

func bauenStarten(pfad, steuerung, plattform string) error {
	auftragMu.Lock()
	defer auftragMu.Unlock()
	if auftragStop != nil {
		return fmt.Errorf("a build is already running")
	}
	einstMu.Lock()
	e := einst
	einstMu.Unlock()
	clang := e.Clang
	if clang == "" {
		clang = bau.ClangSuchen()
	}
	wunsch := ""
	for _, s := range e.Spiele {
		if s.Pfad == pfad {
			wunsch = e.Seeds[s.ID]
			// gewählter Seed gehört zum anderen Gerät: Vorgabe dieses Geräts
			if wunsch != "" && !seed.Verfuegbar(s.ID, seed.PlattformName(plattform), wunsch) {
				wunsch = ""
			}
		}
	}
	sdk, profil := e.SDK, e.Profil
	if plattform == "ios" {
		sdk, profil = e.SDKIOS, e.ProfilIOS
	}
	a := bau.Auftrag{Spiel: pfad, Ausgabe: e.Ausgabe, SDK: sdk, Clang: clang, Rcodesign: bau.RcodesignSuchen(),
		Profil: profil, P12: e.P12, P12Pass: e.P12Pass, Steuerung: steuerung, Seed: wunsch, MitSpiel: e.MitSpiel, Jobs: e.Jobs,
		Miis: e.Miis, Plattform: plattform}
	ctx, stop := context.WithCancel(context.Background())
	auftragStop, auftragSpiel, auftragPlattform, letzte = stop, pfad, plattform, nil
	go func() {
		ipa, err := bau.Ausfuehren(ctx, a, func(ev bau.Ereignis) {
			auftragMu.Lock()
			if len(letzte) == 0 || letzte[len(letzte)-1].Schritt != ev.Schritt {
				letzte = append(letzte, ev)
			} else {
				letzte[len(letzte)-1] = ev
			}
			auftragMu.Unlock()
			events.senden("fortschritt", ev)
		})
		auftragMu.Lock()
		auftragStop = nil
		if err != nil {
			msg := err.Error()
			if ctx.Err() != nil {
				msg = "Abgebrochen"
			}
			ev := bau.Ereignis{Fehler: msg}
			if len(letzte) > 0 {
				ev.Schritt = letzte[len(letzte)-1].Schritt
			}
			letzte = append(letzte, ev)
			events.senden("fortschritt", ev)
		} else {
			einstMu.Lock()
			for i := range einst.Spiele {
				if einst.Spiele[i].Pfad == pfad && plattform == "ios" {
					einst.Spiele[i].IPAIOS = ipa
				} else if einst.Spiele[i].Pfad == pfad {
					einst.Spiele[i].IPA = ipa
				}
			}
			einstSpeichern()
			einstMu.Unlock()
		}
		auftragMu.Unlock()
	}()
	return nil
}

func zeigen(pfad string) {
	switch runtime.GOOS {
	case "windows":
		exec.Command("explorer", "/select,", pfad).Start()
	default:
		if st, err := os.Stat(pfad); err == nil && !st.IsDir() {
			pfad = filepath.Dir(pfad)
		}
		exec.Command("xdg-open", pfad).Start()
	}
}

// seedAuswahl: Spiel-ID → wählbare Seeds (official zuerst; der erste ist die Vorgabe)
func seedAuswahl(spiele []Spiel) map[string][]seed.Eintrag {
	out := map[string][]seed.Eintrag{}
	for _, sp := range spiele {
		out[sp.ID] = seed.Auswahl(sp.ID, "") // die Oberfläche filtert nach Gerät
	}
	return out
}
