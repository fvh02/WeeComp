// WiiRecomp: Diagnose (nur von der Laufzeit/Dolphin eingebunden, nicht vom erzeugten Code)
#pragma once

namespace WiiRecomp
{
// Determinismus-Test: WIIRECOMP_HASH_ALLE=<emulierte Sekunden> → RAM+Register-Hash ausgeben
void MaybeDumpHash();
// Nach jeder DBAT-Änderung: prüfen, ob die Standard-Abbildung gilt (g_std_map)
void OnDBATUpdated(const u32* dbat_table, unsigned char* mem1, unsigned int mem1_size,
                   unsigned char* mem2, unsigned int mem2_size);
}  // namespace WiiRecomp
