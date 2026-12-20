package bau

import (
	"archive/tar"
	"archive/zip"
	"bytes"
	"compress/gzip"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"strconv"
	"strings"

	"github.com/ulikunitz/xz"
)

// Datenordner: Einstellungen, heruntergeladene Werkzeuge, Arbeitsordner
func Datenordner() string {
	d, err := os.UserConfigDir()
	if err != nil {
		d = "."
	}
	p := filepath.Join(d, "WeeComp")
	os.MkdirAll(p, 0o755)
	return p
}

func exe(n string) string {
	if runtime.GOOS == "windows" {
		return n + ".exe"
	}
	return n
}

// ProgrammOrdner: Ordner der WeeComp-Programmdatei (dort liegen weecomp-gen und bausatz/)
func ProgrammOrdner() string {
	e, err := os.Executable()
	if err != nil {
		return "."
	}
	e, _ = filepath.EvalSymlinks(e)
	return filepath.Dir(e)
}

var clangVersion = regexp.MustCompile(`clang version (\d+)`)

func clangHauptversion(pfad string) int {
	out, err := exec.Command(pfad, "--version").Output()
	if err != nil {
		return 0
	}
	m := clangVersion.FindSubmatch(out)
	if m == nil {
		return 0
	}
	v, _ := strconv.Atoi(string(m[1]))
	return v
}

// ClangSuchen: eigenes LLVM im Datenordner, sonst System (mindestens Version 17 mit ld64.lld)
func ClangSuchen() string {
	kandidaten := []string{filepath.Join(Datenordner(), "llvm", "bin", exe("clang++"))}
	if runtime.GOOS == "windows" {
		kandidaten = append(kandidaten, `C:\Program Files\LLVM\bin\clang++.exe`)
	}
	if p, err := exec.LookPath(exe("clang++")); err == nil {
		kandidaten = append(kandidaten, p)
	}
	for _, k := range kandidaten {
		if _, err := os.Stat(k); err != nil {
			continue
		}
		if _, err := os.Stat(filepath.Join(filepath.Dir(k), exe("ld64.lld"))); err != nil {
			continue
		}
		if clangHauptversion(k) >= 17 {
			return k
		}
	}
	return ""
}

func RcodesignSuchen() string {
	p := filepath.Join(Datenordner(), "werkzeuge", exe("rcodesign"))
	if _, err := os.Stat(p); err == nil {
		return p
	}
	if p, err := exec.LookPath(exe("rcodesign")); err == nil {
		return p
	}
	return ""
}

type ghRelease struct {
	TagName string `json:"tag_name"`
	Assets  []struct {
		Name string `json:"name"`
		URL  string `json:"browser_download_url"`
		Size int64  `json:"size"`
	} `json:"assets"`
}

func ghReleases(ctx context.Context, repo string) ([]ghRelease, error) {
	req, _ := http.NewRequestWithContext(ctx, "GET", "https://api.github.com/repos/"+repo+"/releases?per_page=40", nil)
	req.Header.Set("User-Agent", "WeeComp")
	r, err := http.DefaultClient.Do(req)
	if err != nil {
		return nil, err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return nil, fmt.Errorf("GitHub: %s", r.Status)
	}
	var rel []ghRelease
	return rel, json.NewDecoder(r.Body).Decode(&rel)
}

// Laden: Datei mit Fortschritt herunterladen
func laden(ctx context.Context, url string, groesse int64, fortschritt func(float64)) ([]byte, error) {
	req, _ := http.NewRequestWithContext(ctx, "GET", url, nil)
	req.Header.Set("User-Agent", "WeeComp")
	r, err := http.DefaultClient.Do(req)
	if err != nil {
		return nil, err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return nil, fmt.Errorf("%s: %s", url, r.Status)
	}
	if groesse <= 0 {
		groesse = r.ContentLength
	}
	var buf bytes.Buffer
	b := make([]byte, 1<<20)
	for {
		n, err := r.Body.Read(b)
		buf.Write(b[:n])
		if groesse > 0 && fortschritt != nil {
			fortschritt(float64(buf.Len()) / float64(groesse))
		}
		if err == io.EOF {
			break
		}
		if err != nil {
			return nil, err
		}
	}
	return buf.Bytes(), nil
}

// LLVMLaden: offizielles LLVM-Release (Windows: clang+llvm-*-x86_64-pc-windows-msvc, Linux: LLVM-*-Linux-X64)
func LLVMLaden(ctx context.Context, fortschritt func(float64)) error {
	rel, err := ghReleases(ctx, "llvm/llvm-project")
	if err != nil {
		return err
	}
	muster := regexp.MustCompile(`^LLVM-\d+\.\d+\.\d+-Linux-X64\.tar\.xz$`)
	if runtime.GOOS == "windows" {
		muster = regexp.MustCompile(`^clang\+llvm-\d+\.\d+\.\d+-x86_64-pc-windows-msvc\.tar\.xz$`)
	}
	for _, r := range rel {
		for _, a := range r.Assets {
			if !muster.MatchString(a.Name) {
				continue
			}
			d, err := laden(ctx, a.URL, a.Size, func(f float64) { fortschritt(f * 0.8) })
			if err != nil {
				return err
			}
			ziel := filepath.Join(Datenordner(), "llvm")
			os.RemoveAll(ziel)
			xr, err := xz.NewReader(bytes.NewReader(d))
			if err != nil {
				return err
			}
			// nur bin/clang*, bin/ld64.lld, bin/lld und lib/clang (Header) entpacken
			if err := tarEntpacken(xr, ziel, 1, func(p string) bool {
				return strings.HasPrefix(p, "bin/clang") || strings.HasPrefix(p, "bin/ld64.lld") ||
					strings.HasPrefix(p, "bin/lld") || strings.HasPrefix(p, "lib/clang/")
			}); err != nil {
				return err
			}
			fortschritt(1)
			if ClangSuchen() == "" {
				return errors.New("LLVM unpacked, but clang++ is missing")
			}
			return nil
		}
	}
	return errors.New("no matching LLVM release found")
}

// RcodesignLaden: apple-codesign aus indygreg/apple-platform-rs
func RcodesignLaden(ctx context.Context, fortschritt func(float64)) error {
	rel, err := ghReleases(ctx, "indygreg/apple-platform-rs")
	if err != nil {
		return err
	}
	endung := "x86_64-unknown-linux-musl.tar.gz"
	if runtime.GOOS == "windows" {
		endung = "x86_64-pc-windows-msvc.zip"
	}
	for _, r := range rel {
		if !strings.HasPrefix(r.TagName, "apple-codesign/") {
			continue
		}
		for _, a := range r.Assets {
			if !strings.HasPrefix(a.Name, "apple-codesign-") || !strings.HasSuffix(a.Name, endung) {
				continue
			}
			d, err := laden(ctx, a.URL, a.Size, fortschritt)
			if err != nil {
				return err
			}
			ziel := filepath.Join(Datenordner(), "werkzeuge")
			os.MkdirAll(ziel, 0o755)
			name := exe("rcodesign")
			if strings.HasSuffix(a.Name, ".zip") {
				z, err := zip.NewReader(bytes.NewReader(d), int64(len(d)))
				if err != nil {
					return err
				}
				for _, f := range z.File {
					if filepath.Base(f.Name) == name {
						rc, _ := f.Open()
						b, _ := io.ReadAll(rc)
						rc.Close()
						return os.WriteFile(filepath.Join(ziel, name), b, 0o755)
					}
				}
			} else {
				gz, err := gzip.NewReader(bytes.NewReader(d))
				if err != nil {
					return err
				}
				tr := tar.NewReader(gz)
				for {
					h, err := tr.Next()
					if err != nil {
						break
					}
					if filepath.Base(h.Name) == name {
						b, _ := io.ReadAll(tr)
						return os.WriteFile(filepath.Join(ziel, name), b, 0o755)
					}
				}
			}
			return errors.New("rcodesign not in archive")
		}
	}
	return errors.New("no rcodesign release found")
}

// tarEntpacken: Symlinks werden als Kopie aufgelöst (Windows), strip = führende Pfadteile
func tarEntpacken(r io.Reader, ziel string, strip int, nehmen func(string) bool) error {
	tr := tar.NewReader(r)
	links := map[string]string{}
	for {
		h, err := tr.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			return err
		}
		teile := strings.Split(strings.TrimPrefix(h.Name, "./"), "/")
		if len(teile) <= strip {
			continue
		}
		rel := strings.Join(teile[strip:], "/")
		if rel == "" || (nehmen != nil && !nehmen(rel)) {
			continue
		}
		p := filepath.Join(ziel, filepath.FromSlash(rel))
		switch h.Typeflag {
		case tar.TypeDir:
			os.MkdirAll(p, 0o755)
		case tar.TypeReg:
			os.MkdirAll(filepath.Dir(p), 0o755)
			f, err := os.OpenFile(p, os.O_CREATE|os.O_WRONLY|os.O_TRUNC, os.FileMode(h.Mode)|0o600)
			if err != nil {
				return err
			}
			if _, err := io.Copy(f, tr); err != nil {
				f.Close()
				return err
			}
			f.Close()
		case tar.TypeSymlink, tar.TypeLink:
			ziel := h.Linkname
			if h.Typeflag == tar.TypeSymlink {
				ziel = filepath.Join(filepath.Dir(rel), h.Linkname)
			} else if t := strings.Split(h.Linkname, "/"); len(t) > strip {
				ziel = strings.Join(t[strip:], "/")
			}
			links[p] = filepath.Join(filepath.Dir(p), "") + "|" + filepath.ToSlash(filepath.Clean(ziel))
		}
	}
	// Links nach dem Entpacken als Kopien anlegen
	for p, v := range links {
		ziel2 := filepath.Join(ziel, filepath.FromSlash(strings.SplitN(v, "|", 2)[1]))
		kopieren(ziel2, p)
	}
	return nil
}

func kopieren(von, nach string) error {
	st, err := os.Stat(von)
	if err != nil {
		return err
	}
	if st.IsDir() {
		return filepath.Walk(von, func(p string, i os.FileInfo, err error) error {
			if err != nil {
				return err
			}
			rel, _ := filepath.Rel(von, p)
			z := filepath.Join(nach, rel)
			if i.IsDir() {
				return os.MkdirAll(z, 0o755)
			}
			return dateiKopieren(p, z, i.Mode())
		})
	}
	return dateiKopieren(von, nach, st.Mode())
}

func dateiKopieren(von, nach string, mode os.FileMode) error {
	os.MkdirAll(filepath.Dir(nach), 0o755)
	a, err := os.Open(von)
	if err != nil {
		return err
	}
	defer a.Close()
	b, err := os.OpenFile(nach, os.O_CREATE|os.O_WRONLY|os.O_TRUNC, mode|0o600)
	if err != nil {
		return err
	}
	defer b.Close()
	_, err = io.Copy(b, a)
	return err
}

// SDKImportieren: tvOS- bzw. iPhoneOS-SDK (ios) aus Ordner oder Archiv (.tar.gz/.tar.xz/.tar) in den Datenordner
func SDKImportieren(quelle string, ios bool) (string, error) {
	ziel := filepath.Join(Datenordner(), "sdk", "AppleTVOS.sdk")
	if ios {
		ziel = filepath.Join(Datenordner(), "sdk-ios", "iPhoneOS.sdk")
	}
	os.RemoveAll(filepath.Dir(ziel))
	st, err := os.Stat(quelle)
	if err != nil {
		return "", err
	}
	if st.IsDir() {
		if err := kopieren(quelle, ziel); err != nil {
			return "", err
		}
	} else {
		f, err := os.Open(quelle)
		if err != nil {
			return "", err
		}
		defer f.Close()
		var r io.Reader = f
		switch {
		case strings.HasSuffix(quelle, ".gz") || strings.HasSuffix(quelle, ".tgz"):
			if r, err = gzip.NewReader(f); err != nil {
				return "", err
			}
		case strings.HasSuffix(quelle, ".xz"):
			if r, err = xz.NewReader(f); err != nil {
				return "", err
			}
		}
		if err := tarEntpacken(r, ziel, 1, nil); err != nil {
			return "", err
		}
	}
	if !SDKGueltig(ziel) {
		if ios {
			return "", errors.New("not an iOS SDK")
		}
		return "", errors.New("not a tvOS SDK")
	}
	return ziel, nil
}

func SDKGueltig(p string) bool {
	_, e1 := os.Stat(filepath.Join(p, "SDKSettings.plist"))
	_, e2 := os.Stat(filepath.Join(p, "System", "Library", "Frameworks", "UIKit.framework"))
	return e1 == nil && e2 == nil
}
