package bau

import (
	"os"
	"path/filepath"
	"testing"
)

func TestMiiDatenbankPruefen(t *testing.T) {
	d := t.TempDir()
	gut := filepath.Join(d, "RFL_DB.dat")
	db := make([]byte, 0x1F1E0)
	copy(db, "RNOD")
	os.WriteFile(gut, db, 0o644)
	if err := MiiDatenbankPruefen(gut); err != nil {
		t.Fatal(err)
	}
	schlecht := filepath.Join(d, "anders.dat")
	os.WriteFile(schlecht, make([]byte, 0x1F1E0), 0o644)
	if MiiDatenbankPruefen(schlecht) == nil {
		t.Fatal("Datei ohne RNOD akzeptiert")
	}
	kurz := filepath.Join(d, "kurz.dat")
	os.WriteFile(kurz, []byte("RNOD"), 0o644)
	if MiiDatenbankPruefen(kurz) == nil {
		t.Fatal("zu kurze Datei akzeptiert")
	}
}
