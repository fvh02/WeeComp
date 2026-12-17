// WiiRecomp: Laufzeitteil in Dolphin (Suche, Statistik, Ausstiege).
#include "Core/WiiRecomp/WiiRecomp.h"
#include "Core/WiiRecomp/Diagnose.h"
#include "Core/WiiRecomp/Native.h"

#include <algorithm>
#include <unordered_map>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>

#include <fmt/format.h>

#include "Common/Logging/Log.h"
#include "Core/Config/MainSettings.h"
#include "Core/PowerPC/Interpreter/Interpreter.h"
#include "Core/PowerPC/PowerPC.h"

namespace WiiRecomp
{
bool g_chain = false;
int g_depth = 0;
bool g_fp_status = true;
const u32* g_hash_keys = nullptr;
const u32* g_hash_vals = nullptr;
u32 g_hash_mask = 0;

namespace
{
bool s_init = false;
// offene Adressierung: Adresse → Blockindex+1
std::vector<u32> s_hash_keys;
std::vector<u32> s_hash_vals;
u32 s_hash_mask = 0;

void BuildHash(const Table& t)
{
  u32 size = 1;
  while (size < t.count * 2)
    size <<= 1;
  s_hash_keys.assign(size, 0xFFFFFFFFu);
  s_hash_vals.assign(size, 0);
  s_hash_mask = size - 1;
  for (u32 i = 0; i < t.count; ++i)
  {
    u32 h = (t.blocks[i].address >> 2) * 2654435761u & s_hash_mask;
    while (s_hash_keys[h] != 0xFFFFFFFFu)
      h = (h + 1) & s_hash_mask;
    s_hash_keys[h] = t.blocks[i].address;
    s_hash_vals[h] = i;
  }
  g_hash_keys = s_hash_keys.data();
  g_hash_vals = s_hash_vals.data();
  g_hash_mask = s_hash_mask;
}
bool s_enabled = false;
std::set<u32> s_missed;
u64 s_hits = 0, s_misses = 0;
FILE* s_miss_file = nullptr;

void Init()
{
  s_init = true;
  const char* env = std::getenv("WIIRECOMP_AOT");
  if (!env || env[0] == '0' || &wiirecomp_table == nullptr)
    return;
  const Table& t = wiirecomp_table;
  for (u32 i = 0; i < t.op_count; ++i)
    t.ops[i] = Interpreter::GetInterpreterOp(UGeckoInstruction{t.op_words[i]});
  s_enabled = true;
  BuildHash(t);
  const char* chain_env = std::getenv("WIIRECOMP_VERKETTEN");
  g_chain = !ValidationEnabled() && !(chain_env && chain_env[0] == '0');
  // WIIRECOMP_FPSTATUS=0: Statusbits auch im Prüfmodus aus (prüft den schnellen Weg aus FastFP.h)
  const char* fp_env = std::getenv("WIIRECOMP_FPSTATUS");
  g_fp_status = (ValidationEnabled() && !(fp_env && fp_env[0] == '0')) || Config::Get(Config::MAIN_FPRF);
  if (const char* path = std::getenv("WIIRECOMP_FEHLT"))
    s_miss_file = std::fopen(path, "w");
  NOTICE_LOG_FMT(POWERPC, "WiiRecomp: {} vorübersetzte Blöcke für {}", t.count, t.game_id);
  std::fprintf(stderr, "WiiRecomp: %u vorübersetzte Blöcke für %s\n", t.count, t.game_id);
}
}  // namespace

const Block* FindBlock(u32 address)
{
  if (!s_init)
    Init();
  if (!s_enabled)
    return nullptr;
  const Table& t = wiirecomp_table;
  const Block* end = t.blocks + t.count;
  const Block* b = std::lower_bound(t.blocks, end, address,
                                    [](const Block& x, u32 a) { return x.address < a; });
  return (b != end && b->address == address) ? b : nullptr;
}

s32 OnBlockCreated(const Block& b)
{
  const u32 index = static_cast<u32>(&b - wiirecomp_table.blocks);
  ++wiirecomp_table.valid[index];
  return static_cast<s32>(index);
}

void OnBlockDestroyed(u32 index)
{
  if (wiirecomp_table.valid[index] > 0)
    --wiirecomp_table.valid[index];
}

void NoteHit(u32)
{
  ++s_hits;
}

void NoteMiss(u32 address)
{
  if (!s_enabled)
    return;
  ++s_misses;
  if (s_missed.insert(address).second && s_miss_file)
  {
    std::fprintf(s_miss_file, "%08x\n", address);
    std::fflush(s_miss_file);
  }
  if ((s_hits + s_misses) % 20000 == 0)
    PrintStats();
}

u64 g_aot_runs = 0, g_runs = 0;

bool g_einstiege = [] {
  const char* e = std::getenv("WIIRECOMP_EINSTIEGE");
  return e && e[0] == '1';
}();
namespace
{
std::unordered_map<u32, u64> s_einstiege;
std::atomic<bool> s_ausgabe{false};
}  // namespace

void AusgabeEinstiege()
{
  s_ausgabe = true;
}

void NoteEntry(u32 address)
{
  ++s_einstiege[address];
  if (!s_ausgabe.load(std::memory_order_relaxed)) [[likely]]
    return;
  s_ausgabe = false;
  std::vector<std::pair<u64, u32>> v;
  u64 summe = 0;
  for (const auto& [a, n] : s_einstiege)
    v.push_back({n, a}), summe += n;
  std::sort(v.rbegin(), v.rend());
  std::fprintf(stderr, "WIIRECOMP_EINSTIEGE summe %llu adressen %zu\n", (unsigned long long)summe, v.size());
  for (size_t i = 0; i < v.size() && i < 40; ++i)
    std::fprintf(stderr, "WIIRECOMP_EINSTIEG %08x %llu\n", v[i].second, (unsigned long long)v[i].first);
  s_einstiege.clear();
}

AotStatistik Statistik()
{
  return {s_enabled, s_hits, s_misses};
}

void PrintStats()
{
  std::fprintf(stderr, "WiiRecomp: übersetzt %llu Blöcke aus AOT, %llu ohne (%zu Adressen)\n",
               (unsigned long long)s_hits, (unsigned long long)s_misses, s_missed.size());
}

bool ExitException(PowerPC::PowerPCState& ppc, const Ctx& c, u32 pc, u32 cycles)
{
  ppc.pc = pc;
  ppc.downcount -= cycles;
  c.power_pc->CheckExceptions();
  return false;
}

bool ExitFPUUnavailable(PowerPC::PowerPCState& ppc, const Ctx& c, u32 pc, u32 cycles)
{
  ppc.pc = pc;
  ppc.downcount -= cycles;
  ppc.Exceptions |= EXCEPTION_FPU_UNAVAILABLE;
  c.power_pc->CheckExceptions();
  return false;
}

bool ExitEnd(PowerPC::PowerPCState& ppc, u32 cycles, u32 num_load_stores, u32 num_fp)
{
  ppc.pc = ppc.npc;
  ppc.downcount -= cycles;
  PowerPC::UpdatePerformanceMonitor(cycles, num_load_stores, num_fp, ppc);
  return true;
}
}  // namespace WiiRecomp

// ---------------------------------------------------------------------------------------------
// Prüfmodus
// ---------------------------------------------------------------------------------------------
#include <cstring>
#include <vector>

namespace WiiRecomp
{
bool g_validating = false;
bool g_slow_access = false;

namespace
{
std::vector<StoreLogEntry> s_store_log;
int s_validation = -1;
u64 s_checked = 0, s_skipped = 0, s_mismatches = 0;
std::set<u32> s_reported;

struct Snapshot
{
  u32 pc, npc, msr, fpscr, exceptions, xer, cr, reserve, reserve_address;
  int downcount;
  u32 gpr[32];
  u64 ps[32][2];
  u32 sr[16];
  u32 spr[1024];
};

void Take(const PowerPC::PowerPCState& p, Snapshot& s)
{
  s.pc = p.pc;
  s.npc = p.npc;
  s.msr = p.msr.Hex;
  // ohne Statusbits vergleicht der Prüfmodus FPRF/FI/FR nicht (Dolphins Interpreter setzt sie immer)
  s.fpscr = g_fp_status ? p.fpscr.Hex : p.fpscr.Hex & ~u32(FPRF_MASK | (1u << 17) | (1u << 18));
  s.exceptions = p.Exceptions;
  s.xer = p.GetXER().Hex;
  s.cr = p.cr.Get();
  s.reserve = p.reserve;
  s.reserve_address = p.reserve_address;
  s.downcount = p.downcount;
  std::memcpy(s.gpr, p.gpr, sizeof(s.gpr));
  for (int i = 0; i < 32; ++i)
  {
    s.ps[i][0] = p.ps[i].PS0AsU64();
    s.ps[i][1] = p.ps[i].PS1AsU64();
  }
  std::memcpy(s.sr, p.sr.data(), sizeof(s.sr));
  std::memcpy(s.spr, p.spr, sizeof(s.spr));
}

struct Saved
{
  PowerPC::PowerPCState* p;
  // vollständige Kopie der veränderlichen Teile
  u32 pc, npc, Exceptions, reserve_address;
  int downcount;
  bool reserve;
  u32 msr, fpscr;
  u8 xer_ca, xer_so_ov;
  u16 xer_stringctrl;
  PowerPC::ConditionRegister cr;
  u32 gpr[32];
  PowerPC::PairedSingle ps[32];
  u32 sr[16];
  u32 spr[1024];

  explicit Saved(PowerPC::PowerPCState& s)
      : p(&s), pc(s.pc), npc(s.npc), Exceptions(s.Exceptions), reserve_address(s.reserve_address),
        downcount(s.downcount), reserve(s.reserve), msr(s.msr.Hex), fpscr(s.fpscr.Hex), xer_ca(s.xer_ca),
        xer_so_ov(s.xer_so_ov), xer_stringctrl(s.xer_stringctrl), cr(s.cr)
  {
    std::memcpy(gpr, s.gpr, sizeof(gpr));
    for (int i = 0; i < 32; ++i)
      ps[i] = s.ps[i];
    std::memcpy(sr, s.sr.data(), sizeof(sr));
    std::memcpy(spr, s.spr, sizeof(spr));
  }
  void Restore() const
  {
    auto& s = *p;
    s.pc = pc;
    s.npc = npc;
    s.Exceptions = Exceptions;
    s.reserve_address = reserve_address;
    s.downcount = downcount;
    s.reserve = reserve;
    s.msr.Hex = msr;
    s.fpscr.Hex = fpscr;
    s.xer_ca = xer_ca;
    s.xer_so_ov = xer_so_ov;
    s.xer_stringctrl = xer_stringctrl;
    s.cr = cr;
    std::memcpy(s.gpr, gpr, sizeof(gpr));
    for (int i = 0; i < 32; ++i)
      s.ps[i] = ps[i];
    std::memcpy(s.sr.data(), sr, sizeof(sr));
    std::memcpy(s.spr, spr, sizeof(spr));
  }
};

void Report(u32 address, const Snapshot& aot, const Snapshot& ref,
            const std::vector<std::pair<StoreLogEntry, u64>>& mem_diff)
{
  ++s_mismatches;
  if (!s_reported.insert(address).second || s_reported.size() > 200)
    return;
  std::string msg = fmt::format("WiiRecomp ABWEICHUNG Block {:08x}:", address);
  auto cmp = [&](const char* name, u64 a, u64 r) {
    if (a != r)
      msg += fmt::format(" {}: aot={:x} ref={:x};", name, a, r);
  };
  cmp("pc", aot.pc, ref.pc);
  cmp("npc", aot.npc, ref.npc);
  cmp("msr", aot.msr, ref.msr);
  cmp("fpscr", aot.fpscr, ref.fpscr);
  cmp("exc", aot.exceptions, ref.exceptions);
  cmp("xer", aot.xer, ref.xer);
  cmp("cr", aot.cr, ref.cr);
  cmp("reserve", aot.reserve, ref.reserve);
  cmp("resaddr", aot.reserve_address, ref.reserve_address);
  cmp("downcount", u32(aot.downcount), u32(ref.downcount));
  for (int i = 0; i < 32; ++i)
  {
    cmp(fmt::format("r{}", i).c_str(), aot.gpr[i], ref.gpr[i]);
    cmp(fmt::format("f{}.0", i).c_str(), aot.ps[i][0], ref.ps[i][0]);
    cmp(fmt::format("f{}.1", i).c_str(), aot.ps[i][1], ref.ps[i][1]);
  }
  for (int i = 0; i < 1024; ++i)
    cmp(fmt::format("spr{}", i).c_str(), aot.spr[i], ref.spr[i]);
  for (const auto& [e, ref_val] : mem_diff)
    msg += fmt::format(" mem[{}]: aot-schrieb, ref={:x};", fmt::ptr(e.host), ref_val);
  std::fprintf(stderr, "%s\n", msg.c_str());
}
}  // namespace

bool ValidationEnabled()
{
  if (s_validation < 0)
  {
    const char* env = std::getenv("WIIRECOMP_PRUEFEN");
    s_validation = env && env[0] != '0';
  }
  return s_validation == 1;
}

void LogStore(u8* host, u32 size)
{
  u64 old = 0;
  std::memcpy(&old, host, size);
  s_store_log.push_back({host, old, size});
}

bool ValidateBlock(PowerPC::PowerPCState& ppc, const Ctx& c, const Block& b)
{
  if (!b.ref)
    return b.fn(ppc, c);

  const Saved before(ppc);
  s_store_log.clear();
  g_slow_access = false;
  g_validating = true;
  const bool ok_aot = b.fn(ppc, c);
  g_validating = false;

  // MMIO/Exceptions lassen sich nicht wiederholen: Ergebnis übernehmen, nicht vergleichen.
  if (g_slow_access || !ok_aot)
  {
    ++s_skipped;
    return ok_aot;
  }

  Snapshot aot;
  Take(ppc, aot);
  std::vector<u64> written(s_store_log.size());
  for (size_t i = 0; i < s_store_log.size(); ++i)
    std::memcpy(&written[i], s_store_log[i].host, s_store_log[i].size);
  const auto log = s_store_log;
  for (auto it = log.rbegin(); it != log.rend(); ++it)
    std::memcpy(it->host, &it->old_value, it->size);
  before.Restore();

  const bool ok_ref = b.ref(ppc, c);
  Snapshot ref;
  Take(ppc, ref);

  std::vector<std::pair<StoreLogEntry, u64>> mem_diff;
  for (size_t i = 0; i < log.size(); ++i)
  {
    u64 now = 0, mine = written[i];
    std::memcpy(&now, log[i].host, log[i].size);
    // nur Bytes der Größe vergleichen
    const u64 mask = log[i].size == 8 ? ~0ULL : ((1ULL << (8 * log[i].size)) - 1);
    if ((now & mask) != (mine & mask))
      mem_diff.push_back({log[i], now});
  }
  ++s_checked;
  if (std::memcmp(&aot, &ref, sizeof(Snapshot)) != 0 || !mem_diff.empty() || ok_ref != ok_aot)
    Report(b.address, aot, ref, mem_diff);
  if (s_checked % 5000000 == 0)
  {
    std::fprintf(stderr, "WiiRecomp Prüfung: %llu verglichen, %llu übersprungen, %llu Abweichungen\n",
                 (unsigned long long)s_checked, (unsigned long long)s_skipped,
                 (unsigned long long)s_mismatches);
  }
  return ok_ref;
}
}  // namespace WiiRecomp

// ---------------------------------------------------------------------------------------------
// Determinismus-Test
// ---------------------------------------------------------------------------------------------
#include "Core/CoreTiming.h"
#include "Core/HW/Memmap.h"
#include "Core/HW/SystemTimers.h"
#include "Core/PowerPC/MMU.h"
#include "Core/System.h"

namespace WiiRecomp
{
namespace
{
u64 s_hash_interval = 0;
u64 s_next_hash = 0;
bool s_hash_init = false;

u64 Fnv(const u8* p, size_t n, u64 h)
{
  for (size_t i = 0; i < n; i += 8)
  {
    u64 v;
    std::memcpy(&v, p + i, 8);
    h = (h ^ v) * 0x100000001b3ULL;
  }
  return h;
}
}  // namespace

void MaybeDumpHash()
{
  if (!s_hash_init)
  {
    s_hash_init = true;
    if (const char* env = std::getenv("WIIRECOMP_HASH_ALLE"))
    {
      auto& system = Core::System::GetInstance();
      s_hash_interval = u64(std::atof(env) * system.GetSystemTimers().GetTicksPerSecond());
    }
  }
  if (!s_hash_interval)
    return;
  auto& system = Core::System::GetInstance();
  const u64 ticks = system.GetCoreTiming().GetTicks();
  if (ticks < s_next_hash)
    return;
  if (s_next_hash == 0 || ticks - s_next_hash > s_hash_interval * 4)
  {
    // erster Aufruf oder Sprung (Spielstand geladen): auf das nächste Vielfache ausrichten
    s_next_hash = (ticks / s_hash_interval + 1) * s_hash_interval;
    return;
  }
  auto& mem = system.GetMemory();
  auto& ppc = system.GetPPCState();
  u64 h = 0xcbf29ce484222325ULL;
  h = Fnv(mem.GetRAM(), mem.GetRamSizeReal(), h);
  if (mem.GetEXRAM())
    h = Fnv(mem.GetEXRAM(), mem.GetExRamSizeReal(), h);
  h = Fnv(reinterpret_cast<const u8*>(ppc.gpr), sizeof(ppc.gpr), h);
  std::fprintf(stderr, "WIIRECOMP_HASH %llu %llu pc=%08x %016llx\n", (unsigned long long)s_next_hash,
               (unsigned long long)ticks, ppc.pc, (unsigned long long)h);
  s_next_hash += s_hash_interval;
}
}  // namespace WiiRecomp

namespace WiiRecomp
{
u32 g_mem1_lim = 0;
u32 g_mem2_lim = 0;
u8* g_mem1 = nullptr;
u8* g_mem2 = nullptr;

void OnDBATUpdated(const u32* dbat, u8* mem1, u32 mem1_size, u8* mem2, u32 mem2_size)
{
  // Länge der durchgehend gecachten, linear auf den RAM zeigenden Strecke ab ea_base
  auto linear_len = [&](u32 ea_base, u32 phys_base, u32 size) {
    u32 off = 0;
    for (; off < size; off += PowerPC::BAT_PAGE_SIZE)
    {
      const u32 e = dbat[(ea_base + off) >> PowerPC::BAT_INDEX_SHIFT];
      if (!(e & PowerPC::BAT_PHYSICAL_BIT) || (e & PowerPC::BAT_RESULT_MASK) != phys_base + off)
        break;
    }
    return off;
  };
  const u32 l1 = mem1 ? linear_len(0x80000000u, 0x00000000u, std::min<u32>(mem1_size, 0x01800000)) : 0;
  const u32 l2 = mem2 ? linear_len(0x90000000u, 0x10000000u, std::min<u32>(mem2_size, 0x04000000)) : 0;
  const u32 n1 = l1 >= 8 ? l1 - 7 : 0, n2 = l2 >= 8 ? l2 - 7 : 0;
  if (n1 != g_mem1_lim || n2 != g_mem2_lim)
    std::fprintf(stderr, "WiiRecomp: Schnellweg MEM1 %#x, MEM2 %#x Byte\n", l1, l2);
  g_mem1 = mem1;
  g_mem2 = mem2;
  g_mem1_lim = n1;
  g_mem2_lim = n2;
}
}  // namespace WiiRecomp

namespace WiiRecomp
{
void SpinIdle(const Ctx& c)
{
  c.timing->Idle();
}
}  // namespace WiiRecomp

// Genaue Interpreter-Rümpfe für den seltenen Weg (FastFP.h)
namespace WiiRecomp::Gen
{
#define WR_SLOW(name)                                                                              \
  void Slow_##name(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst)               \
  {                                                                                                \
    FastMMU m{ppc, c};                                                                             \
    Inline::IC ic{ppc, m};                                                                         \
    Inline::name(ic, inst);                                                                        \
  }
WR_SLOW(ps_add) WR_SLOW(ps_sub) WR_SLOW(ps_mul) WR_SLOW(ps_madd) WR_SLOW(ps_msub) WR_SLOW(ps_nmadd)
WR_SLOW(ps_nmsub) WR_SLOW(psq_l) WR_SLOW(psq_lu) WR_SLOW(psq_st) WR_SLOW(psq_stu)
#undef WR_SLOW
}  // namespace WiiRecomp::Gen
