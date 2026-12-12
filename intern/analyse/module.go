package analyse

// Bekannte Ladeadressen von REL-Modulen (ermittelt durch einen Start ohne Eingaben).
// Spiele, die hier fehlen, laufen in REL-Code über den Interpreter.
var Bekannt = map[string]map[uint32]Modul{
	"RMCP01": {1: {0x805102e0, []uint32{0, 0x805103b4, 0x8088f400, 0x8088f704, 0x8088f720, 0x808b2bd0, 0x809bd6e0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}},
}
