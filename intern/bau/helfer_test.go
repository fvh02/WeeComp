package bau

import (
	"bytes"
	"context"
	"net/http"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"testing"
)

// Helfer kompiliert dasselbe Objekt wie lokal; verbotene Schalter werden abgelehnt
func TestHelfer(t *testing.T) {
	clang, err := exec.LookPath("clang++")
	if err != nil {
		t.Skip("no clang")
	}
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	if err := HelferAn(clang); err != nil {
		t.Fatal(err)
	}
	defer HelferAn("")
	d := t.TempDir()
	q := filepath.Join(d, "probe.cpp")
	os.WriteFile(q, []byte("#define N 7\nstatic int f(int x){return x*N;}\nint g(int y){return f(y)+1;}\n"), 0o644)
	flags := []string{"--target=arm64-apple-tvos17.0", "-DX=1", "-I" + d, "-O2", "-std=c++23", "-flto=thin", "-w"}
	h := HelferInfo{Adresse: "127.0.0.1:" + strconv.Itoa(HelferPort)}

	lokal := filepath.Join(d, "lokal.o")
	if out, err := exec.Command(clang, append(flags, "-c", q, "-o", lokal)...).CombinedOutput(); err != nil {
		t.Fatal(err, string(out))
	}
	fern := filepath.Join(d, "fern.o")
	if err := fernKompilieren(context.Background(), h, clang, flags, "", "", q, fern); err != nil {
		t.Fatal(err)
	}
	a, _ := os.ReadFile(lokal)
	b, _ := os.ReadFile(fern)
	if !bytes.Equal(a, b) {
		t.Fatalf("object differs: %d vs %d bytes", len(a), len(b))
	}

	// mit PGO-Profil: wird einmal hochgeladen (409 → PUT), Objekt wieder gleich
	prof := filepath.Join(d, "p.profdata")
	os.WriteFile(prof+".txt", []byte("# IR level Instrumentation Flag\n:ir\n_Z1gi\n1\n1\n100\n"), 0o644)
	if out, err := exec.Command(filepath.Join(filepath.Dir(clang), "llvm-profdata"), "merge", "-o", prof, prof+".txt").CombinedOutput(); err != nil {
		t.Fatal(err, string(out))
	}
	pflags := append(flags, "-fprofile-use="+prof)
	if out, err := exec.Command(clang, append(pflags, "-c", q, "-o", lokal)...).CombinedOutput(); err != nil {
		t.Fatal(err, string(out))
	}
	if err := fernKompilieren(context.Background(), h, clang, pflags, prof, dateiHash(prof), q, fern); err != nil {
		t.Fatal(err)
	}
	a, _ = os.ReadFile(lokal)
	b, _ = os.ReadFile(fern)
	if !bytes.Equal(a, b) {
		t.Fatalf("object with profile differs: %d vs %d bytes", len(a), len(b))
	}

	for _, boese := range []string{"-fplugin=/tmp/x.so", "-Xclang", "-o/tmp/x", "@/etc/passwd", "-fprofile-use=/etc/passwd"} {
		req, _ := http.NewRequest("POST", "http://"+h.Adresse+"/kompilieren?name=a.cpp", nil)
		req.Header.Set("X-Flags", `["`+boese+`"]`)
		r, err := http.DefaultClient.Do(req)
		if err != nil || r.StatusCode != 400 {
			t.Errorf("%s accepted", boese)
		}
	}
	for _, name := range []string{"../a.cpp", "a.o", "/a.cpp"} {
		r, err := http.Post("http://"+h.Adresse+"/kompilieren?name="+url.QueryEscape(name), "", nil)
		if err != nil || r.StatusCode != 400 {
			t.Errorf("name %s accepted", name)
		}
	}
}
