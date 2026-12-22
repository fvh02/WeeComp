// dolphinbar-bridge reicht die Wiimotes einer Mayflash DolphinBar (Modus 4) über das Netz an die WeeComp-App
// auf dem Apple TV, iPhone oder iPad weiter – wie werkzeuge/wiibruecke, nur über die DolphinBar statt über
// Bluetooth am Rechner. Protokoll: runtime/tvos/WiimoteNetz.h
//
//	Steuerport 47100:   App → "WBHALLO"          Brücke → "WBLISTE 0 2"  (belegte Plätze)
//	Platz n, 47110 + n: App → "WBAN"             Brücke → "WBJA"         (Ziel für Berichte setzen)
//	                    App → "WBAB"                                      (abmelden)
//	                    Brücke → "WBWEG"                                  (Wiimote getrennt)
//	                    sonst: rohe Berichte (0xA1 … von der Wiimote, 0xA2 … zur Wiimote)
package main

import (
	"bytes"
	"fmt"
	"net"
	"os"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"
)

const (
	steuerport = 47100
	platzport  = 47110
	anzahl     = 4
)

// geraet: eine Wiimote-Schnittstelle der DolphinBar (Berichte ohne das HID-Kopfbyte 0xA1/0xA2)
type geraet interface {
	// Lesen wartet höchstens warte auf einen Bericht; 0 ohne Fehler = nichts gekommen
	Lesen(buf []byte, warte time.Duration) (int, error)
	Schreiben(bericht []byte) error
	Schliessen()
}

// datenGroesse: Länge eines Eingabeberichts nach der Berichts-ID (wiibrew.org/wiki/Wiimote); 0 = unbekannt
func datenGroesse(id byte) int {
	switch id {
	case 0x20:
		return 6
	case 0x22:
		return 4
	case 0x30:
		return 2
	case 0x31:
		return 5
	case 0x32:
		return 10
	case 0x33:
		return 17
	case 0x21, 0x34, 0x35, 0x36, 0x37, 0x3d, 0x3e, 0x3f:
		return 21
	}
	return 0
}

type platz struct {
	nr   int
	pfad string
	g    geraet
	udp  *net.UDPConn
	mu   sync.Mutex
	app  *net.UDPAddr
}

type bruecke struct {
	mu       sync.Mutex
	plaetze  [anzahl]*platz
	suchen   func() []string
	oeffnen  func(string) (geraet, error)
	host     string // Adresse zum Lauschen ("" = alle)
	melden   func(string, ...any)
	gemeldet map[string]bool // Fehler beim Öffnen nur einmal melden
}

func (b *bruecke) belegt() []string {
	b.mu.Lock()
	defer b.mu.Unlock()
	var l []string
	for i, p := range b.plaetze {
		if p != nil {
			l = append(l, strconv.Itoa(i))
		}
	}
	return l
}

// steuerung beantwortet die Frage der App, welche Plätze belegt sind
func (b *bruecke) steuerung(c *net.UDPConn) {
	buf := make([]byte, 64)
	for {
		n, von, err := c.ReadFromUDP(buf)
		if err != nil {
			return
		}
		if string(buf[:n]) == "WBHALLO" {
			c.WriteToUDP([]byte(strings.TrimSpace("WBLISTE "+strings.Join(b.belegt(), " "))), von)
		}
	}
}

// pruefen: angeschlossene Wiimote? Die DolphinBar zeigt immer vier Schnittstellen; leere lehnen das
// Schreiben ab oder antworten nicht auf die Statusabfrage.
func pruefen(g geraet) bool {
	if g.Schreiben([]byte{0x15, 0x00}) != nil {
		return false
	}
	buf := make([]byte, 64)
	ende := time.Now().Add(time.Second)
	for time.Now().Before(ende) {
		n, err := g.Lesen(buf, 300*time.Millisecond)
		if err != nil {
			return false
		}
		if n > 0 {
			return true
		}
	}
	return false
}

// runde: neue Wiimotes an der DolphinBar auf freie Plätze legen
func (b *bruecke) runde() {
	for _, pfad := range b.suchen() {
		b.mu.Lock()
		frei, schon := -1, false
		for i, p := range b.plaetze {
			if p == nil && frei < 0 {
				frei = i
			}
			if p != nil && p.pfad == pfad {
				schon = true
			}
		}
		b.mu.Unlock()
		if schon || frei < 0 {
			continue
		}
		g, err := b.oeffnen(pfad)
		if err != nil {
			if !b.gemeldet[pfad] {
				b.gemeldet[pfad] = true
				b.melden("%s: %v", pfad, err)
			}
			continue
		}
		if !pruefen(g) {
			g.Schliessen()
			continue
		}
		udp, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP(b.host), Port: platzport + frei})
		if err != nil {
			b.melden("Wiimote %d: %v", frei+1, err)
			g.Schliessen()
			continue
		}
		p := &platz{nr: frei, pfad: pfad, g: g, udp: udp}
		b.mu.Lock()
		b.plaetze[frei] = p
		b.mu.Unlock()
		g.Schreiben([]byte{0x11, 0x10 << frei}) // LED zeigt den Platz
		b.melden("Wiimote %d connected (Wii Remote bridge: %s)", frei+1, adresse())
		go b.netz(p)
		go b.wiimote(p)
	}
}

// wiimote: Berichte der Wiimote an die App
func (b *bruecke) wiimote(p *platz) {
	buf := make([]byte, 64)
	for {
		n, err := p.g.Lesen(buf, 2*time.Second)
		if err != nil {
			b.trennen(p)
			return
		}
		if n == 0 {
			continue
		}
		groesse := datenGroesse(buf[0])
		if groesse == 0 || 1+groesse > n {
			continue
		}
		p.mu.Lock()
		app := p.app
		p.mu.Unlock()
		if app != nil {
			p.udp.WriteToUDP(append([]byte{0xa1}, buf[:1+groesse]...), app)
		}
	}
}

// netz: Anmeldung der App und Berichte der App an die Wiimote
func (b *bruecke) netz(p *platz) {
	buf := make([]byte, 64)
	for {
		n, von, err := p.udp.ReadFromUDP(buf)
		if err != nil {
			return
		}
		paket := buf[:n]
		switch {
		case bytes.Equal(paket, []byte("WBAN")):
			p.mu.Lock()
			neu := p.app == nil || p.app.String() != von.String()
			p.app = von
			p.mu.Unlock()
			if neu {
				b.melden("Wiimote %d → %s", p.nr+1, von.IP)
			}
			p.udp.WriteToUDP([]byte("WBJA"), von)
		case bytes.Equal(paket, []byte("WBAB")):
			p.mu.Lock()
			if p.app != nil && p.app.String() == von.String() {
				p.app = nil
			}
			p.mu.Unlock()
			p.g.Schreiben([]byte{0x11, 0x10 << p.nr})
		case n > 1 && paket[0] == 0xa2:
			if p.g.Schreiben(append([]byte(nil), paket[1:]...)) != nil {
				b.trennen(p)
				return
			}
		}
	}
}

func (b *bruecke) trennen(p *platz) {
	b.mu.Lock()
	if b.plaetze[p.nr] != p {
		b.mu.Unlock()
		return
	}
	b.plaetze[p.nr] = nil
	b.mu.Unlock()
	p.mu.Lock()
	if p.app != nil {
		p.udp.WriteToUDP([]byte("WBWEG"), p.app)
	}
	p.mu.Unlock()
	p.udp.Close()
	p.g.Schliessen()
	b.melden("Wiimote %d disconnected", p.nr+1)
}

// adresse: die IPv4-Adresse, über die dieser Rechner ins Netz geht (Schnittstelle der Standardroute; es wird
// nichts gesendet) – das trägt man in der App unter „Wii Remote bridge“ ein. Ohne Route: alle Heimnetz-Adressen.
func adresse() string {
	if c, err := net.Dial("udp4", "192.0.2.1:9"); err == nil {
		defer c.Close()
		if a := c.LocalAddr().(*net.UDPAddr).IP; a.IsPrivate() {
			return a.String()
		}
	}
	return strings.Join(adressen(), " / ")
}

// adressen: IPv4-Adressen dieses Rechners im Heimnetz
func adressen() []string {
	var l []string
	ifs, _ := net.Interfaces()
	for _, i := range ifs {
		if i.Flags&net.FlagUp == 0 || i.Flags&net.FlagLoopback != 0 {
			continue
		}
		as, _ := i.Addrs()
		for _, a := range as {
			if n, ok := a.(*net.IPNet); ok && n.IP.To4() != nil && n.IP.IsPrivate() {
				l = append(l, n.IP.String())
			}
		}
	}
	sort.Strings(l)
	return l
}

func main() {
	melden := func(f string, a ...any) { fmt.Printf(time.Now().Format("15:04:05")+" "+f+"\n", a...) }
	b := &bruecke{suchen: suchen, oeffnen: oeffnen, melden: melden, gemeldet: map[string]bool{}}
	c, err := net.ListenUDP("udp", &net.UDPAddr{Port: steuerport})
	if err != nil {
		fmt.Fprintln(os.Stderr, "Port", steuerport, err)
		os.Exit(1)
	}
	go b.steuerung(c)
	fmt.Printf("\n  Wii Remote bridge: %s\n\n  (WeeComp app on the Apple TV or iPad: Controls \"Real Wii Remote\", Wii Remote bridge = this address)\n\n", adresse())
	melden("DolphinBar bridge ready, waiting for Wii Remotes")
	for {
		b.runde()
		time.Sleep(2 * time.Second)
	}
}
