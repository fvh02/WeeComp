package bau

import (
	"bytes"
	"errors"
	"os"
	"strings"

	"howett.net/plist"
)

type Profil struct {
	Name         string
	Team         string
	AppID        string // ohne Team, ggf. mit *
	Entitlements map[string]any
	Ablauf       string
	TVOS         bool
}

// ProfilLesen: eingebettete Plist aus der CMS-Hülle der .mobileprovision
func ProfilLesen(pfad string) (*Profil, error) {
	d, err := os.ReadFile(pfad)
	if err != nil {
		return nil, err
	}
	a, e := bytes.Index(d, []byte("<?xml")), bytes.Index(d, []byte("</plist>"))
	if a < 0 || e < 0 {
		return nil, errors.New("not a provisioning profile")
	}
	var p struct {
		Name                  string         `plist:"Name"`
		TeamIdentifier        []string       `plist:"TeamIdentifier"`
		Entitlements          map[string]any `plist:"Entitlements"`
		ExpirationDate        any            `plist:"ExpirationDate"`
		Platform              []string       `plist:"Platform"`
	}
	if _, err := plist.Unmarshal(d[a:e+8], &p); err != nil {
		return nil, err
	}
	if len(p.TeamIdentifier) == 0 {
		return nil, errors.New("profile without team")
	}
	pr := &Profil{Name: p.Name, Team: p.TeamIdentifier[0], Entitlements: p.Entitlements}
	if ai, ok := p.Entitlements["application-identifier"].(string); ok {
		pr.AppID = strings.TrimPrefix(ai, pr.Team+".")
	}
	for _, x := range p.Platform {
		if x == "tvOS" {
			pr.TVOS = true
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
