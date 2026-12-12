package main

import (
	"fmt"
	"image"
	_ "image/jpeg"
	"image/png"
	"os"

	"weecomp/intern/car"
	"weecomp/intern/symbol"
)

func main() {
	f, _ := os.Open(os.Args[1])
	img, _, err := image.Decode(f)
	if err != nil {
		panic(err)
	}
	vorn := symbol.MitWeeComp(symbol.Vorderseite(img))
	o, _ := os.Create(os.Args[2] + "-vorn.png")
	png.Encode(o, vorn)
	o.Close()
	b := symbol.Bilder(vorn)
	o, _ = os.Create(os.Args[2] + "-flach.png")
	png.Encode(o, b["ZZZZFlattenedImage-1.1.0-gamut0"])
	o.Close()
	v, _ := os.ReadFile(os.Args[3])
	c, err := car.Ersetzen(v, b)
	if err != nil {
		panic(err)
	}
	os.WriteFile(os.Args[2]+".car", c, 0o644)
	fmt.Println("car", len(c))
}
