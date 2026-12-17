// WeeComp: Wii-Spiele statisch übersetzen und als Apple-TV-App bauen.
package main

import (
	"context"
	"embed"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"

	"weecomp/intern/bau"
	"weecomp/intern/seed"
)

var version = "dev"

//go:embed seeds/*.json
var seedDateien embed.FS

func init() {
	seed.Dateien, _ = fs.Sub(seedDateien, "seeds")
	// zuletzt von GitHub geladene Seeds
	if c := filepath.Join(bau.Datenordner(), "seeds"); fileExists(filepath.Join(c, "index.json")) {
		seed.Cache = c
	}
}

func fileExists(p string) bool {
	_, err := os.Stat(p)
	return err == nil
}

func main() {
	einstLaden()
	appleLaden()
	// Seed anlegen: weecomp --seed-speichern <datei.json> [ordner] → <ordner>/<hash>.json
	if len(os.Args) >= 3 && os.Args[1] == "--seed-speichern" {
		ordner := "seeds"
		if len(os.Args) > 3 {
			ordner = os.Args[3]
		}
		h, err := seed.Speichern(os.Args[2], ordner)
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		fmt.Println(h)
		return
	}
	// Befehlszeile: weecomp --bauen <spiel> [gc|wiimote|seitlich|echt] [--seed <hash>] [--ios]
	if len(os.Args) >= 3 && os.Args[1] == "--bauen" {
		os.Exit(befehlszeile(os.Args[2:]))
	}
	url, err := serverStarten()
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	if len(os.Args) > 1 && os.Args[1] == "--nur-server" {
		fmt.Println(url)
		select {}
	}
	fensterOeffnen(url)
}

func befehlszeile(args []string) int {
	st, wunsch := "", "" // leer: aus dem Seed
	plattform := ""      // --ios: iPhone und iPad
	for i := 1; i < len(args); i++ {
		if args[i] == "--ios" {
			plattform = "ios"
		} else if args[i] == "--seed" && i+1 < len(args) {
			wunsch = args[i+1]
			i++
		} else {
			st = args[i]
		}
	}
	e := einst
	clang := e.Clang
	if clang == "" {
		clang = bau.ClangSuchen()
	}
	sdk, profil := e.SDK, e.Profil
	if plattform == "ios" {
		sdk, profil = e.SDKIOS, e.ProfilIOS
	}
	a := bau.Auftrag{Spiel: args[0], Ausgabe: e.Ausgabe, SDK: sdk, Clang: clang, Rcodesign: bau.RcodesignSuchen(),
		Profil: profil, P12: e.P12, P12Pass: e.P12Pass, Steuerung: st, Seed: wunsch, MitSpiel: e.MitSpiel, Jobs: e.Jobs,
		Miis: e.Miis, Plattform: plattform}
	letzter := -1
	ipa, err := bau.Ausfuehren(context.Background(), a, func(ev bau.Ereignis) {
		if ev.Schritt != letzter || ev.Anteil >= 1 {
			fmt.Printf("[%s] %s\n", bau.Schritte[ev.Schritt], ev.Text)
			letzter = ev.Schritt
		}
	})
	if err != nil {
		fmt.Fprintln(os.Stderr, "Error:", err)
		return 1
	}
	fmt.Println(ipa)
	return 0
}
