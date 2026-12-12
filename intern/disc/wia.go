package disc

import (
	"bytes"
	"compress/bzip2"
	"encoding/binary"
	"errors"
	"io"
	"os"
	"sort"
	"sync"

	"github.com/klauspost/compress/zstd"
	"github.com/ulikunitz/xz/lzma"
)

type wiaGruppe struct {
	off, groesse, gepackt uint32
	komprimiert           bool
}

type wiaRoh struct {
	start, ende int64
	gruppe      uint32
}

type wiaTeil struct {
	erster, anzahl, gruppe uint32
}

type wia struct {
	f         *os.File
	rvz       bool
	methode   uint32
	komprDaten []byte
	chunk     int64
	dkopf     []byte
	teile     [][2]wiaTeil
	rohe      []wiaRoh
	gruppen   []wiaGruppe
	mu        sync.Mutex
	cacheIdx  int64
	cache     []byte
}

func oeffneWIA(f *os.File, rvz bool) (*wia, error) {
	k := make([]byte, 0x48+0xDC)
	if _, err := f.ReadAt(k, 0); err != nil {
		return nil, err
	}
	d := k[0x48:]
	w := &wia{f: f, rvz: rvz, methode: be.Uint32(d[4:]), chunk: int64(be.Uint32(d[12:])), cacheIdx: -1}
	w.dkopf = append([]byte(nil), d[0x10:0x90]...)
	nPart, partSz, partOff := be.Uint32(d[0x90:]), be.Uint32(d[0x94:]), int64(be.Uint64(d[0x98:]))
	nRoh, rohOff, rohSz := be.Uint32(d[0xB4:]), int64(be.Uint64(d[0xB8:])), be.Uint32(d[0xC0:])
	nGr, grOff, grSz := be.Uint32(d[0xC4:]), int64(be.Uint64(d[0xC8:])), be.Uint32(d[0xD0:])
	w.komprDaten = append([]byte(nil), d[0xD5:0xD5+int(min(d[0xD4], 7))]...)
	if w.methode == 1 {
		return nil, errors.New("WIA with PURGE is not supported")
	}

	pt := make([]byte, int(nPart)*int(partSz))
	if _, err := f.ReadAt(pt, partOff); err != nil {
		return nil, err
	}
	for i := 0; i < int(nPart); i++ {
		e := make([]byte, 48)
		copy(e, pt[i*int(partSz):])
		var t [2]wiaTeil
		for j := 0; j < 2; j++ {
			b := e[16+16*j:]
			t[j] = wiaTeil{be.Uint32(b), be.Uint32(b[4:]), be.Uint32(b[8:])}
		}
		w.teile = append(w.teile, t)
	}

	rd, err := w.tabelle(rohOff, rohSz)
	if err != nil {
		return nil, err
	}
	for i := 0; i < int(nRoh) && (i+1)*24 <= len(rd); i++ {
		b := rd[i*24:]
		off, gr := int64(be.Uint64(b)), int64(be.Uint64(b[8:]))
		start := off &^ 0x7FFF
		w.rohe = append(w.rohe, wiaRoh{start, off + gr, be.Uint32(b[16:])})
	}
	sort.Slice(w.rohe, func(a, b int) bool { return w.rohe[a].start < w.rohe[b].start })

	gd, err := w.tabelle(grOff, grSz)
	if err != nil {
		return nil, err
	}
	gl := 8
	if rvz {
		gl = 12
	}
	for i := 0; i < int(nGr) && (i+1)*gl <= len(gd); i++ {
		b := gd[i*gl:]
		g := wiaGruppe{off: be.Uint32(b), groesse: be.Uint32(b[4:]), komprimiert: true}
		if rvz {
			g.komprimiert = g.groesse>>31 != 0
			g.groesse &= 0x7FFFFFFF
			g.gepackt = be.Uint32(b[8:])
		}
		w.gruppen = append(w.gruppen, g)
	}
	return w, nil
}

func (w *wia) tabelle(off int64, gr uint32) ([]byte, error) {
	b := make([]byte, gr)
	if _, err := w.f.ReadAt(b, off); err != nil {
		return nil, err
	}
	return w.entpacken(b)
}

func (w *wia) entpacken(b []byte) ([]byte, error) {
	switch w.methode {
	case 0:
		return b, nil
	case 2:
		return io.ReadAll(bzip2.NewReader(bytes.NewReader(b)))
	case 3:
		// 7-Zip-Eigenschaften (5 Byte) + unbekannte Länge → .lzma-Kopf
		h := make([]byte, 13)
		copy(h, w.komprDaten)
		binary.LittleEndian.PutUint64(h[5:], ^uint64(0))
		r, err := lzma.NewReader(io.MultiReader(bytes.NewReader(h), bytes.NewReader(b)))
		if err != nil {
			return nil, err
		}
		out, err := io.ReadAll(r)
		if err != nil && len(out) > 0 {
			err = nil
		}
		return out, err
	case 4:
		p := uint32(40)
		if len(w.komprDaten) > 0 {
			p = uint32(w.komprDaten[0])
		}
		dic := 0xFFFFFFFF
		if p < 40 {
			dic = int((2 | (p & 1)) << (p/2 + 11))
		}
		r, err := lzma.Reader2Config{DictCap: dic}.NewReader2(bytes.NewReader(b))
		if err != nil {
			return nil, err
		}
		return io.ReadAll(r)
	case 5:
		d, err := zstd.NewReader(nil, zstd.WithDecoderConcurrency(1))
		if err != nil {
			return nil, err
		}
		defer d.Close()
		return d.DecodeAll(b, nil)
	}
	return nil, fehler("Kompression %d unbekannt", w.methode)
}

// gruppe: entpackte Nutzdaten einer Gruppe (ohne Ausnahmelisten), Länge laenge
func (w *wia) gruppe(i int64, partition bool, laenge int64) ([]byte, error) {
	w.mu.Lock()
	defer w.mu.Unlock()
	if i == w.cacheIdx {
		return w.cache, nil
	}
	if i >= int64(len(w.gruppen)) {
		return nil, errors.New("group out of range")
	}
	g := w.gruppen[i]
	out := make([]byte, laenge)
	if g.groesse != 0 {
		roh := make([]byte, g.groesse)
		if _, err := w.f.ReadAt(roh, int64(g.off)*4); err != nil {
			return nil, err
		}
		d := roh
		if g.komprimiert && w.methode != 0 {
			var err error
			if d, err = w.entpacken(roh); err != nil {
				return nil, err
			}
		}
		p := 0
		if partition {
			listen := max(1, int(w.chunk/0x200000))
			for l := 0; l < listen && p+2 <= len(d); l++ {
				p += 2 + int(be.Uint16(d[p:]))*22
			}
			if !g.komprimiert || w.methode == 0 {
				p = (p + 3) &^ 3
			}
		}
		d = d[min(p, len(d)):]
		if g.gepackt != 0 {
			entpackeRVZ(d, out)
		} else {
			copy(out, d)
		}
	}
	w.cacheIdx, w.cache = i, out
	return out, nil
}

// RVZ-Packing: Längenwort, Bit 31 = Pseudozufall (hier als Nullen, liegt nie in Dateien)
func entpackeRVZ(d, out []byte) {
	p, o := 0, 0
	for p+4 <= len(d) && o < len(out) {
		n := be.Uint32(d[p:])
		p += 4
		if n&0x80000000 != 0 {
			n &= 0x7FFFFFFF
			p += 68
			o += int(n)
			continue
		}
		copy(out[o:], d[p:min(len(d), p+int(n))])
		p += int(n)
		o += int(n)
	}
}

// ReadAt: unverschlüsselte Rohdaten (Kopf, Partitionstabellen, Partitionsköpfe)
func (w *wia) ReadAt(p []byte, off int64) (int, error) {
	n := 0
	for n < len(p) {
		o := off + int64(n)
		if o < 0x80 {
			n += copy(p[n:], w.dkopf[o:])
			continue
		}
		var r *wiaRoh
		for i := range w.rohe {
			if o >= w.rohe[i].start && o < w.rohe[i].ende {
				r = &w.rohe[i]
				break
			}
		}
		if r == nil {
			clear(p[n:])
			return len(p), nil
		}
		rel := o - r.start
		gi := rel / w.chunk
		glaenge := min(w.chunk, r.ende-r.start-gi*w.chunk)
		d, err := w.gruppe(int64(r.gruppe)+gi, false, glaenge)
		if err != nil {
			return n, err
		}
		m := copy(p[n:], d[rel%w.chunk:])
		if m == 0 {
			return n, io.EOF
		}
		n += m
	}
	return n, nil
}

type wiaPartition struct {
	w *wia
	t [2]wiaTeil
}

func (w *wia) spielPartition() (partition, error) {
	_, daten, err := spielPartitionsOffset(w)
	if err != nil {
		return nil, err
	}
	for _, t := range w.teile {
		if int64(t[0].erster)*0x8000 == daten {
			return &wiaPartition{w, t}, nil
		}
	}
	return nil, errors.New("game partition not in image")
}

func (p *wiaPartition) ReadAt(b []byte, off int64) (int, error) {
	w := p.w
	gsz := w.chunk / 0x8000 * 0x7C00
	n := 0
	for n < len(b) {
		o := off + int64(n)
		var t *wiaTeil
		var start int64
		for j := range p.t {
			s := int64(p.t[j].erster-p.t[0].erster) * 0x7C00
			if p.t[j].anzahl > 0 && o >= s && o < s+int64(p.t[j].anzahl)*0x7C00 {
				t, start = &p.t[j], s
				break
			}
		}
		if t == nil {
			return n, io.EOF
		}
		rel := o - start
		gi := rel / gsz
		laenge := min(gsz, int64(t.anzahl)*0x7C00-gi*gsz)
		d, err := w.gruppe(int64(t.gruppe)+gi, true, laenge)
		if err != nil {
			return n, err
		}
		n += copy(b[n:], d[rel%gsz:])
	}
	return n, nil
}
