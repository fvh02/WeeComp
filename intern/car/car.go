// Package car ersetzt die Bilder in einer Vorlage-Assets.car (BOM-Datei mit CoreUI-Renditions).
// Struktur, Schlüssel und Metadaten bleiben aus der Vorlage; jede Bild-Rendition bekommt neue
// Pixel (BGRA vormultipliziert), gzip-komprimiert (CoreUI-Kompression 2).
package car

import (
	"bytes"
	"compress/gzip"
	"encoding/binary"
	"errors"
	"fmt"
	"image"
	"image/draw"
)

var be = binary.BigEndian
var le = binary.LittleEndian

const kompression = 2

// Ersetzen: bilder nach Renditionsname („Front.png“, „Front@2x.png“, „ZZZZFlattenedImage-1.1.0-gamut0“ …)
func Ersetzen(vorlage []byte, bilder map[string]image.Image) ([]byte, error) {
	if len(vorlage) < 32 || string(vorlage[:8]) != "BOMStore" {
		return nil, errors.New("not a BOM file")
	}
	ioff, ilen := be.Uint32(vorlage[16:]), be.Uint32(vorlage[20:])
	voff, vlen := be.Uint32(vorlage[24:]), be.Uint32(vorlage[28:])
	n := be.Uint32(vorlage[ioff:])
	bloecke := make([][]byte, n)
	for i := uint32(0); i < n; i++ {
		o, l := be.Uint32(vorlage[ioff+4+8*i:]), be.Uint32(vorlage[ioff+8+8*i:])
		if o != 0 || l != 0 {
			bloecke[i] = vorlage[o : o+l]
		}
	}
	ersetzt := 0
	for i, b := range bloecke {
		if len(b) < 184 || (string(b[:4]) != "CTSI" && string(b[:4]) != "ISTC") {
			continue
		}
		name := string(bytes.TrimRight(b[40:168], "\x00"))
		img, ok := bilder[name]
		if !ok {
			continue
		}
		neu, err := rendition(b, img)
		if err != nil {
			return nil, fmt.Errorf("%s: %w", name, err)
		}
		bloecke[i] = neu
		ersetzt++
	}
	if ersetzt != len(bilder) {
		return nil, fmt.Errorf("%d of %d images found in template", ersetzt, len(bilder))
	}
	_ = ilen

	// neu schreiben: Kopf (512), Blöcke, Variablen, Index
	var out bytes.Buffer
	out.Write(make([]byte, 512))
	pos := make([][2]uint32, n)
	for i, b := range bloecke {
		if b == nil {
			continue
		}
		pos[i] = [2]uint32{uint32(out.Len()), uint32(len(b))}
		out.Write(b)
	}
	vars := vorlage[voff : voff+vlen]
	nvoff := uint32(out.Len())
	out.Write(vars)
	nioff := uint32(out.Len())
	var idx bytes.Buffer
	binary.Write(&idx, binary.BigEndian, n)
	for _, p := range pos {
		binary.Write(&idx, binary.BigEndian, p)
	}
	out.Write(idx.Bytes())
	d := out.Bytes()
	copy(d, vorlage[:12])
	be.PutUint32(d[12:], be.Uint32(vorlage[12:]))
	be.PutUint32(d[16:], nioff)
	be.PutUint32(d[20:], uint32(idx.Len()))
	be.PutUint32(d[24:], nvoff)
	be.PutUint32(d[28:], vlen)
	return d, nil
}

func rendition(alt []byte, img image.Image) ([]byte, error) {
	w, h := int(le.Uint32(alt[12:])), int(le.Uint32(alt[16:]))
	if img.Bounds().Dx() != w || img.Bounds().Dy() != h {
		return nil, fmt.Errorf("size %dx%d instead of %dx%d", img.Bounds().Dx(), img.Bounds().Dy(), w, h)
	}
	tlv := le.Uint32(alt[168:])
	rgba := image.NewRGBA(image.Rect(0, 0, w, h)) // RGBA in Go ist vormultipliziert
	draw.Draw(rgba, rgba.Bounds(), img, img.Bounds().Min, draw.Src)
	px := rgba.Pix
	for i := 0; i < len(px); i += 4 {
		px[i], px[i+2] = px[i+2], px[i] // → BGRA
	}
	var z bytes.Buffer
	zw, _ := gzip.NewWriterLevel(&z, gzip.BestCompression)
	zw.Write(px)
	zw.Close()

	var r bytes.Buffer
	r.WriteString("MLEC")
	binary.Write(&r, binary.LittleEndian, []uint32{0, kompression, uint32(z.Len())})
	r.Write(z.Bytes())

	neu := make([]byte, 0, 184+int(tlv)+r.Len())
	neu = append(neu, alt[:184+tlv]...)
	le.PutUint32(neu[180:], uint32(r.Len()))
	return append(neu, r.Bytes()...), nil
}
