// WeeComp: Wii-Spiele statisch übersetzen und als Apple-TV-App bauen.
package main

import (
	"context"
	"fmt"
	"os"

	"weecomp/intern/bau"
)

var version = "dev"

func main() {
	einstLaden()
	appleLaden()
	// Befehlszeile: weecomp --bauen <spiel> [gc|wiimote|seitlich|echt]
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
	st := "gc"
	if len(args) > 1 {
		st = args[1]
	}
	e := einst
	clang := e.Clang
	if clang == "" {
		clang = bau.ClangSuchen()
	}
	a := bau.Auftrag{Spiel: args[0], Ausgabe: e.Ausgabe, SDK: e.SDK, Clang: clang, Rcodesign: bau.RcodesignSuchen(),
		Profil: e.Profil, P12: e.P12, P12Pass: e.P12Pass, Steuerung: st, MitSpiel: e.MitSpiel, Jobs: e.Jobs}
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
