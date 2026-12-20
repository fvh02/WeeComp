//go:build live

package appletv

import "testing"

// USBMUXD_SOCKET_ADDRESS=/run/user/1000/netmuxd.sock go test -tags live -run IPad ./intern/appletv
func TestIPadSuchen(t *testing.T) {
	g, err := IPadSuchen()
	if err != nil {
		t.Fatal(err)
	}
	t.Log(g.UDID, g.Eintrag.Properties.ConnectionType)
}
