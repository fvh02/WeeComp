// WiiRecomp: Hilfen für den erzeugten Code (nur von erzeugten Dateien eingebunden).
#pragma once

#include <bit>
#include <cstdlib>
#include <cstring>

#include "Common/TypeUtils.h"
#include "Common/CommonTypes.h"
#include "Core/HW/GPFifo.h"
#include "Core/HW/Memmap.h"
#include "Core/PowerPC/Gekko.h"
#include "Core/PowerPC/Interpreter/ExceptionUtils.h"
#include "Core/PowerPC/Interpreter/Interpreter_FPUtils.h"
#include "Core/PowerPC/MMU.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/WiiRecomp/WiiRecomp.h"

namespace WiiRecomp::Gen
{
extern InterpOp g_ops[];

// --- Speicher -------------------------------------------------------------------------------
// Schneller Weg: Host-Zeiger der 128-KB-Seite (nur gecachter RAM, wie Dolphins JIT).
// Sonst Dolphins MMU (MMIO, Gather Pipe, ungecachter Speicher, Seitentabellen, DSI).

inline u8* HostPage(const PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea)
{
  u8* const* pages = ppc.msr.DR ? c.lpages : c.ppages;
  return pages[ea >> PowerPC::BAT_INDEX_SHIFT];
}

template <typename T>
inline T Swap(T v)
{
  if constexpr (sizeof(T) == 1)
    return v;
  else if constexpr (sizeof(T) == 2)
    return static_cast<T>(__builtin_bswap16(static_cast<u16>(v)));
  else if constexpr (sizeof(T) == 4)
    return static_cast<T>(__builtin_bswap32(static_cast<u32>(v)));
  else
    return static_cast<T>(__builtin_bswap64(static_cast<u64>(v)));
}

// Langsamer Weg (eigene Funktion, damit der schnelle Weg klein bleibt)
template <typename T>
[[gnu::noinline]] T LoadSlow(PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea)
{
  g_slow_access = true;
  return c.mmu->Read<T>(ea);
}

template <typename T>
[[gnu::noinline]] void StoreSlow(PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea,
                                 Common::MakeAtLeastU32<T> value)
{
  g_slow_access = true;
  // Gather Pipe (GPU-FIFO): direkt wie MMU::WriteToHardware, ohne den ganzen MMU-Weg
  if (ppc.msr.DR)
  {
    const u32 bat = c.mmu->GetDBATTable()[ea >> PowerPC::BAT_INDEX_SHIFT];
    const u32 phys = (bat & PowerPC::BAT_RESULT_MASK) | (ea & (PowerPC::BAT_PAGE_SIZE - 1));
    if ((bat & PowerPC::BAT_MAPPED_BIT) && (phys & 0xFFFFF000) == 0x0C008000)
    {
      if constexpr (sizeof(T) == 1)
        c.gpfifo->Write8(static_cast<u8>(value));
      else if constexpr (sizeof(T) == 2)
        c.gpfifo->Write16(static_cast<u16>(value));
      else if constexpr (sizeof(T) == 4)
        c.gpfifo->Write32(static_cast<u32>(value));
      else
      {
        c.gpfifo->Write32(static_cast<u32>(value >> 32));
        c.gpfifo->Write32(static_cast<u32>(value));
      }
      return;
    }
  }
  c.mmu->Write<T>(value, ea);
}

template <typename T>
[[gnu::always_inline]] inline T LoadFrom(u8* page, u32 off)
{
  T v;
  std::memcpy(&v, page + off, sizeof(T));
  return Swap(v);
}

template <typename T>
[[gnu::always_inline]] inline void StoreTo(u8* page, u32 off, T value)
{
  if (g_validating) [[unlikely]]
    LogStore(page + off, sizeof(T));
  const T v = Swap(value);
  std::memcpy(page + off, &v, sizeof(T));
}

// Standard-Abbildung: Bereichsprüfung statt Tabellenzugriff (kein abhängiger Ladebefehl)
template <typename T>
[[gnu::always_inline]] inline u8* StdHost(const PowerPC::PowerPCState& ppc, u32 ea)
{
  if (!ppc.msr.DR)
    return nullptr;
  const u32 o1 = ea - 0x80000000u;
  if (o1 < g_mem1_lim)
    return g_mem1 + o1;
  const u32 o2 = ea - 0x90000000u;
  if (o2 < g_mem2_lim)
    return g_mem2 + o2;
  return nullptr;
}

template <typename T>
[[gnu::always_inline]] inline T Load(PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  u8* page = HostPage(ppc, c, ea);
  if (page && off <= PowerPC::BAT_PAGE_SIZE - sizeof(T)) [[likely]]
    return LoadFrom<T>(page, off);
  return LoadSlow<T>(ppc, c, ea);
}

template <typename T>
[[gnu::always_inline]] inline void Store(PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea,
                                         Common::MakeAtLeastU32<T> value)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  u8* page = HostPage(ppc, c, ea);
  if (page && off <= PowerPC::BAT_PAGE_SIZE - sizeof(T)) [[likely]]
    return StoreTo<T>(page, off, static_cast<T>(value));
  StoreSlow<T>(ppc, c, ea, value);
}

// Wie Load/Store, setzt slow nur auf dem langsamen Weg (der Generator prüft Ausnahmen nur dann)
template <typename T>
[[gnu::always_inline]] inline T LoadS(PowerPC::PowerPCState& ppc, const Ctx& c, bool& slow, u32 ea)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  u8* page = HostPage(ppc, c, ea);
  if (page && off <= PowerPC::BAT_PAGE_SIZE - sizeof(T)) [[likely]]
    return LoadFrom<T>(page, off);
  slow = true;
  return LoadSlow<T>(ppc, c, ea);
}

template <typename T>
[[gnu::always_inline]] inline void StoreS(PowerPC::PowerPCState& ppc, const Ctx& c, bool& slow, u32 ea,
                                          Common::MakeAtLeastU32<T> value)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  u8* page = HostPage(ppc, c, ea);
  if (page && off <= PowerPC::BAT_PAGE_SIZE - sizeof(T)) [[likely]]
    return StoreTo<T>(page, off, static_cast<T>(value));
  slow = true;
  StoreSlow<T>(ppc, c, ea, value);
}

// Seiten-Cache einer Funktion: letzte 128-KB-Seite. Gültig, solange MSR und BATs gleich bleiben
// (beides ändert sich nur über Interpreter-Aufrufe, danach wird der Cache verworfen).
struct PageCache
{
  u32 idx = 0xFFFFFFFFu;
  u8* ptr = nullptr;
};

template <typename T>
[[gnu::always_inline]] inline T Load(PowerPC::PowerPCState& ppc, const Ctx& c, PageCache& pc, u32 ea)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  const u32 idx = ea >> PowerPC::BAT_INDEX_SHIFT;
  if (idx != pc.idx) [[unlikely]]
  {
    pc.idx = idx;
    pc.ptr = HostPage(ppc, c, ea);
  }
  if (pc.ptr && off <= PowerPC::BAT_PAGE_SIZE - sizeof(T)) [[likely]]
    return LoadFrom<T>(pc.ptr, off);
  return LoadSlow<T>(ppc, c, ea);
}

template <typename T>
[[gnu::always_inline]] inline void Store(PowerPC::PowerPCState& ppc, const Ctx& c, PageCache& pc,
                                         u32 ea, Common::MakeAtLeastU32<T> value)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  const u32 idx = ea >> PowerPC::BAT_INDEX_SHIFT;
  if (idx != pc.idx) [[unlikely]]
  {
    pc.idx = idx;
    pc.ptr = HostPage(ppc, c, ea);
  }
  if (pc.ptr && off <= PowerPC::BAT_PAGE_SIZE - sizeof(T)) [[likely]]
    return StoreTo<T>(pc.ptr, off, static_cast<T>(value));
  StoreSlow<T>(ppc, c, ea, value);
}

// MMU-Ersatz für die eingebetteten Interpreter-Rümpfe (psq_l/psq_st): schneller Weg
struct FastMMU
{
  PowerPC::PowerPCState& ppc;
  const Ctx& c;
  template <std::unsigned_integral T>
  T Read(u32 address)
  {
    return Load<T>(ppc, c, address);
  }
  template <std::unsigned_integral T>
  void Write(Common::MakeAtLeastU32<T> var, u32 address)
  {
    Store<T>(ppc, c, address, var);
  }
};
}  // namespace WiiRecomp::Gen

namespace WiiRecomp::Inline
{
using FastMMU = WiiRecomp::Gen::FastMMU;
}
// Schnelle Gleitkommazahlen (Seed-Schalter -DWIIRECOMP_SCHNELL_FP=1): wie Dolphins JITs ohne FPSCR-Ausnahmen
// und ohne die exakte Einfach-Rundung der FMA-Befehle. Überdeckt die gleichnamigen Funktionen aus
// Interpreter_FPUtils.h für die eingebetteten Interpreter-Rümpfe (gleicher Namensraum, vorher deklariert).
#ifndef WIIRECOMP_SCHNELL_FP
#define WIIRECOMP_SCHNELL_FP 0  // aus: exakte Rundung wie Dolphin (per Seed einschaltbar)
#endif
#if WIIRECOMP_SCHNELL_FP
namespace WiiRecomp::Inline
{
[[gnu::always_inline]] inline FPResult NI_add(PowerPC::PowerPCState&, double a, double b)
{
  FPResult r;
  r.value = a + b;
  return r;
}
[[gnu::always_inline]] inline FPResult NI_sub(PowerPC::PowerPCState&, double a, double b)
{
  FPResult r;
  r.value = a - b;
  return r;
}
[[gnu::always_inline]] inline FPResult NI_mul(PowerPC::PowerPCState&, double a, double b)
{
  FPResult r;
  r.value = a * b;
  return r;
}
[[gnu::always_inline]] inline FPResult NI_div(PowerPC::PowerPCState&, double a, double b)
{
  FPResult r;
  r.value = a / b;
  return r;
}
template <bool single>
[[gnu::always_inline]] inline FPResult NI_madd(PowerPC::PowerPCState&, double a, double c, double b)
{
  FPResult r;
  r.value = std::fma(a, single ? Force25Bit(c) : c, b);
  return r;
}
template <bool single>
[[gnu::always_inline]] inline FPResult NI_msub(PowerPC::PowerPCState&, double a, double c, double b)
{
  FPResult r;
  r.value = std::fma(a, single ? Force25Bit(c) : c, -b);
  return r;
}
}  // namespace WiiRecomp::Inline
#endif

#include "Core/WiiRecomp/InterpInline.h"

namespace WiiRecomp::Gen
{
// --- Bedingungsregister / XER (wie Interpreter::Helper_*) -----------------------------------

inline void UpdateCR0(PowerPC::PowerPCState& ppc, u32 value)
{
  u64 cr_val = u64(s64{s32(value)});
  if (value == 0)
    cr_val |= 1ULL << 63;
  cr_val = (cr_val & ~(1ULL << PowerPC::CR_EMU_SO_BIT)) |
           (u64{ppc.GetXER_SO()} << PowerPC::CR_EMU_SO_BIT);
  ppc.cr.fields[0] = cr_val;
}

template <typename T>
inline void IntCompare(PowerPC::PowerPCState& ppc, u32 crf, T a, T b)
{
  u32 f = a < b ? PowerPC::CR_LT : (a > b ? PowerPC::CR_GT : PowerPC::CR_EQ);
  if (ppc.GetXER_SO())
    f |= PowerPC::CR_SO;
  ppc.cr.SetField(crf, f);
}

// a + b + carry_in, wie Interpreter::Helper_Add (ohne OE)
template <bool update_ca, bool rc>
inline u32 Add(PowerPC::PowerPCState& ppc, u32 a, u32 b, u32 carry_in)
{
  const u64 sum = u64{a} + u64{b} + u64{carry_in};
  const u32 result = static_cast<u32>(sum);
  if constexpr (update_ca)
    ppc.SetCarry(static_cast<u32>(sum >> 32));
  if constexpr (rc)
    UpdateCR0(ppc, result);
  return result;
}

// Verkettung: Folgeblock direkt anspringen, wenn Dolphin ihn gerade für gültig hält
inline bool CanChain(const PowerPC::PowerPCState& ppc)
{
  return g_chain && ppc.downcount > 0 && ppc.msr.IR && ppc.msr.DR;
}

// Funktionsmodus: der statische Teil (ändert sich nur über Interpreter-Aufrufe)
inline bool ChainAllowed(const PowerPC::PowerPCState& ppc)
{
  return g_chain && ppc.msr.IR && ppc.msr.DR;
}

extern u16 g_valid[];

inline BlockFn ChainLookup(u32 address)
{
  u32 h = (address >> 2) * 2654435761u & g_hash_mask;
  while (true)
  {
    const u32 k = g_hash_keys[h];
    if (k == address)
    {
      const u32 i = g_hash_vals[h];
      return g_valid[i] ? wiirecomp_table.blocks[i].fn : nullptr;
    }
    if (k == 0xFFFFFFFFu)
      return nullptr;
    h = (h + 1) & g_hash_mask;
  }
}

// WIIRECOMP_KETTE_ENDE=1: nach Blockenden ohne Sprung (mtmsr u. a.) direkt verketten
inline bool KetteNachEnde()
{
  static const bool an = [] {
    const char* e = std::getenv("WIIRECOMP_KETTE_ENDE");
    return e && e[0] == '1';
  }();
  return an;
}

// Blockende (wie CachedInterpreter::EndBlock); Leistungszähler nur, wenn eingeschaltet
inline bool ExitEnd(PowerPC::PowerPCState& ppc, u32 cycles, u32 num_load_stores, u32 num_fp)
{
  ppc.pc = ppc.npc;
  ppc.downcount -= cycles;
  if ((ppc.spr[SPR_MMCR0] | ppc.spr[SPR_MMCR1]) != 0) [[unlikely]]
    PowerPC::UpdatePerformanceMonitor(cycles, num_load_stores, num_fp, ppc);
  return true;
}
}  // namespace WiiRecomp::Gen

// Schnellwege für SDK-Matrixfunktionen (vom Generator per Signatur eingesetzt)
#include "Core/WiiRecomp/Mathe.h"
#include "Core/WiiRecomp/FastFP.h"
