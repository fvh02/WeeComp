//go:build live

package bau

import (
	"bytes"
	"context"
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"testing"
	"time"
)

// echte Datei: WEECOMP_KIT, WEECOMP_SDK, WEECOMP_PROFIL, WEECOMP_Q
func TestHelferEcht(t *testing.T) {
	kit := &Bausatz{Ordner: os.Getenv("WEECOMP_KIT"), Profil: os.Getenv("WEECOMP_PROFIL")}
	d, _ := os.ReadFile(filepath.Join(kit.Ordner, "bausatz.json"))
	var bj struct{ Compile []string }
	if err := json.Unmarshal(d, &bj); err != nil {
		t.Fatal(err)
	}
	flags := kit.ersetzen(bj.Compile, os.Getenv("WEECOMP_SDK"))
	h := HelferInfo{Adresse: "127.0.0.1:" + strconv.Itoa(HelferPort)}
	if l := HelferSuchen(context.Background()); len(l) > 0 {
		h = l[0] // laufender Helfer im LAN (Rechenhelfer-App)
		t.Log("found", l)
	} else {
		t.Setenv("XDG_CONFIG_HOME", t.TempDir())
		if err := HelferAn("clang++"); err != nil {
			t.Fatal(err)
		}
		defer HelferAn("")
	}
	q := os.Getenv("WEECOMP_Q")
	o := t.TempDir()
	s := time.Now()
	if out, err := exec.Command("clang++", append(append([]string{}, flags...), "-c", q, "-o", o+"/lokal.o")...).CombinedOutput(); err != nil {
		t.Fatal(err, string(out))
	}
	t.Log("local", time.Since(s))
	s = time.Now()
	if err := fernKompilieren(context.Background(), h, "clang++", flags, kit.Profil, dateiHash(kit.Profil), q, o+"/fern.o"); err != nil {
		t.Fatal(err)
	}
	t.Log("remote", time.Since(s))
	x, _ := os.ReadFile(o + "/lokal.o")
	y, _ := os.ReadFile(o + "/fern.o")
	if !bytes.Equal(x, y) {
		os.WriteFile("/tmp/lokal.o", x, 0o644)
		os.WriteFile("/tmp/fern.o", y, 0o644)
		t.Fatalf("differs %d vs %d", len(x), len(y))
	}
	t.Log("identical", len(x))
}
