//go:build live

package appletv

import (
	"context"
	"os"
	"testing"
	"time"

	"github.com/danielpaulus/go-ios/ios/installationproxy"
	"howett.net/plist"
)

// WEECOMP_PMD3=<remote_*.plist> WEECOMP_HOSTID=<uuid> WEECOMP_GERAET=<id> go test -tags live -run Tunnel -v
func TestTunnelLive(t *testing.T) {
	d, err := os.ReadFile(os.Getenv("WEECOMP_PMD3"))
	if err != nil {
		t.Skip(err)
	}
	var rec struct {
		Priv []byte `plist:"private_key"`
	}
	if _, err := plist.Unmarshal(d, &rec); err != nil {
		t.Fatal(err)
	}
	k := &Kopplung{HostID: os.Getenv("WEECOMP_HOSTID"), Schluessel: rec.Priv, GeraetID: os.Getenv("WEECOMP_GERAET")}
	ctx, stop := context.WithTimeout(context.Background(), 30*time.Second)
	defer stop()
	g, err := Verbinden(ctx, k)
	if err != nil {
		t.Fatal(err)
	}
	defer g.Schliessen()
	t.Logf("UDID %s via %s", g.UDID, k.Adresse)
	ip, err := installationproxy.New(g.Eintrag)
	if err != nil {
		t.Fatal(err)
	}
	apps, err := ip.BrowseUserApps()
	if err != nil {
		t.Fatal(err)
	}
	for _, a := range apps {
		t.Logf("App %s", a.CFBundleIdentifier())
	}
}
