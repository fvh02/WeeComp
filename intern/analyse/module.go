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
	// Super Smash Bros. Brawl (PAL): Kampf-Engine, Szenen und Menüs liegen nach jedem Start an denselben Adressen
	// (Arbeitsspeicher im Hauptmenü, werkzeuge/neu/module-liste.py); Kämpfer (ft_*) und Stages (st_*) werden je nach
	// Spielerplatz und Kampf an wechselnde Stellen geladen und laufen über den Interpreter
	"RSBP01": {
		27: {0x807058c0, []uint32{0, 0x80705994, 0x80ad2668, 0x80ad2b84, 0x80ad2ba0, 0x80adacc0, 0x80b80dc0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}, // sora_melee.rel
		1:  {0x806b2dc0, []uint32{0, 0x806b2e94, 0x806f35f4, 0x806f3618, 0x806f3628, 0x806f5b80, 0x80703bc0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}, // sora_scene.rel
		11: {0x806a8240, []uint32{0, 0x806a8304, 0x806b095c, 0x806b0960, 0x806b0968, 0x806b0c00, 0x806b2cc0, 0, 0, 0, 0, 0, 0, 0, 0}},       // sora_menu_sel_stage.rel
		18: {0x8069b300, []uint32{0, 0x8069b3c4, 0x806a4b74, 0x806a4b78, 0x806a4b80, 0x806a4f00, 0x806a8160, 0, 0, 0, 0, 0, 0, 0, 0}},       // sora_menu_rule.rel
		10: {0x80679f80, []uint32{0, 0x8067a044, 0x80698084, 0x80698088, 0x80698090, 0x80698980, 0x8069b200, 0, 0, 0, 0, 0, 0, 0, 0}},       // sora_menu_sel_char.rel
		17: {0x806783c0, []uint32{0, 0x8067846c, 0x8067853c, 0x80678540, 0x80678560, 0x80679ea0, 0, 0, 0, 0, 0, 0}},                         // sora_menu_sel_char_access.rel
		16: {0x8066e060, []uint32{0, 0x8066e12c, 0x8067580c, 0x80675814, 0x80675818, 0x80675ac0, 0x80678220, 0, 0, 0, 0, 0, 0, 0, 0, 0}},    // sora_menu_name.rel
		2:  {0x81157940, []uint32{0, 0x81157a0c, 0x81194ac0, 0x81194ad0, 0x81194ad8, 0x811962e0, 0x8119dd40, 0, 0, 0, 0, 0, 0, 0, 0, 0}},    // sora_menu_main.rel
	},
	"RMCP01": {1: {0x805102e0, []uint32{0, 0x805103b4, 0x8088f400, 0x8088f704, 0x8088f720, 0x808b2bd0, 0x809bd6e0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}},
}
