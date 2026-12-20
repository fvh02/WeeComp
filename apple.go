package main

// Apple TV koppeln, IPA installieren, Zertifikatsanfrage ohne Mac

import (
	"context"
	"crypto/rand"
	"crypto/rsa"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/json"
	"encoding/pem"
	"errors"
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"sync"
	"time"

	"weecomp/intern/appletv"
	"weecomp/intern/bau"
)

var (
	appleMu     sync.Mutex
	kopplung    *appletv.Kopplung
	koppelt     string // "" | "suche" | "code"
	pinKanal    chan string
	koppelnStop context.CancelFunc
	tvBelegt    sync.Mutex // eine Verbindung zum Apple TV gleichzeitig
)

func kopplungPfad() string { return filepath.Join(bau.Datenordner(), "appletv.json") }

func appleLaden() {
	kopplung = appletv.Laden(kopplungPfad())
}

func appleZustand() map[string]any {
	appleMu.Lock()
	defer appleMu.Unlock()
	return map[string]any{
		"tv": map[string]any{"name": kopplung.Name, "udid": kopplung.UDID, "gekoppelt": kopplung.GeraetID != "", "koppelt": koppelt},
	}
}

func appleSenden() { events.senden("werkzeuge", werkzeugZustand()) }

func appleRouten(api func(string, func(http.ResponseWriter, *http.Request))) {
	api("/api/appletv/koppeln", func(w http.ResponseWriter, r *http.Request) {
		if ctx := koppelnStarten(); ctx != nil {
			go koppeln(ctx)
		}
		w.WriteHeader(204)
	})

	api("/api/appletv/code", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Code string }
		json.NewDecoder(r.Body).Decode(&x)
		appleMu.Lock()
		k := pinKanal
		appleMu.Unlock()
		select {
		case k <- x.Code:
		case <-time.After(time.Second):
		}
		w.WriteHeader(204)
	})

	api("/api/appletv/abbrechen", func(w http.ResponseWriter, r *http.Request) {
		appleMu.Lock()
		if koppelnStop != nil {
			koppelnStop()
		}
		appleMu.Unlock()
		w.WriteHeader(204)
	})

	api("/api/ipad/installieren", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Pfad, IPA string }
		json.NewDecoder(r.Body).Decode(&x)
		go installierenIPad(x.Pfad, x.IPA)
		w.WriteHeader(204)
	})
	api("/api/installieren", func(w http.ResponseWriter, r *http.Request) {
		var x struct{ Pfad, IPA string }
		json.NewDecoder(r.Body).Decode(&x)
		go installieren(x.Pfad, x.IPA)
		w.WriteHeader(204)
	})
}

// koppelnStarten: nil, wenn schon gekoppelt wird
func koppelnStarten() context.Context {
	appleMu.Lock()
	defer appleMu.Unlock()
	if koppelt != "" {
		return nil
	}
	ctx, stop := context.WithTimeout(context.Background(), 5*time.Minute)
	koppelt, pinKanal, koppelnStop = "suche", make(chan string), stop
	go appleSenden()
	return ctx
}

func koppeln(ctx context.Context) error {
	appleMu.Lock()
	k := pinKanal
	neu := *kopplung
	appleMu.Unlock()
	tvBelegt.Lock()
	err := appletv.Koppeln(ctx, &neu, func(name string) (string, error) {
		appleMu.Lock()
		koppelt = "code"
		appleMu.Unlock()
		appleSenden()
		select {
		case c := <-k:
			return c, nil
		case <-ctx.Done():
			return "", ctx.Err()
		}
	})
	if err == nil {
		// UDID gleich holen: wird zum Registrieren bei Apple gebraucht
		time.Sleep(2 * time.Second)
		var g *appletv.Geraet
		if g, err = appletv.Verbinden(ctx, &neu); err == nil {
			g.Schliessen()
		}
	}
	tvBelegt.Unlock()
	appleMu.Lock()
	if err == nil {
		*kopplung = neu
		kopplung.Speichern(kopplungPfad())
	}
	koppelnStop()
	koppelt, pinKanal, koppelnStop = "", nil, nil
	appleMu.Unlock()
	if err != nil && ctx.Err() != context.Canceled {
		events.senden("fehler", "Apple TV: "+err.Error())
	}
	appleSenden()
	return err
}

func installMelden(pfad, text string, fertig bool, fehler string) {
	events.senden("installieren", map[string]any{"pfad": pfad, "text": text, "fertig": fertig, "fehler": fehler})
}

func installieren(pfad, ipa string) {
	if p, err := bau.IPAProfil(ipa); err == nil && time.Until(p.Ablauf) < time.Hour {
		installMelden(pfad, "", false, "Signature expired. Rebuild IPA")
		return
	}
	// noch nicht gekoppelt: erst koppeln, danach direkt weiter
	appleMu.Lock()
	gekoppelt := kopplung.GeraetID != ""
	appleMu.Unlock()
	if !gekoppelt {
		ctx := koppelnStarten()
		if ctx == nil {
			installMelden(pfad, "", false, "Pairing in progress")
			return
		}
		installMelden(pfad, "Pairing", false, "")
		if err := koppeln(ctx); err != nil {
			installMelden(pfad, "", false, "Not paired")
			return
		}
	}
	if !tvBelegt.TryLock() {
		installMelden(pfad, "", false, "Apple TV busy")
		return
	}
	defer tvBelegt.Unlock()
	installMelden(pfad, "Connecting", false, "")
	appleMu.Lock()
	k := *kopplung
	appleMu.Unlock()
	ctx, stop := context.WithTimeout(context.Background(), 30*time.Second)
	g, err := appletv.Verbinden(ctx, &k)
	stop()
	if err != nil {
		installMelden(pfad, "", false, err.Error())
		return
	}
	defer g.Schliessen()
	appleMu.Lock()
	kopplung.Adresse, kopplung.UDID = k.Adresse, k.UDID
	kopplung.Speichern(kopplungPfad())
	appleMu.Unlock()
	installMelden(pfad, "Installing", false, "")
	if err := appletv.Installieren(g, ipa); err != nil {
		installMelden(pfad, "", false, err.Error())
		return
	}
	installMelden(pfad, "Installed", true, "")
}

// ---------- Zertifikat ohne Mac: Schlüssel bleibt lokal, Apple bekommt nur die Anfrage ----------

func schluesselPfad() string { return filepath.Join(bau.Datenordner(), "zertifikat-schluessel.pem") }

// zertifikatAnfrage: CSR für developer.apple.com (Schlüssel wird einmal erzeugt und wiederverwendet)
func zertifikatAnfrage() ([]byte, error) {
	key, err := lokalerSchluessel()
	if err != nil {
		key, err = rsa.GenerateKey(rand.Reader, 2048)
		if err != nil {
			return nil, err
		}
		der, _ := x509.MarshalPKCS8PrivateKey(key)
		if err := os.WriteFile(schluesselPfad(), pem.EncodeToMemory(&pem.Block{Type: "PRIVATE KEY", Bytes: der}), 0o600); err != nil {
			return nil, err
		}
	}
	csr, err := x509.CreateCertificateRequest(rand.Reader, &x509.CertificateRequest{
		Subject: pkix.Name{CommonName: "WeeComp"}}, key)
	if err != nil {
		return nil, err
	}
	return pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE REQUEST", Bytes: csr}), nil
}

func lokalerSchluessel() (*rsa.PrivateKey, error) {
	d, err := os.ReadFile(schluesselPfad())
	if err != nil {
		return nil, err
	}
	b, _ := pem.Decode(d)
	if b == nil {
		return nil, errors.New("bad key file")
	}
	k, err := x509.ParsePKCS8PrivateKey(b.Bytes)
	if err != nil {
		return nil, err
	}
	rk, ok := k.(*rsa.PrivateKey)
	if !ok {
		return nil, errors.New("bad key file")
	}
	return rk, nil
}

// cerZuPem: von Apple geladene .cer + lokaler Schlüssel → PEM für rcodesign (--pem-file)
func cerZuPem(cerPfad string) (string, error) {
	d, err := os.ReadFile(cerPfad)
	if err != nil {
		return "", err
	}
	if b, _ := pem.Decode(d); b != nil {
		d = b.Bytes
	}
	cert, err := x509.ParseCertificate(d)
	if err != nil {
		return "", fmt.Errorf("certificate: %v", err)
	}
	key, err := lokalerSchluessel()
	if err != nil || !key.PublicKey.Equal(cert.PublicKey) {
		return "", errors.New("certificate does not match the request from this computer")
	}
	k, _ := os.ReadFile(schluesselPfad())
	ziel := filepath.Join(bau.Datenordner(), "zertifikat.pem")
	return ziel, os.WriteFile(ziel, append(pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: cert.Raw}), k...), 0o600)
}

// ---------- iPhone/iPad: über usbmuxd (Kabel; Windows: Apple-Geräte-App, Linux: usbmuxd) ----------

var ipadBelegt sync.Mutex

func ipadMelden(pfad, text string, fertig bool, fehler string) {
	events.senden("installieren", map[string]any{"pfad": pfad, "ios": true, "text": text, "fertig": fertig, "fehler": fehler})
}

func installierenIPad(pfad, ipa string) {
	if p, err := bau.IPAProfil(ipa); err == nil && time.Until(p.Ablauf) < time.Hour {
		ipadMelden(pfad, "", false, "Signature expired. Rebuild IPA")
		return
	}
	if !ipadBelegt.TryLock() {
		ipadMelden(pfad, "", false, "iPad busy")
		return
	}
	defer ipadBelegt.Unlock()
	ipadMelden(pfad, "Connecting", false, "")
	g, err := appletv.IPadSuchen()
	if err != nil {
		ipadMelden(pfad, "", false, err.Error())
		return
	}
	ipadMelden(pfad, "Installing", false, "")
	if err := appletv.Installieren(g, ipa); err != nil {
		ipadMelden(pfad, "", false, err.Error())
		return
	}
	ipadMelden(pfad, "Installed", true, "")
}
