package bau

import (
	"archive/zip"
	"bytes"
	"errors"
	"io"
	"os"
	"strings"
	"time"

	"howett.net/plist"
)

type Profil struct {
	Name         string
	Team         string
	AppID        string // ohne Team, ggf. mit *
	Entitlements map[string]any
	Ablauf       time.Time
	TVOS         bool
	IOS          bool
}

// ProfilLesen: eingebettete Plist aus der CMS-Hülle der .mobileprovision
func ProfilLesen(pfad string) (*Profil, error) {
	d, err := os.ReadFile(pfad)
	if err != nil {
		return nil, err
	}
	return profilAus(d)
}

// IPAProfil: eingebettetes Profil einer fertigen IPA (für den Ablauf der Signatur)
func IPAProfil(ipa string) (*Profil, error) {
	z, err := zip.OpenReader(ipa)
	if err != nil {
		return nil, err
	}
	defer z.Close()
	for _, f := range z.File {
		if strings.HasSuffix(f.Name, ".app/embedded.mobileprovision") && strings.Count(f.Name, "/") == 2 {
			r, err := f.Open()
			if err != nil {
				return nil, err
			}
			d, err := io.ReadAll(r)
			r.Close()
			if err != nil {
				return nil, err
			}
			return profilAus(d)
		}
	}
	return nil, errors.New("IPA without profile")
}

func profilAus(d []byte) (*Profil, error) {
	a, e := bytes.Index(d, []byte("<?xml")), bytes.Index(d, []byte("</plist>"))
	if a < 0 || e < 0 {
		return nil, errors.New("not a provisioning profile")
	}
	var p struct {
		Name           string         `plist:"Name"`
		TeamIdentifier []string       `plist:"TeamIdentifier"`
		Entitlements   map[string]any `plist:"Entitlements"`
		ExpirationDate time.Time      `plist:"ExpirationDate"`
		Platform       []string       `plist:"Platform"`
	}
	if _, err := plist.Unmarshal(d[a:e+8], &p); err != nil {
		return nil, err
	}
	if len(p.TeamIdentifier) == 0 {
		return nil, errors.New("profile without team")
	}
	pr := &Profil{Name: p.Name, Team: p.TeamIdentifier[0], Entitlements: p.Entitlements, Ablauf: p.ExpirationDate}
	if ai, ok := p.Entitlements["application-identifier"].(string); ok {
		pr.AppID = strings.TrimPrefix(ai, pr.Team+".")
	}
	for _, x := range p.Platform {
		if x == "tvOS" {
			pr.TVOS = true
		}
		if x == "iOS" {
			pr.IOS = true
		}
	}
	return pr, nil
}

// BundleID: Platzhalter-Profil → <präfix>.<spiel-id>, sonst die feste ID des Profils
func (p *Profil) BundleID(spiel string) string {
	if strings.HasSuffix(p.AppID, "*") {
		pre := strings.TrimSuffix(p.AppID, "*")
		if pre == "" {
			pre = "io.weecomp."
		}
		return pre + spiel
	}
	return p.AppID
}
