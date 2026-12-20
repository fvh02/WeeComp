// Package appletv: Apple TV über WLAN koppeln (Code vom Fernseher), Tunnel aufbauen, IPA installieren.
// Protokoll nach pymobiledevice3 (RemotePairing über "RPPairing"-Rahmen), Tunnel und Dienste über go-ios.
package appletv

import (
	"bufio"
	"bytes"
	"context"
	"crypto/ecdh"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/sha512"
	"encoding/base64"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"github.com/danielpaulus/go-ios/ios"
	"github.com/danielpaulus/go-ios/ios/opack"
	"github.com/danielpaulus/go-ios/ios/tunnel"
	"github.com/danielpaulus/go-ios/ios/tunnel/tlspsk"
	"github.com/danielpaulus/go-ios/ios/zipconduit"
	"github.com/grandcat/zeroconf"
	"github.com/tadglines/go-pkgs/crypto/srp"
	"golang.org/x/crypto/chacha20poly1305"
	"golang.org/x/crypto/hkdf"
)

// Kopplung: unsere Identität und das gekoppelte Gerät, als JSON im Datenordner
type Kopplung struct {
	HostID     string `json:"hostId"`
	Schluessel []byte `json:"schluessel"` // ed25519-Seed
	GeraetID   string `json:"geraetId,omitempty"`
	Name       string `json:"name,omitempty"`
	UDID       string `json:"udid,omitempty"`
	Adresse    string `json:"adresse,omitempty"` // letzte erreichbare host:port
}

func (k *Kopplung) privat() ed25519.PrivateKey { return ed25519.NewKeyFromSeed(k.Schluessel) }

func Laden(pfad string) *Kopplung {
	k := &Kopplung{}
	if d, err := os.ReadFile(pfad); err == nil {
		json.Unmarshal(d, k)
	}
	if len(k.Schluessel) != ed25519.SeedSize || k.HostID == "" {
		k.Schluessel = make([]byte, ed25519.SeedSize)
		rand.Read(k.Schluessel)
		u := make([]byte, 16)
		rand.Read(u)
		k.HostID = strings.ToUpper(fmt.Sprintf("%x-%x-%x-%x-%x", u[0:4], u[4:6], u[6:8], u[8:10], u[10:]))
		k.GeraetID, k.UDID, k.Adresse = "", "", ""
	}
	return k
}

func (k *Kopplung) Speichern(pfad string) error {
	d, _ := json.MarshalIndent(k, "", "  ")
	os.MkdirAll(filepath.Dir(pfad), 0o755)
	return os.WriteFile(pfad, d, 0o600)
}

// ---------- RPPairing-Verbindung ----------

type verbindung struct {
	c              net.Conn
	r              *bufio.Reader
	seq            uint64
	encSeq         uint64
	client, server interface {
		Seal(dst, nonce, plaintext, ad []byte) []byte
		Open(dst, nonce, ciphertext, ad []byte) ([]byte, error)
	}
	geheimnis []byte // X25519-Geheimnis aus pair-verify = TLS-PSK
	info      map[string]any
}

func waehlen(adresse string) (*verbindung, error) {
	c, err := net.DialTimeout("tcp", adresse, 5*time.Second)
	if err != nil {
		return nil, err
	}
	return &verbindung{c: c, r: bufio.NewReader(c)}, nil
}

func (v *verbindung) senden(msg map[string]any) error {
	b, err := json.Marshal(map[string]any{"message": msg, "originatedBy": "host", "sequenceNumber": v.seq})
	if err != nil {
		return err
	}
	v.seq++
	kopf := append([]byte("RPPairing"), 0, 0)
	binary.BigEndian.PutUint16(kopf[9:], uint16(len(b)))
	v.c.SetWriteDeadline(time.Now().Add(30 * time.Second))
	_, err = v.c.Write(append(kopf, b...))
	return err
}

// empfangen: wartet lange, weil der Nutzer währenddessen den Code abliest
func (v *verbindung) empfangen(warten time.Duration) (map[string]any, error) {
	v.c.SetReadDeadline(time.Now().Add(warten))
	kopf := make([]byte, 11)
	if _, err := io.ReadFull(v.r, kopf); err != nil {
		return nil, err
	}
	if string(kopf[:9]) != "RPPairing" {
		return nil, errors.New("Apple TV: unexpected reply")
	}
	b := make([]byte, binary.BigEndian.Uint16(kopf[9:]))
	if _, err := io.ReadFull(v.r, b); err != nil {
		return nil, err
	}
	var m map[string]any
	if err := json.Unmarshal(b, &m); err != nil {
		return nil, err
	}
	return kind(m, "message")
}

func (v *verbindung) klar(inhalt map[string]any) error {
	return v.senden(map[string]any{"plain": map[string]any{"_0": inhalt}})
}

func (v *verbindung) klarEmpfangen(warten time.Duration) (map[string]any, error) {
	m, err := v.empfangen(warten)
	if err != nil {
		return nil, err
	}
	return kind(m, "plain", "_0")
}

func (v *verbindung) paarDaten(daten []byte, art string, neu bool) error {
	return v.klar(map[string]any{"event": map[string]any{"_0": map[string]any{"pairingData": map[string]any{"_0": map[string]any{
		"data": daten, "kind": art, "startNewSession": neu, "sendingHost": "WeeComp"}}}}})
}

// paarDatenEmpfangen: TLV aus einem pairingData-Ereignis; Ablehnung → Fehler
func paarDatenAus(ev map[string]any) (tlv, error) {
	if pd, err := kind(ev, "pairingData", "_0"); err == nil {
		s, _ := pd["data"].(string)
		d, err := base64.StdEncoding.DecodeString(s)
		if err != nil {
			return nil, err
		}
		t := tlvLesen(d)
		if e, ok := t[tlvFehler]; ok && len(e) > 0 {
			if e[0] == 3 {
				return nil, errors.New("Apple TV: too many attempts, wait a moment")
			}
			return nil, fmt.Errorf("Apple TV: pairing error %d", e[0])
		}
		return t, nil
	}
	if _, ok := ev["pairingRejectedWithError"]; ok {
		return nil, errors.New("Apple TV rejected pairing")
	}
	return nil, errors.New("Apple TV: unexpected pairing message")
}

func (v *verbindung) paarDatenEmpfangen() (tlv, error) {
	m, err := v.klarEmpfangen(30 * time.Second)
	if err != nil {
		return nil, err
	}
	ev, err := kind(m, "event", "_0")
	if err != nil {
		return nil, err
	}
	return paarDatenAus(ev)
}

func (v *verbindung) haendedruck() error {
	if err := v.klar(map[string]any{"request": map[string]any{"_0": map[string]any{"handshake": map[string]any{"_0": map[string]any{
		"hostOptions": map[string]any{"attemptPairVerify": true}, "wireProtocolVersion": 19}}}}}); err != nil {
		return err
	}
	m, err := v.klarEmpfangen(10 * time.Second)
	if err != nil {
		return err
	}
	v.info, err = kind(m, "response", "_1", "handshake", "_0", "peerDeviceInfo")
	return err
}

func (v *verbindung) schluesselSetzen(geheim []byte) {
	ab := func(info string) []byte {
		k := make([]byte, 32)
		io.ReadFull(hkdf.New(sha512.New, geheim, nil, []byte(info)), k)
		return k
	}
	v.client, _ = chacha20poly1305.New(ab("ClientEncrypt-main"))
	v.server, _ = chacha20poly1305.New(ab("ServerEncrypt-main"))
}

func (v *verbindung) verschluesselt(anfrage map[string]any) (map[string]any, error) {
	nonce := make([]byte, 12)
	binary.LittleEndian.PutUint64(nonce, v.encSeq)
	v.encSeq++
	klartext, _ := json.Marshal(anfrage)
	if err := v.senden(map[string]any{"streamEncrypted": map[string]any{"_0": v.client.Seal(nil, nonce, klartext, nil)}}); err != nil {
		return nil, err
	}
	m, err := v.empfangen(30 * time.Second)
	if err != nil {
		return nil, err
	}
	s, _ := m["streamEncrypted"].(map[string]any)["_0"].(string)
	c, err := base64.StdEncoding.DecodeString(s)
	if err != nil {
		return nil, err
	}
	p, err := v.server.Open(nil, nonce, c, nil)
	if err != nil {
		return nil, err
	}
	var antwort map[string]any
	if err := json.Unmarshal(p, &antwort); err != nil {
		return nil, err
	}
	return kind(antwort, "response", "_1")
}

// pruefen: pair-verify mit unserer Identität. false = nicht (mehr) gekoppelt
func (v *verbindung) pruefen(k *Kopplung) (bool, error) {
	x, _ := ecdh.X25519().GenerateKey(rand.Reader)
	t := tlvNeu()
	t.byte(tlvZustand, 1)
	t.daten(tlvSchluessel, x.PublicKey().Bytes())
	if err := v.paarDaten(t.b.Bytes(), "verifyManualPairing", true); err != nil {
		return false, err
	}
	antwort, err := v.paarDatenEmpfangen()
	if err != nil {
		return false, nil
	}
	geraet, err := ecdh.X25519().NewPublicKey(antwort[tlvSchluessel])
	if err != nil {
		return false, err
	}
	geheim, err := x.ECDH(geraet)
	if err != nil {
		return false, err
	}
	sk := make([]byte, 32)
	io.ReadFull(hkdf.New(sha512.New, geheim, []byte("Pair-Verify-Encrypt-Salt"), []byte("Pair-Verify-Encrypt-Info")), sk)
	ci, _ := chacha20poly1305.New(sk)
	sig := ed25519.Sign(k.privat(), append(append(x.PublicKey().Bytes(), k.HostID...), antwort[tlvSchluessel]...))
	innen := tlvNeu()
	innen.daten(tlvKennung, []byte(k.HostID))
	innen.daten(tlvSignatur, sig)
	t = tlvNeu()
	t.byte(tlvZustand, 3)
	t.daten(tlvVerschluesselt, ci.Seal(nil, nonceAus("PV-Msg03"), innen.b.Bytes(), nil))
	if err := v.paarDaten(t.b.Bytes(), "verifyManualPairing", false); err != nil {
		return false, err
	}
	if _, err := v.paarDatenEmpfangen(); err != nil {
		v.klar(map[string]any{"event": map[string]any{"_0": map[string]any{"pairVerifyFailed": map[string]any{}}}})
		return false, nil
	}
	v.geheimnis = geheim
	v.schluesselSetzen(geheim)
	return true, nil
}

// ---------- Koppeln ----------

// Suchen: Apple TVs im Kopplungsmodus (Einstellungen → Fernbedienungen und Geräte → Fernbedienungs-App und Geräte)
func suchen(ctx context.Context, dienst string, dauer time.Duration) ([]string, error) {
	r, err := zeroconf.NewResolver(nil)
	if err != nil {
		return nil, err
	}
	ctx, stop := context.WithTimeout(ctx, dauer)
	defer stop()
	ein := make(chan *zeroconf.ServiceEntry, 16)
	if err := r.Browse(ctx, dienst, "local.", ein); err != nil {
		return nil, err
	}
	var adr []string
	for e := range ein {
		port := strconv.Itoa(e.Port)
		for _, ip := range e.AddrIPv4 {
			adr = append(adr, net.JoinHostPort(ip.String(), port))
		}
		for _, ip := range e.AddrIPv6 {
			if !ip.IsLinkLocalUnicast() { // link-local bräuchte die Zone
				adr = append(adr, net.JoinHostPort(ip.String(), port))
			}
		}
	}
	return adr, nil
}

// Koppeln: sucht ein Apple TV im Kopplungsmodus, fragt den Code ab (pin blockiert, bis der Nutzer ihn eingibt)
func Koppeln(ctx context.Context, k *Kopplung, pin func(name string) (string, error)) error {
	// suchen, bis der Nutzer den Kopplungsbildschirm am Fernseher geöffnet hat
	var adr []string
	for len(adr) == 0 {
		if ctx.Err() != nil {
			return errors.New("no Apple TV in pairing mode found")
		}
		var err error
		if adr, err = suchen(ctx, "_remotepairing-manual-pairing._tcp", 3*time.Second); err != nil {
			return err
		}
	}
	var err error
	var v *verbindung
	for _, a := range adr {
		if v, err = waehlen(a); err == nil {
			break
		}
	}
	if v == nil {
		return err
	}
	defer v.c.Close()
	if err := v.haendedruck(); err != nil {
		return err
	}
	// Code erst anfordern, dann zeigt der Fernseher ihn an
	t := tlvNeu()
	t.byte(tlvMethode, 0)
	t.byte(tlvZustand, 1)
	if err := v.paarDaten(t.b.Bytes(), "setupManualPairing", true); err != nil {
		return err
	}
	m, err := v.klarEmpfangen(30 * time.Second)
	if err != nil {
		return err
	}
	ev, err := kind(m, "event", "_0")
	if err != nil {
		return err
	}
	var start tlv
	if _, ok := ev["awaitingUserConsent"]; ok {
		start, err = v.paarDatenEmpfangen()
	} else {
		start, err = paarDatenAus(ev)
	}
	if err != nil {
		return err
	}
	name, _ := v.info["name"].(string)
	code, err := pin(name)
	if err != nil {
		return err
	}
	s, err := srp.NewSRP("rfc5054.3072", sha512.New, func(salz, pw []byte) []byte {
		h := sha512.Sum512([]byte("Pair-Setup:" + string(pw)))
		return sha512Summe(salz, h[:])
	})
	if err != nil {
		return err
	}
	cs := s.NewClientSession([]byte("Pair-Setup"), []byte(code))
	sitzung, err := cs.ComputeKey(start[tlvSalz], start[tlvSchluessel])
	if err != nil {
		return err
	}
	t = tlvNeu()
	t.byte(tlvZustand, 3)
	t.daten(tlvSchluessel, cs.GetA())
	t.daten(tlvBeweis, cs.ComputeAuthenticator())
	if err := v.paarDaten(t.b.Bytes(), "setupManualPairing", false); err != nil {
		return err
	}
	antwort, err := v.paarDatenEmpfangen()
	if err != nil {
		return errors.New("wrong code")
	}
	if !cs.VerifyServerAuthenticator(antwort[tlvBeweis]) {
		return errors.New("wrong code")
	}

	// unsere Identität beim Gerät hinterlegen
	ab := func(salz, info string) []byte {
		b := make([]byte, 32)
		io.ReadFull(hkdf.New(sha512.New, sitzung, []byte(salz), []byte(info)), b)
		return b
	}
	pub := k.privat().Public().(ed25519.PublicKey)
	sig := ed25519.Sign(k.privat(), append(append(ab("Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info"), k.HostID...), pub...))
	geraetInfo, _ := opack.Encode(map[string]any{
		"accountID": k.HostID, "altIRK": make([]byte, 16), "btAddr": "11:22:33:44:55:66",
		"mac": []byte{0x11, 0x22, 0x33, 0x44, 0x55, 0x66}, "model": "WeeComp", "name": "WeeComp",
		"remotepairing_serial_number": "WEECOMP",
	})
	innen := tlvNeu()
	innen.daten(tlvKennung, []byte(k.HostID))
	innen.daten(tlvSchluessel, pub)
	innen.daten(tlvSignatur, sig)
	innen.daten(tlvInfo, geraetInfo)
	ci, _ := chacha20poly1305.New(ab("Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info"))
	t = tlvNeu()
	t.daten(tlvVerschluesselt, ci.Seal(nil, nonceAus("PS-Msg05"), innen.b.Bytes(), nil))
	t.byte(tlvZustand, 5)
	if err := v.paarDaten(t.b.Bytes(), "setupManualPairing", false); err != nil {
		return err
	}
	if _, err := v.paarDatenEmpfangen(); err != nil {
		return err
	}
	k.GeraetID, _ = v.info["identifier"].(string)
	k.Name = name
	k.UDID = ""
	return nil
}

func sha512Summe(a, b []byte) []byte {
	h := sha512.New()
	h.Write(a)
	h.Write(b)
	return h.Sum(nil)
}

// ---------- Tunnel ----------

type Geraet struct {
	Eintrag    ios.DeviceEntry
	UDID       string
	schliessen func()
}

func (g *Geraet) Schliessen() { g.schliessen() }

// Verbinden: gekoppeltes Apple TV suchen, Tunnel im Benutzerraum aufbauen (keine Admin-Rechte nötig)
func Verbinden(ctx context.Context, k *Kopplung) (*Geraet, error) {
	if k.GeraetID == "" {
		return nil, errors.New("Apple TV not paired")
	}
	var kandidaten []string
	if k.Adresse != "" {
		kandidaten = append(kandidaten, k.Adresse)
	}
	if gef, err := suchen(ctx, "_remotepairing._tcp", 4*time.Second); err == nil {
		kandidaten = append(kandidaten, gef...)
	}
	var v *verbindung
	var letzter error = errors.New("Apple TV not found. Is it on and in the same network?")
	for _, a := range kandidaten {
		w, err := waehlen(a)
		if err != nil {
			continue
		}
		if err := w.haendedruck(); err != nil {
			w.c.Close()
			continue
		}
		ok, err := w.pruefen(k)
		if ok {
			v, k.Adresse = w, a
			break
		}
		w.c.Close()
		if err == nil {
			letzter = errors.New("Apple TV no longer paired, pair again")
		}
	}
	if v == nil {
		return nil, letzter
	}
	defer v.c.Close()

	r, err := v.verschluesselt(map[string]any{"request": map[string]any{"_0": map[string]any{"createListener": map[string]any{
		"key": v.geheimnis, "transportProtocolType": "tcp",
		"peerConnectionsInfo": []any{map[string]any{"owningPID": os.Getpid(), "owningProcessName": "CoreDeviceService"}}}}}})
	if err != nil {
		return nil, err
	}
	port, _ := kindZahl(r, "createListener", "port")
	if port == 0 {
		return nil, fmt.Errorf("Apple TV: no tunnel port (%v)", r)
	}
	host, _, _ := net.SplitHostPort(k.Adresse)
	roh, err := net.DialTimeout("tcp", net.JoinHostPort(host, strconv.Itoa(port)), 10*time.Second)
	if err != nil {
		return nil, err
	}
	tc, err := tlspsk.Client(roh, v.geheimnis)
	if err != nil {
		roh.Close()
		return nil, err
	}
	par, err := cdTunnel(tc)
	if err != nil {
		tc.Close()
		return nil, err
	}
	iface := &tunnel.UserSpaceTUNInterface{}
	if err := iface.Init(uint32(par.ClientParameters.Mtu), &ipv6Rahmen{tc, bufio.NewReader(tc)}, par.ClientParameters.Address, 64); err != nil {
		tc.Close()
		return nil, err
	}
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		tc.Close()
		return nil, err
	}
	go weiterleiten(iface, l)
	e := ios.DeviceEntry{Address: par.ServerAddress, UserspaceTUN: true, UserspaceTUNHost: "127.0.0.1",
		UserspaceTUNPort: l.Addr().(*net.TCPAddr).Port}
	rsd, err := ios.NewWithAddrPortDevice(par.ServerAddress, par.ServerRSDPort, e)
	if err != nil {
		l.Close()
		tc.Close()
		return nil, err
	}
	hs, err := rsd.Handshake()
	rsd.Close()
	if err != nil {
		l.Close()
		tc.Close()
		return nil, err
	}
	e.Rsd = hs
	e.Properties.SerialNumber = hs.Udid
	k.UDID = hs.Udid
	return &Geraet{Eintrag: e, UDID: hs.Udid, schliessen: func() { l.Close(); tc.Close() }}, nil
}

type tunnelParameter struct {
	ServerAddress    string `json:"serverAddress"`
	ServerRSDPort    int    `json:"serverRSDPort"`
	ClientParameters struct {
		Address string `json:"address"`
		Mtu     int    `json:"mtu"`
	} `json:"clientParameters"`
}

func cdTunnel(c io.ReadWriter) (tunnelParameter, error) {
	var p tunnelParameter
	rq, _ := json.Marshal(map[string]any{"type": "clientHandshakeRequest", "mtu": 16000})
	kopf := append([]byte("CDTunnel\x00"), byte(len(rq)))
	if _, err := c.Write(append(kopf, rq...)); err != nil {
		return p, err
	}
	h := make([]byte, 10)
	if _, err := io.ReadFull(c, h); err != nil {
		return p, err
	}
	b := make([]byte, int(binary.BigEndian.Uint16(h[8:])))
	if _, err := io.ReadFull(c, b); err != nil {
		return p, err
	}
	return p, json.Unmarshal(b, &p)
}

// ipv6Rahmen: Lesen liefert genau ein IPv6-Paket (gVisor erwartet Paketgrenzen, TLS ist ein Bytestrom)
type ipv6Rahmen struct {
	io.ReadWriteCloser
	r *bufio.Reader
}

func (f *ipv6Rahmen) Read(p []byte) (int, error) {
	if _, err := io.ReadFull(f.r, p[:40]); err != nil {
		return 0, err
	}
	n := 40 + int(binary.BigEndian.Uint16(p[4:6]))
	if n > len(p) {
		return 0, errors.New("tunnel: packet larger than MTU")
	}
	_, err := io.ReadFull(f.r, p[40:n])
	return n, err
}

// weiterleiten: go-ios verbindet sich auf den lokalen Port und schickt 16 Byte IP + 4 Byte Port
func weiterleiten(iface *tunnel.UserSpaceTUNInterface, l net.Listener) {
	for {
		c, err := l.Accept()
		if err != nil {
			return
		}
		go func() {
			k := make([]byte, 20)
			if _, err := io.ReadFull(c, k); err != nil {
				c.Close()
				return
			}
			iface.TunnelRWCThroughInterface(0, net.IP(k[:16]), uint16(binary.LittleEndian.Uint32(k[16:])), c)
		}()
	}
}

// Installieren: IPA aufs Gerät (streaming_zip_conduit)
func Installieren(g *Geraet, ipa string) error {
	z, err := zipconduit.New(g.Eintrag)
	if err != nil {
		return err
	}
	defer z.Close()
	return z.SendFile(ipa)
}

// ---------- Hilfen ----------

func kind(m map[string]any, wege ...string) (map[string]any, error) {
	for _, w := range wege {
		n, ok := m[w].(map[string]any)
		if !ok {
			return nil, fmt.Errorf("Apple TV: unexpected reply (%s missing)", w)
		}
		m = n
	}
	return m, nil
}

func kindZahl(m map[string]any, wege ...string) (int, bool) {
	n, err := kind(m, wege[:len(wege)-1]...)
	if err != nil {
		return 0, false
	}
	f, ok := n[wege[len(wege)-1]].(float64)
	return int(f), ok
}

func nonceAus(s string) []byte {
	n := make([]byte, 12)
	copy(n[4:], s)
	return n
}

const (
	tlvMethode        = 0
	tlvKennung        = 1
	tlvSalz           = 2
	tlvSchluessel     = 3
	tlvBeweis         = 4
	tlvVerschluesselt = 5
	tlvZustand        = 6
	tlvFehler         = 7
	tlvSignatur       = 10
	tlvInfo           = 17
)

type tlv map[byte][]byte

type tlvPuffer struct{ b *bytes.Buffer }

func tlvNeu() tlvPuffer { return tlvPuffer{&bytes.Buffer{}} }

// daten: Werte über 255 Byte werden in Stücke gleichen Typs geteilt
func (t tlvPuffer) daten(typ byte, d []byte) {
	for {
		n := min(len(d), 255)
		t.b.WriteByte(typ)
		t.b.WriteByte(byte(n))
		t.b.Write(d[:n])
		d = d[n:]
		if len(d) == 0 {
			return
		}
	}
}

func (t tlvPuffer) byte(typ, v byte) { t.daten(typ, []byte{v}) }

func tlvLesen(d []byte) tlv {
	t := tlv{}
	for len(d) >= 2 {
		n := int(d[1])
		if len(d) < 2+n {
			break
		}
		t[d[0]] = append(t[d[0]], d[2:2+n]...)
		d = d[2+n:]
	}
	return t
}

// IPadSuchen: erstes iPhone/iPad an usbmuxd (Kabel; mit netmuxd auch WLAN), das diesem Rechner vertraut
func IPadSuchen() (*Geraet, error) {
	l, err := ios.ListDevices()
	if err != nil {
		return nil, errors.New("no device service (Windows: install Apple Devices; Linux: usbmuxd)")
	}
	if len(l.DeviceList) == 0 {
		return nil, errors.New("no iPad connected")
	}
	e := l.DeviceList[0]
	for _, d := range l.DeviceList {
		if d.Properties.ConnectionType == "USB" {
			e = d
			break
		}
	}
	udid := e.Properties.SerialNumber
	if _, err := ios.ReadPairRecord(udid); err != nil {
		return nil, errors.New("unlock the iPad and tap Trust")
	}
	return &Geraet{Eintrag: e, UDID: udid, schliessen: func() {}}, nil
}
