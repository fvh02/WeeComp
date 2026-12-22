package main

import (
	"bytes"
	"errors"
	"net"
	"sync"
	"testing"
	"time"
)

// attrappe: Wiimote an der DolphinBar; leer = Platz ohne Wiimote (Schreiben schlägt fehl)
type attrappe struct {
	leer      bool
	berichte  chan []byte
	mu        sync.Mutex
	empfangen [][]byte
	zu        chan struct{} // Wiimote ausgeschaltet
	einmal    sync.Once
}

func neueAttrappe(leer bool) *attrappe {
	return &attrappe{leer: leer, berichte: make(chan []byte, 16), zu: make(chan struct{})}
}

func (a *attrappe) Lesen(buf []byte, warte time.Duration) (int, error) {
	select {
	case b := <-a.berichte:
		return copy(buf, b), nil
	case <-a.zu:
		return 0, errors.New("zu")
	case <-time.After(warte):
		return 0, nil
	}
}

func (a *attrappe) Schreiben(b []byte) error {
	if a.leer {
		return errors.New("ERROR_GEN_FAILURE")
	}
	a.mu.Lock()
	a.empfangen = append(a.empfangen, append([]byte(nil), b...))
	a.mu.Unlock()
	if b[0] == 0x15 { // Statusabfrage: Statusbericht, wie Windows ihn liefert (22 Bytes mit ID)
		a.berichte <- append([]byte{0x20, 0, 0, 0, 0, 0, 0}, make([]byte, 15)...)
	}
	return nil
}

func (a *attrappe) Schliessen() {}

func (a *attrappe) aus() { a.einmal.Do(func() { close(a.zu) }) }

func frage(t *testing.T, c *net.UDPConn, nachricht string) string {
	t.Helper()
	c.Write([]byte(nachricht))
	c.SetReadDeadline(time.Now().Add(2 * time.Second))
	buf := make([]byte, 64)
	n, err := c.Read(buf)
	if err != nil {
		t.Fatalf("%s: %v", nachricht, err)
	}
	return string(buf[:n])
}

func TestBruecke(t *testing.T) {
	leer, echt := neueAttrappe(true), neueAttrappe(false)
	geraete := map[string]*attrappe{"leer": leer, "echt": echt}
	b := &bruecke{host: "127.0.0.1", melden: func(string, ...any) {}, gemeldet: map[string]bool{},
		suchen:  func() []string { return []string{"leer", "echt"} },
		oeffnen: func(p string) (geraet, error) { return geraete[p], nil }}
	s, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP("127.0.0.1")})
	if err != nil {
		t.Fatal(err)
	}
	defer s.Close()
	go b.steuerung(s)
	b.runde()

	steuer, _ := net.DialUDP("udp", nil, s.LocalAddr().(*net.UDPAddr))
	if a := frage(t, steuer, "WBHALLO"); a != "WBLISTE 0" {
		t.Fatalf("Liste %q", a)
	}
	app, _ := net.DialUDP("udp", nil, &net.UDPAddr{IP: net.ParseIP("127.0.0.1"), Port: platzport})
	if a := frage(t, app, "WBAN"); a != "WBJA" {
		t.Fatalf("Anmeldung %q", a)
	}
	// Bericht der Wiimote (Windows: volle Länge) → App bekommt 0xA1 + ID + 2 Byte Tasten
	echt.berichte <- append([]byte{0x30, 0x08, 0x00}, make([]byte, 19)...)
	app.SetReadDeadline(time.Now().Add(2 * time.Second))
	buf := make([]byte, 64)
	n, err := app.Read(buf)
	if err != nil || !bytes.Equal(buf[:n], []byte{0xa1, 0x30, 0x08, 0x00}) {
		t.Fatalf("Bericht %x %v", buf[:n], err)
	}
	// Bericht der App → Wiimote ohne 0xA2
	app.Write([]byte{0xa2, 0x12, 0x00, 0x31})
	time.Sleep(200 * time.Millisecond)
	echt.mu.Lock()
	letzter := echt.empfangen[len(echt.empfangen)-1]
	echt.mu.Unlock()
	if !bytes.Equal(letzter, []byte{0x12, 0x00, 0x31}) {
		t.Fatalf("an Wiimote %x", letzter)
	}
	// Wiimote weg → App bekommt WBWEG, Liste leer
	echt.aus()
	n, err = app.Read(buf)
	if err != nil || string(buf[:n]) != "WBWEG" {
		t.Fatalf("Trennen %q %v", buf[:n], err)
	}
	if a := frage(t, steuer, "WBHALLO"); a != "WBLISTE" {
		t.Fatalf("Liste nach Trennen %q", a)
	}
}
