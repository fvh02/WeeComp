// WiiRecomp: vorübersetzte PowerPC-Blöcke (AOT) für Dolphin.
// Gemeinsame Schnittstelle zwischen Laufzeit (Dolphin) und erzeugtem Code.
#pragma once

#include "Common/CommonTypes.h"
#include "Core/PowerPC/Gekko.h"

class Interpreter;
namespace PowerPC
{
struct PowerPCState;
class PowerPCManager;
class MMU;
}  // namespace PowerPC
namespace Memory
{
class MemoryManager;
}
namespace GPFifo
{
class GPFifoManager;
}
namespace CoreTiming
{
class CoreTimingManager;
}

namespace WiiRecomp
{
using InterpOp = void (*)(Interpreter&, UGeckoInstruction);

struct Ctx
{
  Interpreter* interp;
  PowerPC::PowerPCManager* power_pc;
  PowerPC::MMU* mmu;
  Memory::MemoryManager* memory;
  GPFifo::GPFifoManager* gpfifo;
  u8* const* lpages;  // Dolphins Seitentabellen (128-KB-Seiten → Host-Zeiger), feste Arrays
  u8* const* ppages;
  CoreTiming::CoreTimingManager* timing;
};

// Zeit-Warteschleife erkannt: Rest der Zeitscheibe überspringen (wie CoreTiming::Idle)
void SpinIdle(const Ctx& c);

// Liefert true, wenn der Block regulär endete (pc = npc, Downcount abgezogen),
// false, wenn eine Exception ausgelöst und schon behandelt wurde.
using BlockFn = bool (*)(PowerPC::PowerPCState& ppc, const Ctx& c);

struct Block
{
  u32 address;
  u32 num_instructions;
  u32 hash;  // FNV-1a über die Instruktionswörter
  BlockFn fn;
  BlockFn ref;  // nur im Prüfmodus: dieselben Instruktionen über den Interpreter
};

struct Table
{
  const char* game_id;
  const Block* blocks;  // nach Adresse sortiert
  u32 count;
  const u32* op_words;  // Instruktionen, deren Interpreter-Funktion beim Start aufgelöst wird
  InterpOp* ops;
  u32 op_count;
  u16* valid;  // je Block: Anzahl gültiger Dolphin-Blöcke (Verkettung erlaubt, wenn > 0)
};

constexpr u32 HashInstructions(const u32* words, u32 n)
{
  u32 h = 2166136261u;
  for (u32 i = 0; i < n; ++i)
  {
    for (u32 b = 0; b < 4; ++b)
    {
      h ^= (words[i] >> (8 * b)) & 0xFF;
      h *= 16777619u;
    }
  }
  return h;
}

// Verkettung
s32 OnBlockCreated(const Block& b);  // liefert den Index
void OnBlockDestroyed(u32 index);
// Hashtabelle Adresse → Blockindex für dynamische Sprungziele (offene Adressierung)
extern const u32* g_hash_keys;
extern const u32* g_hash_vals;
extern u32 g_hash_mask;
extern bool g_chain;                // aus im Prüfmodus
extern int g_depth;                 // Schachtelung echter Aufrufe (bl) im Funktionsmodus
// Standard-Speicherabbildung der Wii (0x80000000 → MEM1, 0x90000000 → MEM2, gecacht) aktiv?
// g_memX_lim: Länge der linear abgebildeten Strecke minus 7 (0 = kein Schnellweg)
extern u32 g_mem1_lim;
extern u32 g_mem2_lim;
extern u8* g_mem1;
extern u8* g_mem2;
extern bool g_fp_status;  // FPSCR-Statusbits (FPRF/FI/FR) pflegen: Einstellung FPRF oder Prüfmodus

// Laufzeit (WiiRecompRuntime.cpp)
const Block* FindBlock(u32 address);  // nullptr, wenn AOT aus oder Block unbekannt
void NoteMiss(u32 address);
void NoteHit(u32 address);
void PrintStats();
// Zähler für die Leistungsanzeige: Blöcke aus AOT/ohne beim Übersetzen, Einstiege zur Laufzeit
extern u64 g_aot_runs, g_runs;
// Messung (WIIRECOMP_EINSTIEGE=1): Einstiege aus dem Verteiler je Blockadresse zählen,
// AusgabeEinstiege() lässt sie beim nächsten Einstieg auf dem CPU-Thread ausgeben
extern bool g_einstiege;
void NoteEntry(u32 address);
void AusgabeEinstiege();
struct AotStatistik
{
  bool aktiv;
  u64 bloecke_aot, bloecke_ohne;
};
AotStatistik Statistik();

// Prüfmodus (WIIRECOMP_PRUEFEN=1): Blöcke gegen ihre Interpreter-Fassung vergleichen
struct StoreLogEntry
{
  u8* host;
  u64 old_value;
  u32 size;
};
extern bool g_validating;     // Speicherzugriffe protokollieren
extern bool g_slow_access;    // Block hat den langsamen Weg (MMIO usw.) benutzt
void LogStore(u8* host, u32 size);
bool ValidateBlock(PowerPC::PowerPCState& ppc, const Ctx& c, const Block& b);  // AOT gegen Referenz
bool ValidationEnabled();

// Ausstiege für den erzeugten Code
bool ExitException(PowerPC::PowerPCState& ppc, const Ctx& c, u32 pc, u32 cycles);
bool ExitFPUUnavailable(PowerPC::PowerPCState& ppc, const Ctx& c, u32 pc, u32 cycles);
bool ExitEnd(PowerPC::PowerPCState& ppc, u32 cycles, u32 num_load_stores, u32 num_fp);
}  // namespace WiiRecomp

// Vom erzeugten Code definiert (fehlt sie, ist AOT einfach aus).
extern "C" const WiiRecomp::Table wiirecomp_table __attribute__((weak));
