// Package disc liest Wii-Abbilder (RVZ/WIA, ISO, WBFS) und Dateien aus der Spielpartition.
package disc

import (
	"crypto/aes"
	"crypto/cipher"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"os"
	"path"
	"strings"
)

var be = binary.BigEndian

// roh: Lesezugriff auf das unverschlüsselte Abbild (ISO-Sicht)
type roh interface {
	ReadAt(p []byte, off int64) (int, error)
}

// Partition: entschlüsselte Daten einer Wii-Partition (ohne Hashes, 0x7C00 pro Sektor)
type partition interface {
	ReadAt(p []byte, off int64) (int, error)
}

type Abbild struct {
	datei *os.File
	roh   roh
	spiel partition
	ID    string
	Name  string
	fst   []Eintrag
}

type Eintrag struct {
	Pfad   string
	Offset int64
	Groesse int64
}

func Oeffnen(pfad string) (*Abbild, error) {
	f, err := os.Open(pfad)
	if err != nil {
		return nil, err
	}
	a := &Abbild{datei: f}
	kopf := make([]byte, 8)
	if _, err := f.ReadAt(kopf, 0); err != nil {
		f.Close()
		return nil, err
	}
	switch {
	case string(kopf[:4]) == "WIA\x01" || string(kopf[:4]) == "RVZ\x01":
		w, err := oeffneWIA(f, kopf[0] == 'R')
		if err != nil {
			f.Close()
			return nil, err
		}
		a.roh = w
		a.spiel, err = w.spielPartition()
		if err != nil {
			f.Close()
			return nil, err
		}
	case string(kopf[:4]) == "WBFS":
		w, err := oeffneWBFS(f)
		if err != nil {
			f.Close()
			return nil, err
		}
		a.roh = w
	default:
		a.roh = f
	}
	if a.spiel == nil {
		p, err := verschluesseltePartition(a.roh)
		if err != nil {
			f.Close()
			return nil, err
		}
		a.spiel = p
	}
	if err := a.lesenKopf(); err != nil {
		f.Close()
		return nil, err
	}
	return a, nil
}

func (a *Abbild) Schliessen() { a.datei.Close() }

func (a *Abbild) lesenKopf() error {
	k := make([]byte, 0x440)
	if _, err := a.spiel.ReadAt(k, 0); err != nil {
		return err
	}
	if be.Uint32(k[0x18:]) != 0x5D1C9EA3 {
		return errors.New("not a Wii game")
	}
	a.ID = string(k[:6])
	a.Name = strings.TrimRight(string(k[0x20:0x60]), "\x00 ")
	fstOff := int64(be.Uint32(k[0x424:])) << 2
	fstGr := int64(be.Uint32(k[0x428:])) << 2
	fst := make([]byte, fstGr)
	if _, err := a.spiel.ReadAt(fst, fstOff); err != nil {
		return err
	}
	n := int(be.Uint32(fst[8:]))
	if n*12 > len(fst) {
		return errors.New("broken FST")
	}
	namen := fst[n*12:]
	name := func(o uint32) string {
		e := o
		for int(e) < len(namen) && namen[e] != 0 {
			e++
		}
		return string(namen[o:e])
	}
	// Verzeichnisse rekursiv: ende[i] = Index nach dem Verzeichnis
	type ebene struct {
		pfad string
		ende int
	}
	stapel := []ebene{{"", n}}
	for i := 1; i < n; i++ {
		for len(stapel) > 1 && i >= stapel[len(stapel)-1].ende {
			stapel = stapel[:len(stapel)-1]
		}
		e := fst[i*12:]
		nm := name(be.Uint32(e) & 0xFFFFFF)
		p := path.Join(stapel[len(stapel)-1].pfad, nm)
		if e[0] != 0 {
			stapel = append(stapel, ebene{p, int(be.Uint32(e[8:]))})
			continue
		}
		a.fst = append(a.fst, Eintrag{p, int64(be.Uint32(e[4:])) << 2, int64(be.Uint32(e[8:]))})
	}
	return nil
}

// Dateien liefert alle Dateien der Spielpartition
func (a *Abbild) Dateien() []Eintrag { return a.fst }

func (a *Abbild) Lesen(e Eintrag) ([]byte, error) {
	b := make([]byte, e.Groesse)
	_, err := a.spiel.ReadAt(b, e.Offset)
	return b, err
}

// MainDol liefert sys/main.dol
func (a *Abbild) MainDol() ([]byte, error) {
	k := make([]byte, 0x440)
	if _, err := a.spiel.ReadAt(k, 0); err != nil {
		return nil, err
	}
	off := int64(be.Uint32(k[0x420:])) << 2
	kd := make([]byte, 0x100)
	if _, err := a.spiel.ReadAt(kd, off); err != nil {
		return nil, err
	}
	ende := int64(0)
	for i := 0; i < 18; i++ {
		o, g := int64(be.Uint32(kd[i*4:])), int64(be.Uint32(kd[0x90+i*4:]))
		if g > 0 && o+g > ende {
			ende = o + g
		}
	}
	d := make([]byte, ende)
	_, err := a.spiel.ReadAt(d, off)
	return d, err
}

// --- Partitionstabelle -------------------------------------------------------

// spielPartitionsOffset: Offset der Spielpartition (Typ 0) und ihr Datenbeginn
func spielPartitionsOffset(r roh) (part, daten int64, err error) {
	t := make([]byte, 0x20)
	if _, err = r.ReadAt(t, 0x40000); err != nil {
		return
	}
	for g := 0; g < 4; g++ {
		anz, off := be.Uint32(t[g*8:]), int64(be.Uint32(t[g*8+4:]))<<2
		if anz == 0 || anz > 64 {
			continue
		}
		e := make([]byte, 8*anz)
		if _, err = r.ReadAt(e, off); err != nil {
			return
		}
		for i := uint32(0); i < anz; i++ {
			if be.Uint32(e[i*8+4:]) == 0 {
				part = int64(be.Uint32(e[i*8:])) << 2
				h := make([]byte, 4)
				if _, err = r.ReadAt(h, part+0x2B8); err != nil {
					return
				}
				daten = part + int64(be.Uint32(h))<<2
				return
			}
		}
	}
	err = errors.New("no game partition")
	return
}

// --- verschlüsselte Partition (ISO, WBFS) -----------------------------------

// Schluessel: Disc-Schlüssel für verschlüsselte Abbilder (ISO, WBFS), vom Nutzer angegeben.
// Index 0 = Standard, 1 = Korea. RVZ und WIA brauchen keinen Schlüssel.
var Schluessel [2][]byte

// ErrSchluessel: Abbild ist verschlüsselt, aber kein passender Schlüssel angegeben
var ErrSchluessel = errors.New("disc key missing")

type verschluesselt struct {
	r      roh
	daten  int64
	block  cipher.Block
	cache  map[int64][]byte
}

func verschluesseltePartition(r roh) (*verschluesselt, error) {
	part, daten, err := spielPartitionsOffset(r)
	if err != nil {
		return nil, err
	}
	tik := make([]byte, 0x2A4)
	if _, err := r.ReadAt(tik, part); err != nil {
		return nil, err
	}
	idx := int(tik[0x1F1])
	if idx >= len(Schluessel) {
		idx = 0
	}
	if len(Schluessel[idx]) != 16 {
		return nil, ErrSchluessel
	}
	ck, _ := aes.NewCipher(Schluessel[idx])
	iv := make([]byte, 16)
	copy(iv, tik[0x1DC:0x1E4])
	tk := make([]byte, 16)
	cipher.NewCBCDecrypter(ck, iv).CryptBlocks(tk, tik[0x1BF:0x1CF])
	b, _ := aes.NewCipher(tk)
	return &verschluesselt{r: r, daten: daten, block: b, cache: map[int64][]byte{}}, nil
}

func (v *verschluesselt) sektor(s int64) ([]byte, error) {
	if d, ok := v.cache[s]; ok {
		return d, nil
	}
	roh := make([]byte, 0x8000)
	if _, err := v.r.ReadAt(roh, v.daten+s*0x8000); err != nil && err != io.EOF {
		return nil, err
	}
	d := make([]byte, 0x7C00)
	cipher.NewCBCDecrypter(v.block, roh[0x3D0:0x3E0]).CryptBlocks(d, roh[0x400:])
	if len(v.cache) > 256 {
		v.cache = map[int64][]byte{}
	}
	v.cache[s] = d
	return d, nil
}

func (v *verschluesselt) ReadAt(p []byte, off int64) (int, error) {
	n := 0
	for n < len(p) {
		s, o := (off+int64(n))/0x7C00, (off+int64(n))%0x7C00
		d, err := v.sektor(s)
		if err != nil {
			return n, err
		}
		n += copy(p[n:], d[o:])
	}
	return n, nil
}

// --- WBFS -------------------------------------------------------------------

type wbfs struct {
	f      *os.File
	sekSz  int64
	tabelle []uint16
}

func oeffneWBFS(f *os.File) (*wbfs, error) {
	k := make([]byte, 12)
	if _, err := f.ReadAt(k, 0); err != nil {
		return nil, err
	}
	hd := int64(1) << k[8]
	ws := int64(1) << k[9]
	n := (143432 * 2 * 0x8000) / ws
	t := make([]byte, 2*n)
	if _, err := f.ReadAt(t, hd+0x100); err != nil {
		return nil, err
	}
	w := &wbfs{f: f, sekSz: ws, tabelle: make([]uint16, n)}
	for i := range w.tabelle {
		w.tabelle[i] = be.Uint16(t[2*i:])
	}
	return w, nil
}

func (w *wbfs) ReadAt(p []byte, off int64) (int, error) {
	n := 0
	for n < len(p) {
		o := off + int64(n)
		s, r := o/w.sekSz, o%w.sekSz
		m := min(int64(len(p)-n), w.sekSz-r)
		if s >= int64(len(w.tabelle)) || w.tabelle[s] == 0 {
			clear(p[n : n+int(m)])
		} else if _, err := w.f.ReadAt(p[n:n+int(m)], int64(w.tabelle[s])*w.sekSz+r); err != nil && err != io.EOF {
			return n, err
		}
		n += int(m)
	}
	return n, nil
}

func fehler(f string, a ...any) error { return fmt.Errorf(f, a...) }
