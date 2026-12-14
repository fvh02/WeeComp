package seed

import (
	"os"
	"strings"
	"testing"
)

// Alle Seeds im Repo: Dateiname = Hash, Index zeigt auf vorhandene Seeds, jedes Spiel hat eine Auswahl
func TestSeedsImRepo(t *testing.T) {
	Dateien = os.DirFS("../../seeds")
	Cache = ""
	i := indexLesen()
	if len(i[Offiziell]) == 0 || len(i[Experimentell]) == 0 {
		t.Fatal("index needs official and experimental seeds", i)
	}
	for _, h := range Alle() {
		if _, err := lesen(h); err != nil {
			t.Error(err)
		}
	}
	mk := Auswahl("RMCP01")
	if len(mk) < 2 || mk[0].Kanal != Offiziell || !mk[0].Getestet {
		t.Fatalf("RMCP01: %+v", mk)
	}
	if h, _, err := Waehlen("RMCP01", ""); err != nil || h != mk[0].Hash {
		t.Errorf("default: %s %v", h, err)
	}
	if h, _, err := Waehlen("XXXX01", ""); err != nil || h != Auswahl("XXXX01")[0].Hash {
		t.Errorf("fallback: %s %v", h, err)
	}
	if _, _, err := Waehlen("XXXX01", mk[0].Hash); err == nil {
		t.Error("Mario Kart seed accepted for another game")
	}
	if _, _, err := Waehlen("RMCP01", "000000000000"); err == nil {
		t.Error("unknown seed accepted")
	}
}

func TestHashOhneErgebnis(t *testing.T) {
	a, _ := Hash([]byte(`{"name":"x","ergebnis":{"a":1}}`))
	b, _ := Hash([]byte(`{ "ergebnis": {"a": 2}, "name": "x" }`))
	c, _ := Hash([]byte(`{"name":"y"}`))
	if a != b || a == c || len(a) != HashLaenge || strings.ContainsAny(a, "ABCDEF") {
		t.Fatal(a, b, c)
	}
}

// Hilfe zum Anlegen: SEED_QUELLE=datei.json go test -run TestSpeichern ./intern/seed
func TestSpeichern(t *testing.T) {
	q := os.Getenv("SEED_QUELLE")
	if q == "" {
		t.Skip()
	}
	h, err := Speichern(q, "../../seeds")
	if err != nil {
		t.Fatal(err)
	}
	t.Log(h)
}
