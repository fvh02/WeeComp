package main

import (
	"encoding/hex"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"sync"

	"weecomp/intern/bau"
	"weecomp/intern/disc"
)

type Spiel struct {
	Pfad    string `json:"pfad"`
	ID      string `json:"id"`
	Name    string `json:"name"`
	Groesse int64  `json:"groesse"`
	IPA     string `json:"ipa,omitempty"`
	IPAIOS  string `json:"ipaIOS,omitempty"`
}

type Einstellungen struct {
	SDK        string            `json:"sdk"`
	Clang      string            `json:"clang"`
	Profil     string            `json:"profil"`
	SDKIOS     string            `json:"sdkIOS,omitempty"`    // iPhoneOS.sdk
	ProfilIOS  string            `json:"profilIOS,omitempty"` // Entwicklungsprofil für iPhone und iPad
	P12        string            `json:"p12"`
	P12Pass    string            `json:"p12pass"`
	Ausgabe    string            `json:"ausgabe"`
	Jobs       int               `json:"jobs"`
	Spiele     []Spiel           `json:"spiele"`
	Steuerung  map[string]string `json:"steuerung"` // Spiel-ID → gc | wiimote | seitlich
	Seeds      map[string]string `json:"seeds"`     // Spiel-ID → gewünschter Seed (leer = empfohlen)
	MitSpiel   bool              `json:"mitSpiel"`
	Schluessel string            `json:"schluessel,omitempty"` // Disc-Schlüssel (hex), nur für ISO/WBFS
	Miis       string            `json:"miis,omitempty"`       // RFL_DB.dat des Nutzers, kommt in jede IPA
	Helfen     bool              `json:"helfen,omitempty"`     // für andere PCs im LAN mitkompilieren
}

var (
	einst   Einstellungen
	einstMu sync.Mutex
)

func einstPfad() string { return filepath.Join(bau.Datenordner(), "einstellungen.json") }

func einstLaden() {
	einstMu.Lock()
	defer einstMu.Unlock()
	einst = Einstellungen{MitSpiel: true, Steuerung: map[string]string{}}
	if d, err := os.ReadFile(einstPfad()); err == nil {
		json.Unmarshal(d, &einst)
	}
	if einst.Seeds == nil {
		einst.Seeds = map[string]string{}
	}
	if einst.Steuerung == nil {
		einst.Steuerung = map[string]string{}
	}
	schluesselSetzen(einst.Schluessel)
	if einst.Ausgabe == "" {
		h, _ := os.UserHomeDir()
		einst.Ausgabe = filepath.Join(h, "WeeComp")
	}
}

func einstSpeichern() {
	d, _ := json.MarshalIndent(einst, "", "  ")
	os.WriteFile(einstPfad(), d, 0o600)
}

// schluesselSetzen: 32 Hex-Zeichen → Disc-Schlüssel; sonst leer
func schluesselSetzen(h string) bool {
	k, err := hex.DecodeString(h)
	if err != nil || len(k) != 16 {
		disc.Schluessel[0] = nil
		return h == ""
	}
	disc.Schluessel[0] = k
	return true
}

// helfenSetzen: Helfer starten oder stoppen; Fehler (Port belegt, kein clang) schaltet aus
func helfenSetzen(an bool) error {
	clang := ""
	if an {
		if clang = einst.Clang; clang == "" {
			clang = bau.ClangSuchen()
		}
		if clang == "" {
			bau.HelferAn("")
			return errors.New("clang missing")
		}
	}
	return bau.HelferAn(clang)
}
