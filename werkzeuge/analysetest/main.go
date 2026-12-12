package main

import (
	"fmt"
	"os"
	"strings"

	"weecomp/intern/analyse"
	"weecomp/intern/disc"
)

func main() {
	a, err := disc.Oeffnen(os.Args[1])
	if err != nil {
		panic(err)
	}
	dol, _ := a.MainDol()
	rels := map[string][]byte{}
	for _, e := range a.Dateien() {
		if strings.HasSuffix(e.Pfad, ".rel") {
			rels[e.Pfad], _ = a.Lesen(e)
		}
	}
	r, err := analyse.Analysieren(dol, rels, analyse.Bekannt[a.ID])
	if err != nil {
		panic(err)
	}
	for _, m := range r.Meldungen {
		fmt.Println(m)
	}
	fmt.Println(r.Woerter, "Wörter", r.Einstiege, "Einstiege")
	os.WriteFile(os.Args[2], r.Aufzeichnung, 0o644)
}
