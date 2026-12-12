package symbol

import (
	"image"
	"image/color"
	"math"

	"golang.org/x/image/font"
	"golang.org/x/image/font/opentype"
	"golang.org/x/image/math/fixed"
)

// AppSymbol: WeeComp-Symbol (helle abgerundete Fläche, graues „W“, cyanfarbener Bogen), n×n Pixel
func AppSymbol(n int) *image.NRGBA {
	z := image.NewNRGBA(image.Rect(0, 0, n, n))
	fn := float64(n)
	r := fn * 0.22
	grund := color.NRGBA{0xF3, 0xF3, 0xF0, 0xFF}
	akzent := color.NRGBA{0x0B, 0x9F, 0xD3, 0xFF}
	for y := 0; y < n; y++ {
		for x := 0; x < n; x++ {
			fx, fy := float64(x)+0.5, float64(y)+0.5
			dx := math.Max(0, math.Max(r-fx, fx-(fn-r)))
			dy := math.Max(0, math.Max(r-fy, fy-(fn-r)))
			a := math.Min(1, math.Max(0, r-math.Hypot(dx, dy)+0.5))
			if a <= 0 {
				continue
			}
			c := grund
			d := math.Hypot(fx-fn/2, fy-fn/2)
			w := math.Atan2(fn/2-fy, fx-fn/2)
			if math.Abs(d-fn*0.38) < fn*0.028 && w > -0.15 && w < math.Pi/2+0.15 {
				c = akzent
			}
			c.A = uint8(a * 255)
			z.SetNRGBA(x, y, c)
		}
	}
	f, _ := opentype.Parse(schriftDaten)
	face, _ := opentype.NewFace(f, &opentype.FaceOptions{Size: fn * 0.5, DPI: 72, Hinting: font.HintingNone})
	b, _ := font.BoundString(face, "W")
	bw, bh := b.Max.X-b.Min.X, b.Max.Y-b.Min.Y
	(&font.Drawer{Dst: z, Src: &image.Uniform{color.NRGBA{0x8E, 0x8E, 0x93, 0xFF}}, Face: face,
		Dot: fixed.Point26_6{X: fixed.I(n)/2 - bw/2 - b.Min.X, Y: fixed.I(n)/2 + bh/2 - b.Max.Y}}).DrawString("W")
	return z
}
