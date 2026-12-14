// Package statusseite schreibt beim Bauen eine Statusseite je Spiel (wie MarioKartWii.md): eine Tabelle
// mit festen Punkten (Bauen, Aufspielen, Starten …) und den Menüs/Bildschirmen, die aus den
// Oberflächen-Archiven der Disc abgeleitet werden. Vorhandene Seiten werden zusammengeführt: Status und
// von Hand ergänzte Zeilen bleiben erhalten, neue Zeilen kommen als „Untested“ dazu.
package statusseite

import (
	"fmt"
	"os"
	"path"
	"regexp"
	"strings"
)

const (
	Gut        = "🟢 Working"
	Ungetestet = "🟣 Untested"
	legende    = "🟢 Working > 🟡 Working with bugs > 🔵 Work in Progress > 🟣 Untested > 🔴 Not Working"
)

// Ordner mit Oberflächen-Archiven (Layouts, Menüs, HUD)
var uiOrdner = regexp.MustCompile(`(?i)(^|/)(scene/ui|layout\w*|lyt|gui|menus?|frontend|2d)/[^/]+$`)

// Sprach- und Regionsendungen (Title_G, AirH_ENG, msgres04F …)
var sprache = regexp.MustCompile(`(?i)(_(eng|ger|fra|fre|ita|spa|esp|ned|dut|jpn|usa|eur|uk|us|de|fr|it|es|nl|en|[a-z]))$`)

// keine eigenen Bildschirme
var ohne = regexp.MustCompile(`(?i)^(font|msg|button|icon|logo|pal|color|common|cmn|system|bmg|str)`)

// Bekannte Bildschirme je Spiel-ID (erste 3 Zeichen): Oberflächen-Archiv oder Ordner unter ordner[id] →
// lesbarer Name. Unbekannte Namen von der Disc sind meist Kürzel und werden nicht übernommen.
var ordner = map[string]string{"SGV": "Bec/"}

var bekannt = map[string]map[string]string{
	"RMC": { // Mario Kart Wii: Scene/UI
		"Title": "Press A screen", "MenuSingle": "Singleplayer race type screen", "MenuMulti": "Multiplayer race type",
		"MenuOther": "Options and data", "Race": "In race", "Globe": "Online (Wi-Fi)", "Channel": "Mario Kart Channel",
		"Award": "Award ceremony", "Event": "Event screens", "Present": "Unlock screens",
	},
	"RZD": { // Zelda Twilight Princess: res/Layout
		"Title2D": "Title screen", "main2D": "In game (HUD)", "save": "Saving", "opt": "Options", "ring": "Item wheel",
		"item": "Items", "itmInf": "Item info", "clct": "Collection screen", "dmap": "Dungeon map", "fmap": "Field map",
		"insect": "Golden bugs", "fish": "Fishing", "let": "Letters", "skill": "Hidden skills", "playerName": "Name entry",
		"error": "Error screens",
	},
	"SGV": { // Go Vacation: Bec/<Aktivität>
		"AirH": "Air hockey", "BVolley": "Beach volleyball", "Clay": "Clay shooting", "Gallery": "Shooting gallery",
		"Scuba": "Scuba diving", "SkiJ": "Ski jumping", "SkyD": "Skydiving", "SnowB": "Snowboarding",
		"Tennis": "Tennis", "WGun": "Water gun battle",
	},
}

// Für Spiele ohne Eintrag in bekannt
var allgemein = []string{"Title screen", "Main menu", "Options", "In game", "Pause menu"}

// Feste Zeilen am Anfang und Ende jeder Seite
var anfang = []string{"Building IPAs", "Pushing IPAs to AppleTV", "Starting IPAs", "Wrist strap screen"}
var ende = []string{"Saving", "2 players"}

type zeile struct{ funktion, status string }

// Menues leitet die Bildschirme aus den Dateipfaden der Disc ab.
func Menues(id string, pfade []string) []string {
	namen := bekannt[kurz(id)]
	if namen == nil {
		return allgemein
	}
	var roh []string
	gesehen := map[string]bool{}
	for _, p := range pfade {
		if o := ordner[kurz(id)]; o != "" && strings.HasPrefix(p, o) {
			if n, _, ok := strings.Cut(strings.TrimPrefix(p, o), "/"); ok && !gesehen[n] {
				gesehen[n] = true
				roh = append(roh, n)
			}
			continue
		}
		if !uiOrdner.MatchString(p) {
			continue
		}
		n := path.Base(p)
		if i := strings.Index(n, "."); i > 0 {
			n = n[:i]
		}
		n = strings.TrimSuffix(sprache.ReplaceAllString(n, ""), "E3") // E3: Messe-Fassung
		if n == "" || ohne.MatchString(n) || gesehen[n] {
			continue
		}
		gesehen[n] = true
		roh = append(roh, n)
	}
	var aus []string
	doppelt := map[string]bool{}
	for _, n := range roh {
		// Varianten wie „buttonR“ (Revolution-Steuerung) gehören zum Grundnamen
		if strings.HasSuffix(n, "R") && gesehen[strings.TrimSuffix(n, "R")] {
			continue
		}
		n = strings.TrimSuffix(strings.TrimSuffix(n, "Res"), "res")
		t := namen[n]
		if t != "" && !doppelt[t] {
			doppelt[t] = true
			aus = append(aus, t)
		}
		if len(aus) >= 40 {
			break
		}
	}
	return aus
}

func kurz(id string) string {
	if len(id) >= 3 {
		return id[:3]
	}
	return id
}

var tabellenZeile = regexp.MustCompile(`^\|\s*(.+?)\s*\|\s*(.+?)\s*\|\s*$`)

// Seite baut den Markdown-Text; alt ist der bisherige Inhalt (leer, wenn neu).
func Seite(name, id string, pfade []string, alt string) string {
	var bisher []zeile
	status := map[string]string{}
	for _, l := range strings.Split(alt, "\n") {
		m := tabellenZeile.FindStringSubmatch(l)
		if m == nil || m[1] == "Funktion" || m[1] == "Feature" || strings.HasPrefix(m[1], "---") {
			continue
		}
		bisher = append(bisher, zeile{m[1], m[2]})
		status[m[1]] = m[2]
	}
	neu := append(append(append([]string{}, anfang...), Menues(id, pfade)...), ende...)
	zeilen := bisher
	if len(zeilen) == 0 {
		for _, f := range neu {
			zeilen = append(zeilen, zeile{f, Ungetestet})
		}
	} else {
		for _, f := range neu {
			if _, ok := status[f]; !ok {
				zeilen = append(zeilen, zeile{f, Ungetestet})
			}
		}
	}
	for i := range zeilen {
		if zeilen[i].funktion == "Building IPAs" {
			zeilen[i].status = Gut // diese Seite entsteht nach einem erfolgreichen Bau
		}
	}
	var b strings.Builder
	fmt.Fprintf(&b, "# %s – Status\n\n[← Back](../Compatibility.md)\n\n%s\n\n| Feature | Status |\n|---|---|\n", name, legende)
	for _, z := range zeilen {
		fmt.Fprintf(&b, "| %s | %s |\n", z.funktion, z.status)
	}
	return b.String()
}

// Schreiben legt die Seite an oder führt sie mit der vorhandenen zusammen.
func Schreiben(ziel, name, id string, pfade []string) error {
	alt, _ := os.ReadFile(ziel)
	return os.WriteFile(ziel, []byte(Seite(name, id, pfade, string(alt))), 0o644)
}
