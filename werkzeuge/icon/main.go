// Erzeugt das WeeComp-Programmsymbol: helle abgerundete Fläche, graues „W“ (Varela Round),
// cyanfarbener Bogen wie die Scheibe in der Oberfläche. Ausgabe: .ico (16–256 px) und PNG (1024 px).
package main

import (
	"bytes"
	"encoding/binary"
	"image"
	"image/png"
	"os"

	"golang.org/x/image/draw"

	"weecomp/intern/symbol"
)

func main() {
	gross := symbol.AppSymbol(1024)
	if f, err := os.Create(os.Args[2]); err == nil {
		png.Encode(f, gross)
		f.Close()
	}
	groessen := []int{16, 24, 32, 48, 64, 128, 256}
	var bilder [][]byte
	for _, s := range groessen {
		k := image.NewNRGBA(image.Rect(0, 0, s, s))
		draw.CatmullRom.Scale(k, k.Bounds(), gross, gross.Bounds(), draw.Src, nil)
		var b bytes.Buffer
		png.Encode(&b, k)
		bilder = append(bilder, b.Bytes())
	}
	var ico bytes.Buffer
	binary.Write(&ico, binary.LittleEndian, []uint16{0, 1, uint16(len(groessen))})
	off := 6 + 16*len(groessen)
	for i, s := range groessen {
		w := byte(s)
		if s == 256 {
			w = 0
		}
		ico.Write([]byte{w, w, 0, 0})
		binary.Write(&ico, binary.LittleEndian, []uint16{1, 32})
		binary.Write(&ico, binary.LittleEndian, []uint32{uint32(len(bilder[i])), uint32(off)})
		off += len(bilder[i])
	}
	for _, b := range bilder {
		ico.Write(b)
	}
	os.WriteFile(os.Args[1], ico.Bytes(), 0o644)
}
