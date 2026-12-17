// Package symbol erzeugt aus dem Cover eines Spiels das tvOS-App-Symbol (Ebenen), Top-Shelf-Bilder
// und das Startbild-Cover. Oben rechts auf der Hülle steht „WeeComp“ statt des Konsolen-Logos.
package symbol

import (
	_ "embed"
	"image"
	"image/color"
	stddraw "image/draw"

	"golang.org/x/image/draw"
)

//go:embed VarelaRound-Regular.ttf
var schriftDaten []byte

// Vorderseite: aus einer ganzen Hülle (Rückseite | Rücken | Vorderseite) die Vorderseite
func Vorderseite(img image.Image) image.Image {
	b := img.Bounds()
	if b.Dx() <= b.Dy() {
		return img
	}
	x0 := b.Min.X + b.Dx()*527/1000
	z := image.NewNRGBA(image.Rect(0, 0, b.Max.X-x0, b.Dy()))
	stddraw.Draw(z, z.Bounds(), img, image.Pt(x0, b.Min.Y), stddraw.Src)
	return z
}

// MitWeeComp: Logos im Kopfstreifen und unten rechts entfernen, App-Symbol an die Stelle des Konsolen-Logos
func MitWeeComp(vorn image.Image) *image.NRGBA {
	b := vorn.Bounds()
	z := image.NewNRGBA(image.Rect(0, 0, b.Dx(), b.Dy()))
	stddraw.Draw(z, z.Bounds(), vorn, b.Min, stddraw.Src)
	w, h := float64(b.Dx()), float64(b.Dy())
	feld := image.Rect(int(w*0.63), int(h*0.008), int(w*0.985), int(h*0.088))
	// Grundfarbe des Streifens links neben dem Logo
	grund := z.NRGBAAt(int(w*0.60), int(h*0.045))
	// Konsolen-Logo: nur dessen eigene Pixel entfernen; Schwung-Linie und Bildkante bleiben
	seite := int(float64(feld.Dy()) * 1.02)
	mx, my := feld.Max.X-seite/2-int(w*0.02), feld.Min.Y+feld.Dy()/2
	if logo, ok := logoEntfernen(z, image.Rect(int(w*0.55), 0, b.Dx(), int(h*0.15)), grund); ok {
		mx, my = (logo.Min.X+logo.Max.X)/2, (logo.Min.Y+logo.Max.Y)/2
		seite = min(seite, logo.Dy()*5/4)
	}
	// App-Symbol an die Stelle des Logos
	sym := AppSymbol(seite * 4)
	klein := image.NewNRGBA(image.Rect(0, 0, seite, seite))
	draw.CatmullRom.Scale(klein, klein.Bounds(), sym, sym.Bounds(), draw.Src, nil)
	x0 := min(mx-seite/2, b.Dx()-seite-int(w*0.01))
	y0 := max(my-seite/2, int(h*0.006))
	stddraw.Draw(z, image.Rect(x0, y0, x0+seite, y0+seite), klein, image.Point{}, stddraw.Over)

	// Abzeichen oben links (Online-Logo, kräftig blau): Umriss der blauen Fläche plus Rand,
	// mit der Streifenfarbe füllen
	suche := image.Rect(int(w*0.005), int(h*0.004), int(w*0.2), int(h*0.12))
	if bb, ok := blauFlaeche(z, suche); ok {
		rand := bb.Dy() / 6
		ausmischen(z, bb.Inset(-rand))
	}
	// Herstellerlogo unten rechts: aus den Rändern mischen
	ausmischen(z, image.Rect(int(w*0.779), int(h*0.912), int(w*0.992), int(h*0.992)))
	return z
}

func skalieren(src image.Image, w, h int, r image.Rectangle) *image.NRGBA {
	z := image.NewNRGBA(image.Rect(0, 0, w, h))
	draw.CatmullRom.Scale(z, z.Bounds(), src, r, draw.Src, nil)
	return z
}

// hinten: Vorderseite füllend (Ausschnitt um die obere Mitte), unscharf, dunkler
func hinten(vorn image.Image, w, h int) *image.NRGBA {
	b := vorn.Bounds()
	ch := b.Dx() * h / w
	y0 := b.Min.Y + (b.Dy()-ch)*35/100
	klein := skalieren(vorn, max(1, w/14), max(1, h/14), image.Rect(b.Min.X, y0, b.Max.X, y0+ch))
	z := image.NewNRGBA(image.Rect(0, 0, w, h))
	draw.BiLinear.Scale(z, z.Bounds(), klein, klein.Bounds(), draw.Src, nil)
	for i := 0; i < len(z.Pix); i += 4 {
		for k := 0; k < 3; k++ {
			z.Pix[i+k] = uint8(float64(z.Pix[i+k]) * 0.55)
		}
	}
	return z
}

// huelle: Hülle mit Höhe anteil·h mittig, weicher Schatten, sonst transparent
func huelle(vorn image.Image, w, h int, anteil float64) *image.NRGBA {
	b := vorn.Bounds()
	ch := int(float64(h) * anteil)
	cw := ch * b.Dx() / b.Dy()
	x0, y0 := (w-cw)/2, (h-ch)/2
	z := image.NewNRGBA(image.Rect(0, 0, w, h))
	s := max(2, h/40)
	for y := max(0, y0-s); y < min(h, y0+ch+2*s); y++ {
		for x := max(0, x0-s); x < min(w, x0+cw+s); x++ {
			dx := max(0, max(x0-x, x-(x0+cw-1)))
			dy := max(0, max(y0+s/2-y, y-(y0+ch-1+s)))
			if d := float64(max(dx, dy)) / float64(s); d < 1 {
				z.SetNRGBA(x, y, color.NRGBA{0, 0, 0, uint8(150 * (1 - d))})
			}
		}
	}
	stddraw.Draw(z, image.Rect(x0, y0, x0+cw, y0+ch), skalieren(vorn, cw, ch, b), image.Point{}, stddraw.Over)
	return z
}

func ueber(a, b *image.NRGBA) *image.NRGBA {
	z := image.NewNRGBA(a.Bounds())
	stddraw.Draw(z, z.Bounds(), a, image.Point{}, stddraw.Src)
	stddraw.Draw(z, z.Bounds(), b, image.Point{}, stddraw.Over)
	return z
}

// Bilder: alle Renditionen für die Assets.car-Vorlage
func Bilder(vorn image.Image) map[string]image.Image {
	m := map[string]image.Image{}
	for _, s := range []int{1, 2} {
		suf := map[int]string{1: "", 2: "@2x"}[s]
		m["Front"+suf+".png"] = huelle(vorn, 400*s, 240*s, 0.86)
		m["Back"+suf+".png"] = hinten(vorn, 400*s, 240*s)
		m["TopShelf"+suf+".png"] = ueber(hinten(vorn, 1920*s, 720*s), huelle(vorn, 1920*s, 720*s, 0.84))
		m["TopShelfWide"+suf+".png"] = ueber(hinten(vorn, 2320*s, 720*s), huelle(vorn, 2320*s, 720*s, 0.84))
	}
	m["ZZZZFlattenedImage-1.1.0-gamut0"] = ueber(hinten(vorn, 400, 240), huelle(vorn, 400, 240, 0.86))
	m["ZZZZRadiosityImage-1.0.0"] = hinten(vorn, 480, 320)
	return m
}

// Startbild: Cover fürs Startmenü der App (Höhe 900 px)
func Startbild(vorn image.Image) *image.NRGBA {
	b := vorn.Bounds()
	h := 900
	return skalieren(vorn, h*b.Dx()/b.Dy(), h, b)
}

// blauFlaeche: Umriss der kräftig blauen Pixel in r (mindestens 2 % der Fläche)
func blauFlaeche(z *image.NRGBA, r image.Rectangle) (image.Rectangle, bool) {
	r = r.Intersect(z.Bounds())
	bb := image.Rectangle{}
	n := 0
	for y := r.Min.Y; y < r.Max.Y; y++ {
		for x := r.Min.X; x < r.Max.X; x++ {
			c := z.NRGBAAt(x, y)
			if c.B > 170 && int(c.B) > int(c.R)+70 && int(c.B) > int(c.G)+10 {
				n++
				bb = bb.Union(image.Rect(x, y, x+1, y+1))
			}
		}
	}
	// nur ein kompaktes, ungefähr rundes Abzeichen
	ok := n > r.Dx()*r.Dy()/50 && bb.Dx() < r.Dx() && float64(bb.Dx()) < float64(bb.Dy())*1.6
	return bb, ok
}

func uebermalenFarbe(z *image.NRGBA, r image.Rectangle, c color.NRGBA) {
	r = r.Intersect(z.Bounds())
	stddraw.Draw(z, r, &image.Uniform{c}, image.Point{}, stddraw.Src)
}

// ausmischen: jedes Pixel aus den vier Rändern (je 4 px gemittelt), gewichtet nach Nähe;
// Ränder außerhalb des Bildes zählen nicht
func ausmischen(z *image.NRGBA, r image.Rectangle) {
	b := z.Bounds()
	r = r.Intersect(b)
	mittel := func(x0, y0, x1, y1 int) (c [3]float64, ok bool) {
		n := 0.0
		for y := max(y0, b.Min.Y); y < min(y1, b.Max.Y); y++ {
			for x := max(x0, b.Min.X); x < min(x1, b.Max.X); x++ {
				p := z.NRGBAAt(x, y)
				c[0] += float64(p.R)
				c[1] += float64(p.G)
				c[2] += float64(p.B)
				n++
			}
		}
		if n == 0 {
			return c, false
		}
		for i := range c {
			c[i] /= n
		}
		return c, true
	}
	for y := r.Min.Y; y < r.Max.Y; y++ {
		for x := r.Min.X; x < r.Max.X; x++ {
			var sum [3]float64
			gew := 0.0
			add := func(c [3]float64, ok bool, d int) {
				if !ok {
					return
				}
				g := 1 / float64(d*d+1)
				for i := range sum {
					sum[i] += c[i] * g
				}
				gew += g
			}
			c, ok := mittel(r.Min.X-6, y-1, r.Min.X-2, y+2)
			add(c, ok && r.Min.X-2 > b.Min.X, x-r.Min.X+2)
			c, ok = mittel(r.Max.X+1, y-1, r.Max.X+5, y+2)
			add(c, ok && r.Max.X+1 < b.Max.X, r.Max.X-x+1)
			c, ok = mittel(x-1, r.Min.Y-6, x+2, r.Min.Y-2)
			add(c, ok && r.Min.Y-2 > b.Min.Y, y-r.Min.Y+2)
			c, ok = mittel(x-1, r.Max.Y+1, x+2, r.Max.Y+5)
			add(c, ok && r.Max.Y+1 < b.Max.Y, r.Max.Y-y+1)
			if gew > 0 {
				z.SetNRGBA(x, y, color.NRGBA{uint8(sum[0]/gew + 0.5), uint8(sum[1]/gew + 0.5), uint8(sum[2]/gew + 0.5), 255})
			}
		}
	}
}

// logoEntfernen: zusammenhängende dunkle Flecken in r, die keinen Rand von r berühren (Logo, „TM“),
// mit der Grundfarbe füllen. Was an den Rand reicht (Schwung-Linie, Bild unter dem Streifen), bleibt.
func logoEntfernen(z *image.NRGBA, r image.Rectangle, grund color.NRGBA) (image.Rectangle, bool) {
	r = r.Intersect(z.Bounds())
	W, H := r.Dx(), r.Dy()
	dunkel := make([]bool, W*H)
	for y := 0; y < H; y++ {
		for x := 0; x < W; x++ {
			c := z.NRGBAAt(r.Min.X+x, r.Min.Y+y)
			d := func(a, b uint8) int { return max(int(a)-int(b), int(b)-int(a)) }
			dunkel[y*W+x] = d(c.R, grund.R)+d(c.G, grund.G)+d(c.B, grund.B) > 24
		}
	}
	marke := make([]int, W*H) // 0 = unbesucht, 1 = Logo, 2 = bleibt
	type fleck struct {
		pixel []int
		bb    image.Rectangle
	}
	var flecken []fleck
	var stapel []int
	for start := range dunkel {
		if !dunkel[start] || marke[start] != 0 {
			continue
		}
		var teil []int
		rand := false
		bb := image.Rectangle{}
		stapel = append(stapel[:0], start)
		marke[start] = 2
		for len(stapel) > 0 {
			i := stapel[len(stapel)-1]
			stapel = stapel[:len(stapel)-1]
			teil = append(teil, i)
			x, y := i%W, i/W
			if x == 0 || y == 0 || x == W-1 || y == H-1 {
				rand = true
			}
			bb = bb.Union(image.Rect(x, y, x+1, y+1))
			for dy := -1; dy <= 1; dy++ {
				for dx := -1; dx <= 1; dx++ {
					nx, ny := x+dx, y+dy
					if nx < 0 || ny < 0 || nx >= W || ny >= H {
						continue
					}
					if j := ny*W + nx; dunkel[j] && marke[j] == 0 {
						marke[j] = 2
						stapel = append(stapel, j)
					}
				}
			}
		}
		if !rand && bb.Dx() < W/2 && bb.Dy() < H*3/4 {
			flecken = append(flecken, fleck{teil, bb})
		}
	}
	// Logo = größter Fleck und was direkt daneben liegt („TM“); lose Reste der Linie bleiben
	groesst := -1
	for i, f := range flecken {
		if groesst < 0 || len(f.pixel) > len(flecken[groesst].pixel) {
			groesst = i
		}
	}
	if groesst < 0 || len(flecken[groesst].pixel) < 40 {
		return image.Rectangle{}, false
	}
	// Nachbarn (Buchstaben, i-Punkte, „TM“) schrittweise hinzunehmen: Abstand höchstens die halbe Logohöhe
	abstand := flecken[groesst].bb.Dy() / 2
	logo := flecken[groesst].bb
	dabei := make([]bool, len(flecken))
	dabei[groesst] = true
	for weiter := true; weiter; {
		weiter = false
		for i, f := range flecken {
			if !dabei[i] && f.bb.Overlaps(logo.Inset(-abstand)) {
				dabei[i], weiter = true, true
				logo = logo.Union(f.bb)
			}
		}
	}
	for i, f := range flecken {
		if dabei[i] {
			for _, p := range f.pixel {
				marke[p] = 1
			}
		}
	}
	// Logo-Pixel plus 2 px Saum (Kantenglättung) füllen, außer an Pixeln, die bleiben
	for y := 0; y < H; y++ {
		for x := 0; x < W; x++ {
			if marke[y*W+x] == 2 {
				continue
			}
			nahLogo, nahBleibt := false, false
			for dy := -2; dy <= 2; dy++ {
				for dx := -2; dx <= 2; dx++ {
					nx, ny := x+dx, y+dy
					if nx < 0 || ny < 0 || nx >= W || ny >= H {
						continue
					}
					switch marke[ny*W+nx] {
					case 1:
						nahLogo = true
					case 2:
						if dx*dx+dy*dy <= 2 {
							nahBleibt = true
						}
					}
				}
			}
			if nahLogo && !nahBleibt {
				z.SetNRGBA(r.Min.X+x, r.Min.Y+y, grund)
			}
		}
	}
	return logo.Add(r.Min), true
}

// IOSBilder: App-Symbole für iPhone und iPad (lose PNGs, CFBundleIconFiles)
func IOSBilder(vorn image.Image) map[string]image.Image {
	m := map[string]image.Image{}
	for name, n := range map[string]int{
		"AppIcon60x60@2x.png":          120,
		"AppIcon60x60@3x.png":          180,
		"AppIcon76x76@2x~ipad.png":     152,
		"AppIcon83.5x83.5@2x~ipad.png": 167,
	} {
		m[name] = ueber(hinten(vorn, n, n), huelle(vorn, n, n, 0.86))
	}
	return m
}
