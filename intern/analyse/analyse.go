// Package analyse: statische Code-Suche (wie werkzeuge/statisch.py in WiiRecomp).
// Ergebnis ist eine Aufzeichnung im BlockRecorder-Format für wiirecomp-gen.
package analyse

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"sort"
)

var be = binary.BigEndian

type Stueck struct {
	Adresse uint32
	Daten   []byte
}

// Modul: Ladeadressen eines REL-Moduls (Kopf + Sektionsadressen wie OSModuleInfo nach OSLink)
type Modul struct {
	Kopf     uint32
	Sektion  []uint32
}

type Ergebnis struct {
	Aufzeichnung []byte
	Woerter      int
	Einstiege    int
	Meldungen    []string
}

type rel struct {
	name                               string
	d                                  []byte
	id, nsek, sekoff, impoff, impgr     uint32
	prologSek, epilogSek, unresSek      byte
	prolog, epilog, unres              uint32
	sek                                [][2]uint32
}

func leseRel(name string, d []byte) *rel {
	r := &rel{name: name, d: append([]byte(nil), d...)}
	r.id, r.nsek, r.sekoff = be.Uint32(d), be.Uint32(d[0x0C:]), be.Uint32(d[0x10:])
	r.impoff, r.impgr = be.Uint32(d[0x28:]), be.Uint32(d[0x2C:])
	r.prologSek, r.epilogSek, r.unresSek = d[0x30], d[0x31], d[0x32]
	r.prolog, r.epilog, r.unres = be.Uint32(d[0x34:]), be.Uint32(d[0x38:]), be.Uint32(d[0x3C:])
	for i := uint32(0); i < r.nsek; i++ {
		r.sek = append(r.sek, [2]uint32{be.Uint32(d[r.sekoff+8*i:]), be.Uint32(d[r.sekoff+8*i+4:])})
	}
	return r
}

func (r *rel) dateiOff(i int) uint32 { return r.sek[i][0] &^ 1 }

// verschieben wendet die Relokationen an (wie OSLink) und liefert alle Zielwerte
func (r *rel) verschieben(adr []uint32, alle map[uint32][]uint32) []uint32 {
	d := r.d
	var ziele []uint32
	for k := uint32(0); k < r.impgr/8; k++ {
		mid, p := be.Uint32(d[r.impoff+8*k:]), be.Uint32(d[r.impoff+8*k+4:])
		if _, ok := alle[mid]; mid != 0 && !ok {
			continue
		}
		sek, pos := 0, uint32(0)
		for int(p)+8 <= len(d) {
			o, typ, s, addend := uint32(be.Uint16(d[p:])), d[p+2], int(d[p+3]), be.Uint32(d[p+4:])
			p += 8
			if typ == 203 {
				break
			}
			if typ == 202 {
				sek, pos = s, 0
				continue
			}
			pos += o
			if typ == 201 || typ == 0 {
				continue
			}
			S := addend
			if mid != 0 {
				S = alle[mid][s] + addend
			}
			ziele = append(ziele, S)
			if sek >= len(r.sek) || r.sek[sek][1] == 0 || r.dateiOff(sek) == 0 {
				continue
			}
			fo := r.dateiOff(sek) + pos
			P := adr[sek] + pos
			if int(fo)+4 > len(d) {
				continue
			}
			w := be.Uint32(d[fo:])
			switch typ {
			case 1:
				be.PutUint32(d[fo:], S)
			case 2:
				be.PutUint32(d[fo:], w&0xFC000003|S&0x03FFFFFC)
			case 3, 4:
				be.PutUint16(d[fo:], uint16(S))
			case 5:
				be.PutUint16(d[fo:], uint16(S>>16))
			case 6:
				be.PutUint16(d[fo:], uint16((S>>16)+(S>>15)&1))
			case 7, 8, 9:
				be.PutUint32(d[fo:], w&0xFFFF0003|S&0xFFFC)
			case 10:
				be.PutUint32(d[fo:], w&0xFC000003|(S-P)&0x03FFFFFC)
			case 11, 12, 13:
				be.PutUint32(d[fo:], w&0xFFFF0003|(S-P)&0xFFFC)
			case 26:
				be.PutUint32(d[fo:], S-P)
			}
		}
	}
	return ziele
}

func woerter(b []byte) []uint32 {
	w := make([]uint32, len(b)/4)
	for i := range w {
		w[i] = be.Uint32(b[4*i:])
	}
	return w
}

func lisAddi(w []uint32, aus map[uint32]bool) {
	type hiw struct {
		v uint32
		i int
	}
	hi := map[uint32]hiw{}
	for i, x := range w {
		op, rd, ra := x>>26, (x>>21)&31, (x>>16)&31
		switch {
		case op == 15 && ra == 0:
			hi[rd] = hiw{(x & 0xFFFF) << 16, i}
		case op == 14:
			if h, ok := hi[ra]; ok && i-h.i < 16 {
				aus[h.v+uint32(int32(int16(x&0xFFFF)))] = true
			}
		case op == 24:
			if h, ok := hi[rd]; ok && i-h.i < 16 {
				aus[h.v|x&0xFFFF] = true
			}
		}
		if op == 18 && x&1 == 0 || x == 0x4E800020 {
			hi = map[uint32]hiw{}
		}
	}
}

var fpX = map[uint32]bool{535: true, 567: true, 599: true, 631: true, 663: true, 695: true, 727: true, 759: true, 983: true}

func istFP(w uint32) bool {
	op := w >> 26
	return op == 4 || op == 59 || op == 63 || (op >= 48 && op <= 61 && op != 58) || op == 31 && fpX[(w>>1)&0x3FF]
}

func endetBlock(w uint32) bool {
	op, x := w>>26, (w>>1)&0x3FF
	return op == 16 || op == 17 || op == 18 || op == 19 && (x == 16 || x == 528 || x == 50 || x == 150) ||
		op == 31 && (x == 146 || x == 210 || x == 242)
}

func ziel(a, x uint32) (uint32, bool) {
	basis := a
	if x&2 != 0 {
		basis = 0
	}
	switch x >> 26 {
	case 18:
		return basis + uint32(int32(x&0x03FFFFFC<<6)>>6), true
	case 16:
		return basis + uint32(int32(int16(x&0xFFFC))), true
	}
	return 0, false
}

// Analysieren: main.dol + REL-Dateien (Name → Inhalt) + bekannte Ladeadressen (Modul-ID → Modul)
func Analysieren(dol []byte, rels map[string][]byte, module map[uint32]Modul) (*Ergebnis, error) {
	if len(dol) < 0x100 {
		return nil, fmt.Errorf("main.dol too short")
	}
	e := &Ergebnis{}
	var code, daten []Stueck
	einstiege := map[uint32]bool{be.Uint32(dol[0xE0:]): true}
	for i := 0; i < 18; i++ {
		off, adr, gr := be.Uint32(dol[i*4:]), be.Uint32(dol[0x48+i*4:]), be.Uint32(dol[0x90+i*4:])
		if gr == 0 || int(off+gr) > len(dol) {
			continue
		}
		s := Stueck{adr, dol[off : off+gr]}
		if i < 7 {
			code = append(code, s)
			einstiege[adr] = true
		} else {
			daten = append(daten, s)
		}
	}

	geladen := map[uint32]*rel{}
	namen := make([]string, 0, len(rels))
	for n := range rels {
		namen = append(namen, n)
	}
	sort.Strings(namen)
	for _, n := range namen {
		r := leseRel(n, rels[n])
		if _, ok := module[r.id]; ok {
			geladen[r.id] = r
		} else {
			e.Meldungen = append(e.Meldungen, fmt.Sprintf("%s: load address unknown, runs in the interpreter", n))
		}
	}
	alle := map[uint32][]uint32{}
	for id := range geladen {
		alle[id] = module[id].Sektion
	}
	var relZiele []uint32
	for id, r := range geladen {
		adr := alle[id]
		relZiele = append(relZiele, r.verschieben(adr, alle)...)
		for i := range r.sek {
			g := r.sek[i][1]
			if g == 0 || i >= len(adr) || adr[i] == 0 || r.dateiOff(i) == 0 {
				continue
			}
			s := Stueck{adr[i], r.d[r.dateiOff(i) : r.dateiOff(i)+g]}
			if r.sek[i][0]&1 != 0 {
				code = append(code, s)
			} else {
				daten = append(daten, s)
			}
		}
		for _, x := range [][2]uint32{{uint32(r.prologSek), r.prolog}, {uint32(r.epilogSek), r.epilog}, {uint32(r.unresSek), r.unres}} {
			if x[0] != 0 && int(x[0]) < len(adr) && adr[x[0]] != 0 {
				einstiege[adr[x[0]]+x[1]] = true
			}
		}
		e.Meldungen = append(e.Meldungen, fmt.Sprintf("%s: Modul %d bei %#08x", r.name, id, module[id].Kopf))
	}

	type ber struct{ a, e uint32 }
	var bereiche []ber
	for _, s := range code {
		bereiche = append(bereiche, ber{s.Adresse, s.Adresse + uint32(len(s.Daten))})
	}
	imCode := func(x uint32) bool {
		if x&3 != 0 {
			return false
		}
		for _, b := range bereiche {
			if x >= b.a && x < b.e {
				return true
			}
		}
		return false
	}
	kand := map[uint32]bool{}
	for _, z := range relZiele {
		kand[z] = true
	}
	for _, s := range daten {
		for _, w := range woerter(s.Daten) {
			kand[w] = true
		}
	}
	for _, s := range code {
		lisAddi(woerter(s.Daten), kand)
	}
	for k := range kand {
		if imCode(k) {
			einstiege[k] = true
		}
	}

	// erste FP-Instruktion je Block (Rückkehr nach FP-Unavailable)
	starts := map[uint32]bool{}
	for k := range einstiege {
		starts[k] = true
	}
	for _, s := range code {
		for i, x := range woerter(s.Daten) {
			a := s.Adresse + uint32(4*i)
			if endetBlock(x) {
				starts[a+4] = true
				if t, ok := ziel(a, x); ok {
					starts[t] = true
				}
			}
		}
	}
	for _, s := range code {
		fp := false
		for i, x := range woerter(s.Daten) {
			a := s.Adresse + uint32(4*i)
			if starts[a] {
				fp = false
			}
			if !fp && istFP(x) {
				fp = true
				if !starts[a] {
					einstiege[a] = true
				}
			}
			if endetBlock(x) {
				fp = false
			}
		}
	}

	var buf bytes.Buffer
	le := binary.LittleEndian
	put := func(v ...uint32) {
		for _, x := range v {
			var b [4]byte
			le.PutUint32(b[:], x)
			buf.Write(b[:])
		}
	}
	for _, s := range code {
		w := woerter(s.Daten)
		buf.WriteByte('B')
		put(s.Adresse, 0, uint32(len(w)))
		for i, x := range w {
			put(s.Adresse+uint32(4*i), x)
		}
		e.Woerter += len(w)
	}
	liste := make([]uint32, 0, len(einstiege))
	for k := range einstiege {
		liste = append(liste, k)
	}
	sort.Slice(liste, func(a, b int) bool { return liste[a] < liste[b] })
	for _, k := range liste {
		buf.WriteByte('B')
		put(k, 0, 0)
	}
	e.Einstiege = len(liste)
	e.Aufzeichnung = buf.Bytes()
	return e, nil
}
