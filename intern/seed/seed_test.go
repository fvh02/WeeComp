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
	mk := Auswahl("RMCP01", "tvos")
	if len(mk) < 2 || mk[0].Kanal != Offiziell || !mk[0].Getestet {
		t.Fatalf("RMCP01: %+v", mk)
	}
	if h, _, err := Waehlen("RMCP01", "", "tvos"); err != nil || h != mk[0].Hash {
		t.Errorf("default: %s %v", h, err)
	}
	if h, _, err := Waehlen("XXXX01", "", "tvos"); err != nil || h != Auswahl("XXXX01", "tvos")[0].Hash {
		t.Errorf("fallback: %s %v", h, err)
	}
	if _, _, err := Waehlen("XXXX01", mk[0].Hash, "tvos"); err == nil {
		t.Error("Mario Kart seed accepted for another game")
	}
	if _, _, err := Waehlen("RMCP01", "000000000000", "tvos"); err == nil {
		t.Error("unknown seed accepted")
	}
}

// Plattform: iPad-Seeds nur für iOS-Bauten, dort vor den allgemeinen; Apple-TV-Bauten sehen sie nicht
func TestPlattform(t *testing.T) {
	d := t.TempDir()
	schreib := func(roh string) string {
		h, _ := Hash([]byte(roh))
		os.WriteFile(d+"/"+h+".json", []byte(roh), 0o644)
		return h
	}
	alle := schreib(`{"name":"alle","getestet":true,"bausatz":{"art":"lto"}}`)
	ios := schreib(`{"name":"ipad","getestet":true,"spiele":["RMCP01"],"plattform":"ios","bausatz":{"art":"lto"}}`)
	tv := schreib(`{"name":"tv","getestet":true,"spiele":["RMCP01"],"plattform":"tvos","bausatz":{"art":"lto"}}`)
	os.WriteFile(d+"/index.json", []byte(`{"official":["`+alle+`","`+ios+`","`+tv+`"],"experimental":[]}`), 0o644)
	Dateien, Cache = os.DirFS(d), ""
	defer func() { Dateien = nil }()
	if h, _, _ := Waehlen("RMCP01", "", "ios"); h != ios {
		t.Errorf("ios default %s, want %s", h, ios)
	}
	if h, _, _ := Waehlen("RMCP01", "", "tvos"); h != tv {
		t.Errorf("tvos default %s, want %s", h, tv)
	}
	if _, _, err := Waehlen("RMCP01", ios, "tvos"); err == nil {
		t.Error("iPad seed accepted for Apple TV")
	}
	if h, _, _ := Waehlen("XXXX01", "", "ios"); h != alle {
		t.Errorf("other game on iPad: %s", h)
	}
	if len(Auswahl("RMCP01", "")) != 3 || !Verfuegbar("RMCP01", "ios", alle) || Verfuegbar("RMCP01", "ios", tv) {
		t.Error("list for all devices / Verfuegbar")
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

// iPad-Stable für Mario Kart: auf iOS die Vorgabe, auf dem Apple TV nicht wählbar
func TestIPadStable(t *testing.T) {
	Dateien, Cache = os.DirFS("../../seeds"), ""
	defer func() { Dateien = nil }()
	if h, s, err := Waehlen("RMCP01", "", "ios"); err != nil || s.Plattform != "ios" || !s.Getestet {
		t.Fatalf("ios default %s %v", h, err)
	}
	if h, s, _ := Waehlen("RMCP01", "", "tvos"); s == nil || s.Plattform == "ios" {
		t.Fatalf("tvos default %s", h)
	}
}
