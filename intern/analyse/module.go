package analyse

// Bekannte Ladeadressen von REL-Modulen (ermittelt durch einen Start ohne Eingaben).
// Spiele, die hier fehlen, laufen in REL-Code über den Interpreter.
var Bekannt = map[string]map[uint32]Modul{
	// Lego Batman 2: fast das ganze Spiel steckt in superheroes1.master.rel (10 MB Code); Adressen aus dem
	// Arbeitsspeicher nach dem Start (Modulkopf und Abschnittstabelle nach OSLink), BSS getrennt angelegt
	"S7APWR": {1: {0x80178600, []uint32{0, 0x801786e0, 0x80b764dc, 0x80b769f4, 0x80b769f8, 0x80bcaf80, 0x80c45080,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}},
	// Lego Der Herr der Ringe: gleicher Aufbau (lotr.master.rel), Adressen ebenso aus dem Arbeitsspeicher
	"SLRPWR": {1: {0x80177c00, []uint32{0, 0x80177ce0, 0x80c02bf0, 0x80c03168, 0x80c03170, 0x80c54200, 0x80cddf00,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}},
	"RMCP01": {1: {0x805102e0, []uint32{0, 0x805103b4, 0x8088f400, 0x8088f704, 0x8088f720, 0x808b2bd0, 0x809bd6e0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}},
}
