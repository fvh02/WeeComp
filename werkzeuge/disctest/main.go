package main

import (
	"fmt"
	"os"
	"strings"

	"weecomp/intern/disc"
)

func main() {
	a, err := disc.Oeffnen(os.Args[1])
	if err != nil {
		fmt.Println("Fehler:", err)
		os.Exit(1)
	}
	defer a.Schliessen()
	fmt.Println(a.ID, a.Name, len(a.Dateien()), "Dateien")
	d, err := a.MainDol()
	fmt.Println("main.dol", len(d), err)
	if len(os.Args) > 2 {
		os.WriteFile(os.Args[2]+"/main.dol", d, 0o644)
	}
	for _, e := range a.Dateien() {
		if strings.HasSuffix(e.Pfad, ".rel") {
			b, err := a.Lesen(e)
			fmt.Println(e.Pfad, len(b), err)
			if len(os.Args) > 2 {
				os.WriteFile(os.Args[2]+"/"+strings.ReplaceAll(e.Pfad, "/", "_"), b, 0o644)
			}
		}
	}
}
