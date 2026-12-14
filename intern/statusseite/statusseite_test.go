package statusseite

import (
	"strings"
	"testing"
)

func TestMenues(t *testing.T) {
	pfade := []string{"Scene/UI/Title_G.szs", "Scene/UI/Title.szs", "Scene/UI/Font.szs", "Scene/UI/MenuSingle_E.szs",
		"res/Layout/clctres.arc", "res/LayoutRevo/clctresR.arc", "res/Layout/msgres00.arc", "data/x.bin"}
	got := strings.Join(Menues("RMCP01", pfade), ",")
	if got != "Press A screen,Singleplayer race type screen" {
		t.Fatal(got)
	}
	if got := strings.Join(Menues("RZDP01", []string{"res/Layout/optres.arc", "res/LayoutRevo/optresR.arc", "res/Layout/zzz.arc"}), ","); got != "Options" {
		t.Fatal(got)
	}
	if got := Menues("XXXX01", nil); len(got) != len(allgemein) {
		t.Fatal(got)
	}
}

func TestZusammenfuehren(t *testing.T) {
	alt := "# X\n\n| Feature | Status |\n|---|---|\n| Building IPAs | 🟣 Untested |\n| In race | 🟡 slow |\n| Hand | 🔴 Not Working |\n"
	s := Seite("X", "RMCP01", []string{"Scene/UI/Race.szs", "Scene/UI/Globe.szs"}, alt)
	for _, w := range []string{"| Building IPAs | 🟢 Working |", "| In race | 🟡 slow |", "| Hand | 🔴 Not Working |", "| Online (Wi-Fi) | 🟣 Untested |"} {
		if !strings.Contains(s, w) {
			t.Fatal(w, "\n", s)
		}
	}
	if strings.Count(s, "In race") != 1 {
		t.Fatal(s)
	}
}
