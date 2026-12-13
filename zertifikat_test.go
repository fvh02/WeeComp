package main

import (
	"crypto/rand"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/pem"
	"math/big"
	"os"
	"path/filepath"
	"testing"
	"time"
)

// Anfrage → (Apple stellt aus, hier selbst signiert) → .cer → .pem mit passendem Schlüssel
func TestCerZuPem(t *testing.T) {
	t.Setenv("XDG_CONFIG_HOME", t.TempDir())
	csrPem, err := zertifikatAnfrage()
	if err != nil {
		t.Fatal(err)
	}
	b, _ := pem.Decode(csrPem)
	csr, err := x509.ParseCertificateRequest(b.Bytes)
	if err != nil {
		t.Fatal(err)
	}
	key, _ := lokalerSchluessel()
	vorlage := &x509.Certificate{SerialNumber: big.NewInt(1), Subject: pkix.Name{CommonName: "Apple Development: Test"},
		NotBefore: time.Now(), NotAfter: time.Now().Add(time.Hour)}
	der, err := x509.CreateCertificate(rand.Reader, vorlage, vorlage, csr.PublicKey, key)
	if err != nil {
		t.Fatal(err)
	}
	cer := filepath.Join(t.TempDir(), "d.cer")
	os.WriteFile(cer, der, 0o644)
	p, err := cerZuPem(cer)
	if err != nil {
		t.Fatal(err)
	}
	if z := os.Getenv("WEECOMP_PEM_AUS"); z != "" {
		d, _ := os.ReadFile(p)
		os.WriteFile(z, d, 0o644)
	}
}
