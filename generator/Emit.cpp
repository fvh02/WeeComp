// WiiRecomp-Generator: Codeerzeugung (Blockrahmen, Stufe 0, Tabelle)
#include "Emit.h"

#include <algorithm>
#include <fstream>
#include <cstring>
#include <map>
#include <set>

#include <fmt/format.h>

#include "Common/GekkoDisassembler.h"
#include "Core/PowerPC/PPCTables.h"
#include "Core/WiiRecomp/WiiRecomp.h"

// Opt-Weg (Seed "generator": ["fpr"], Aufruf --opt): Gleitkomma-Register als lokale Variablen, schnelle
// Paired-Singles, Ausnahmeprüfung nur nach dem langsamen Speicherweg. Aus: Ausgabe wie bisher.
bool g_opt = false;

namespace WiiRecomp::Gen
{
bool CanEndBlock(UGeckoInstruction inst, u32 address)
{
  const GekkoOPInfo* info = PPCTables::GetOpInfo(inst, address);
  if (!(info->flags & FL_ENDBLOCK))
    return false;
  const bool is_mtspr = inst.OPCD == 31 && inst.SUBOP10 == 467;
  if (!is_mtspr)
    return true;
  const u32 spr = (inst.SPRU << 5) | (inst.SPRL & 0x1F);
  return spr == SPR_MMCR0 || spr == SPR_MMCR1;
}

std::string FileHeader()
{
  return "// Erzeugt von wiirecomp-gen. Nicht von Hand ändern.\n"
         "#include \"Core/WiiRecomp/Native.h\"\n\n"
         "namespace WiiRecomp::Gen\n{\n";
}

std::string FileFooter()
{
  return "}  // namespace WiiRecomp::Gen\n";
}

u32 Emitter::OpIndex(u32 word)
{
  auto [it, neu] = m_op_index.emplace(word, static_cast<u32>(m_op_words.size()));
  if (neu)
    m_op_words.push_back(word);
  return it->second;
}

void Emitter::SetBlocks(const std::vector<BlockCode>& blocks)
{
  m_block_index.clear();
  for (u32 i = 0; i < blocks.size(); ++i)
    m_block_index[blocks[i].address] = i;
}

namespace
{
const std::set<std::string>& InlineNames()
{
  static const std::set<std::string> names = [] {
    std::set<std::string> n;
    std::ifstream f(WIIRECOMP_INLINE_NAMEN);
    std::string line;
    while (std::getline(f, line))
      if (!line.empty())
        n.insert(line);
    return n;
  }();
  return names;
}

// Marker im Rohtext, werden nach der Register-Analyse ersetzt
constexpr const char* FLUSH = "\x01FLUSH\x01";
constexpr const char* RELOAD = "\x01RELOAD\x01";
// nur Gleitkomma-Register (vor/nach Code, der ppc.ps selbst liest oder schreibt)
constexpr const char* FFLUSH = "\x01" "FFLUSH\x01";
constexpr const char* FRELOAD = "\x01" "FRELOAD\x01";

void ReplaceAll(std::string& s, const std::string& from, const std::string& to)
{
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos)
  {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
}

// Registerzugriffe ppc.gpr[N] / ppc.ps[N] durch lokale Variablen gN / pN ersetzen.
// Gleitkomma-Register nur, wenn der direkt übersetzte Code überwiegt (sonst kosten die
// Rückschreib-/Lade-Paare um eingebettete Interpreter-Rümpfe mehr, als die Kopien sparen).
std::string CacheRegisters(std::string body, bool* used_out)
{
  bool used[32] = {}, written[32] = {}, fused[32] = {}, fwritten[32] = {};
  auto scan = [&](const char* prefix, bool* u, bool* w, bool fp) {
    const size_t len = std::strlen(prefix);
    for (size_t pos = 0; (pos = body.find(prefix, pos)) != std::string::npos;)
    {
      const size_t close = body.find(']', pos);
      const int n = std::stoi(body.substr(pos + len, close - pos - len));
      u[n] = true;
      size_t after = close + 1;
      while (after < body.size() && body[after] == ' ')
        ++after;
      if (after + 1 < body.size() && body[after] == '=' && body[after + 1] != '=')
        w[n] = true;
      // ppc.ps[N].SetBoth / SetPS0 / SetPS1 / Fill, und als Ziel-Referenz an Fast::*
      if (fp && (body.compare(after, 4, ".Set") == 0 || body.compare(after, 5, ".Fill") == 0 ||
                 (pos >= 5 && body.compare(pos - 5, 5, "/*Z*/") == 0)))
        w[n] = true;
      pos = close;
    }
  };
  scan("ppc.gpr[", used, written, false);
  scan("ppc.ps[", fused, fwritten, true);
  size_t zugriffe = 0, wechsel = 0;
  for (size_t pos = 0; (pos = body.find("ppc.ps[", pos)) != std::string::npos; ++pos)
    ++zugriffe;
  // nur Wechsel im normalen Ablauf zählen (eingebettete reine FP-Rümpfe), nicht die seltenen Ausweichwege
  for (size_t pos = 0; (pos = body.find("/*FW*/", pos)) != std::string::npos; ++pos)
    ++wechsel;
  ReplaceAll(body, "/*FW*/", "");
  const bool fpr = g_opt && zugriffe > 0 && wechsel * 6 <= zugriffe;

  for (int n = 31; n >= 0; --n)
  {
    if (used[n])
      ReplaceAll(body, fmt::format("ppc.gpr[{}]", n), fmt::format("g{}", n));
    if (fpr && fused[n])
      ReplaceAll(body, fmt::format("ppc.ps[{}]", n), fmt::format("p{}", n));
  }
  ReplaceAll(body, "/*Z*/", "");
  std::string flush, reload, fflush, freload, prolog;
  for (int n = 0; n < 32; ++n)
  {
    if (written[n])
      flush += fmt::format("ppc.gpr[{0}] = g{0}; ", n);
    if (used[n])
    {
      reload += fmt::format("g{0} = ppc.gpr[{0}]; ", n);
      prolog += fmt::format("  u32 g{0} = ppc.gpr[{0}];\n", n);
    }
    if (fpr && fwritten[n])
      fflush += fmt::format("ppc.ps[{0}] = p{0}; ", n);
    if (fpr && fused[n])
    {
      freload += fmt::format("p{0} = ppc.ps[{0}]; ", n);
      prolog += fmt::format("  PowerPC::PairedSingle p{0} = ppc.ps[{0}];\n", n);
    }
  }
  ReplaceAll(body, FLUSH, flush + fflush);
  ReplaceAll(body, RELOAD, reload + freload);
  ReplaceAll(body, FFLUSH, fflush);
  ReplaceAll(body, FRELOAD, freload);
  for (int n = 0; n < 32; ++n)
    used_out[n] = used[n];
  return prolog + body;
}
}  // namespace

// Speicherzugriffe mit Merker x_slow: nur der langsame Weg (MMU, Ausrichtungsfehler) kann eine Ausnahme
// auslösen. Auf dem schnellen Weg bleibt x_slow false, der Compiler streicht die Ausnahmeprüfung danach.
static bool MitLangsamMerker(std::string& code)
{
  if (code.find("Load<") == std::string::npos && code.find("Store<") == std::string::npos)
    return false;
  for (const char* f : {"Load<", "Store<"})
  {
    const std::string fn = f;
    for (size_t pos = 0; (pos = code.find(fn, pos)) != std::string::npos;)
    {
      const size_t auf = code.find(">(ppc, c, ", pos);
      if (auf == std::string::npos)
        break;
      code.replace(pos, fn.size(), fn.substr(0, fn.size() - 1) + "S<");
      const size_t a2 = code.find(">(ppc, c, ", pos) + 10;
      code.insert(a2, "x_slow, ");
      pos = a2;
    }
  }
  ReplaceAll(code, "GenerateAlignmentException(ppc, ea);", "{ GenerateAlignmentException(ppc, ea); x_slow = true; }");
  ReplaceAll(code, "!(ppc.Exceptions & EXCEPTION_DSI)", "(!x_slow || !(ppc.Exceptions & EXCEPTION_DSI))");
  return true;
}

std::string Emitter::BlockBody(const BlockCode& b, bool native, BodyInfo& info_out)
{
  std::string body;
  u32 cycles = 0, ls = 0, fp = 0;
  bool fpu_checked = false;
  UGeckoInstruction last{0};
  u32 last_addr = b.address;
  for (size_t i = 0; i < b.words.size(); ++i)
  {
    const u32 a = b.address + 4 * static_cast<u32>(i);
    const UGeckoInstruction inst{b.words[i]};
    last = inst;
    last_addr = a;
    const GekkoOPInfo* info = PPCTables::GetOpInfo(inst, a);
    cycles += info->num_cycles;
    const bool is_ls = (info->flags & FL_LOADSTORE) != 0;
    const bool is_fp = (info->flags & FL_USE_FPU) != 0;
    ls += is_ls;
    fp += is_fp;
    const bool ends = CanEndBlock(inst, a);

    body += fmt::format("  // {:08x}  {}\n", a, Common::GekkoDisassembler::Disassemble(inst.hex, a));
    if (is_fp && !fpu_checked)
    {
      fpu_checked = true;
      body += fmt::format("  if (!ppc.msr.FP) [[unlikely]] {{ {}return ExitFPUUnavailable(ppc, c, {:#x}u, {}); }}\n",
                          FLUSH, a, cycles);
    }
    if (ends)
      body += fmt::format("  ppc.pc = {:#x}u;\n  ppc.npc = {:#x}u;\n", a, a + 4);

    std::optional<std::string> code = native ? EmitNative(inst, a) : std::nullopt;
    // Häufige Paired-Single-Befehle direkt (FastFP.h) auf den Registerkopien, genauer Rumpf außerhalb.
    // /*Z*/ markiert das Zielregister als geschrieben (wird danach entfernt).
    static const std::map<std::string, int> fast_ps = {{"ps_add", 0},  {"ps_sub", 1},  {"ps_mul", 2},
                                                       {"ps_madd", 3}, {"ps_msub", 4}, {"ps_nmadd", 5},
                                                       {"ps_nmsub", 6}};
    static const std::map<std::string, std::pair<int, int>> merges = {
        {"ps_merge00", {0, 0}}, {"ps_merge01", {0, 1}}, {"ps_merge10", {1, 0}}, {"ps_merge11", {1, 1}}};
    bool skip_check = false;
    bool langsam_merker = false;
    if (g_opt && !code && native && !inst.Rc && merges.contains(info->opname))
    {
      ++m_stats.native;
      const auto [x, y] = merges.at(info->opname);
      body += fmt::format("  {{ const double x = ppc.ps[{}].PS{}AsDouble(), y = ppc.ps[{}].PS{}AsDouble(); "
                          "ppc.ps[{}].SetBoth(x, y); }}\n",
                          u32(inst.FA), x, u32(inst.FB), y, u32(inst.FD));
      skip_check = true;
    }
    else if (g_opt && !code && native && !inst.Rc && fast_ps.contains(info->opname))
    {
      ++m_stats.native;
      skip_check = true;
      const int op = fast_ps.at(info->opname);
      const u32 d = inst.FD, ra = inst.FA, rb = inst.FB, rc = inst.FC;
      std::string aufruf =
          op <= 1 ? fmt::format("Fast::AddSub<{}>(Fast::Frei(ppc), /*Z*/ppc.ps[{}], ppc.ps[{}], ppc.ps[{}])", op, d, ra, rb) :
          op == 2 ? fmt::format("Fast::Mul(Fast::Frei(ppc), /*Z*/ppc.ps[{}], ppc.ps[{}], ppc.ps[{}])", d, ra, rc) :
                    fmt::format("Fast::Madd<{}>(Fast::Frei(ppc), /*Z*/ppc.ps[{}], ppc.ps[{}], ppc.ps[{}], ppc.ps[{}])",
                                op, d, ra, rb, rc);
      body += fmt::format("  if (!{}) [[unlikely]]\n  {{\n    {}Slow_{}(ppc, c, UGeckoInstruction{{{:#010x}u}});{}\n"
                          "  if (ppc.Exceptions & (EXCEPTION_DSI | EXCEPTION_PROGRAM)) [[unlikely]] "
                          "{{ {}return ExitException(ppc, c, {:#x}u, {}); }}\n  }}\n",
                          aufruf, FFLUSH, info->opname, inst.hex, FRELOAD, FLUSH, a, cycles);
    }
    else if (code)
    {
      ++m_stats.native;
      langsam_merker = g_opt && MitLangsamMerker(*code);
      body += *code;
    }
    else if (native && (std::string(info->opname) == "psq_l" || std::string(info->opname) == "psq_lu" ||
                        std::string(info->opname) == "psq_st" || std::string(info->opname) == "psq_stu"))
    {
      // Paired-Single laden/speichern: schneller Weg für GQR-Typ Float (wie Helper_(De)Quantize),
      // sonst Dolphins genauer Rumpf.
      ++m_stats.native;
      const size_t psq_start = body.size();
      const std::string name = info->opname;
      const bool store = name.starts_with("psq_st");
      const bool update = name.ends_with("u");
      const std::string base =
          (update || inst.RA) ? fmt::format("ppc.gpr[{}] + {:#x}u", u32(inst.RA), u32(s32(inst.SIMM_12))) :
                                fmt::format("{:#x}u", u32(s32(inst.SIMM_12)));
      body += fmt::format("  {{\n    const u32 gqr = ppc.spr[SPR_GQR0 + {}];\n", u32(inst.I));
      body += fmt::format("    if (HID2(ppc).LSQE != 0 && (gqr & {:#x}u) == 0) [[likely]]\n    {{\n",
                          store ? 0x7u : 0x70000u);
      body += fmt::format("      const u32 ea = {};\n", base);
      if (!store)
      {
        if (inst.W)
          body += "      const u32 v = Load<u32>(ppc, c, ea);\n";
        else
          body += "      const u64 v = Load<u64>(ppc, c, ea);\n";
        body += "      if (!(ppc.Exceptions & EXCEPTION_DSI)) [[likely]]\n      {\n";
        if (inst.W)
          body += fmt::format("        ppc.ps[{}].SetBoth(std::bit_cast<double>(ConvertToDouble(v)), 1.0);\n",
                              u32(inst.RD));
        else
          body += fmt::format("        ppc.ps[{}].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), "
                              "std::bit_cast<double>(ConvertToDouble(u32(v))));\n",
                              u32(inst.RD));
      }
      else
      {
        body += fmt::format("      const u32 s0 = ConvertToSingleFTZ(ppc.ps[{}].PS0AsU64());\n", u32(inst.RS));
        if (inst.W)
          body += "      Store<u32>(ppc, c, ea, s0);\n";
        else
          body += fmt::format("      const u32 s1 = ConvertToSingleFTZ(ppc.ps[{}].PS1AsU64());\n"
                              "      Store<u64>(ppc, c, ea, (u64{{s0}} << 32) | u64{{s1}});\n",
                              u32(inst.RS));
        body += "      if (!(ppc.Exceptions & EXCEPTION_DSI)) [[likely]]\n      {\n";
      }
      if (update)
        body += fmt::format("        ppc.gpr[{}] = ea;\n", u32(inst.RA));
      body += "      }\n    }\n    else\n    {\n";
      if (g_opt)
        body += fmt::format("      {}\n      Slow_{}(ppc, c, UGeckoInstruction{{{:#010x}u}});\n      x_slow = true;\n      {}\n",
                            FLUSH, name, inst.hex, RELOAD);
      else
        body += fmt::format("      {}\n      {{ FastMMU m{{ppc, c}}; Inline::IC ic{{ppc, m}}; Inline::{}(ic, "
                            "UGeckoInstruction{{{:#010x}u}}); }}\n      {}\n",
                            FLUSH, name, inst.hex, RELOAD);
      body += "    }\n  }\n";
      std::string psq = body.substr(psq_start);
      langsam_merker = g_opt && MitLangsamMerker(psq);
      body.replace(psq_start, std::string::npos, psq);
    }
    else if (native && InlineNames().contains(info->opname))
    {
      // Dolphins Interpreter-Rumpf inline (bitgenau), Felder als Konstanten
      ++m_stats.inlined;
      const std::string name = info->opname;
      const bool pure = is_fp && !is_ls;
      // psq_l/psq_st greifen über FastMMU zu (protokolliert) und lesen/schreiben GPRs
      if (g_opt)
        body += fmt::format("  {}{}\n", pure ? "/*FW*/" : "", pure ? FFLUSH : FLUSH);
      else if (!pure)
        body += fmt::format("  {}\n", FLUSH);
      body += fmt::format("  {{ FastMMU m{{ppc, c}}; Inline::IC ic{{ppc, m}}; Inline::{}(ic, UGeckoInstruction{{{:#010x}u}}); }}\n",
                          name, inst.hex);
      if (g_opt)
        body += fmt::format("  {}\n", pure ? FRELOAD : RELOAD);
      else if (!pure)
        body += fmt::format("  {}\n", RELOAD);
    }
    else
    {
      if (native)
      {
        ++m_stats.interpreted;
        ++m_stats.missing_by_name[info->opname];
        // Interpreter-Aufrufe mit Wirkung außerhalb von Registern (Speicher über die MMU,
        // Systemregister, Caches) lassen sich im Prüfmodus nicht wiederholen.
        const std::string name = info->opname;
        const bool pure = (is_fp && !is_ls) || name.starts_with("cr") || name == "mcrf";
        if (!pure)
          body += "  g_slow_access = true;\n";
      }
      body += fmt::format("  {}g_ops[{}](*c.interp, UGeckoInstruction{{{:#010x}u}});\n  {}\n", FLUSH,
                          OpIndex(inst.hex), inst.hex, RELOAD);
    }
    if ((is_ls || is_fp) && !skip_check && langsam_merker)
    {
      body += fmt::format("  if (x_slow) [[unlikely]] {{ x_slow = false; if (ppc.Exceptions & (EXCEPTION_DSI | "
                          "EXCEPTION_PROGRAM)) [[unlikely]] {{ {}return ExitException(ppc, c, {:#x}u, {}); }} }}\n",
                          FLUSH, a, cycles);
    }
    else if ((is_ls || is_fp) && !skip_check)
    {
      body += fmt::format("  if (ppc.Exceptions & (EXCEPTION_DSI | EXCEPTION_PROGRAM)) [[unlikely]] "
                          "{{ {}return ExitException(ppc, c, {:#x}u, {}); }}\n",
                          FLUSH, a, cycles);
    }
  }
  const u32 next = b.address + 4 * static_cast<u32>(b.words.size());
  if (!b.ends_with_branch)
    body += fmt::format("  ppc.npc = {:#x}u;\n", next);
  body += fmt::format("  ExitEnd(ppc, {}, {}, {});\n", cycles, ls, fp);
  info_out.last = last;
  info_out.last_addr = last_addr;
  info_out.next = next;
  return body;
}

std::string Emitter::EmitBlock(const BlockCode& b, bool native)
{
  BodyInfo bi;
  std::string body = BlockBody(b, native, bi);
  // vor ExitEnd zurückschreiben (Blockmodus verlässt die Funktion immer)
  body.insert(body.rfind("  ExitEnd("), std::string("  ") + FLUSH + "\n");
  const UGeckoInstruction last = bi.last;
  const u32 last_addr = bi.last_addr;
  const u32 next = bi.next;

  // Verkettung (nur native Fassung)
  if (native)
  {
    std::vector<u32> targets;
    bool dynamic = false;
    const std::string op = PPCTables::GetOpInfo(last, last_addr)->opname;
    if (!b.ends_with_branch)
      targets.push_back(next);
    else if (op == "bx")
      targets.push_back(u32(SignExt26(last.LI << 2)) + (last.AA ? 0 : last_addr));
    else if (op == "bcx")
    {
      targets.push_back(u32(SignExt16(s16(last.BD << 2))) + (last.AA ? 0 : last_addr));
      targets.push_back(last_addr + 4);
    }
    else if (op == "bclrx" || op == "bcctrx")
    {
      dynamic = true;
      targets.push_back(last_addr + 4);  // nicht genommener Zweig
    }
    std::string chain;
    for (u32 t : targets)
    {
      auto it = m_block_index.find(t);
      if (it == m_block_index.end() || t == b.address)
        continue;
      chain += fmt::format("    if (ppc.pc == {0:#x}u && g_valid[{1}])\n    {{\n"
                           "      bool b_{2:08x}(PowerPC::PowerPCState&, const Ctx&);\n"
                           "      [[clang::musttail]] return b_{2:08x}(ppc, c);\n    }}\n",
                           t, it->second, t);
    }
    if (dynamic)
    {
      chain += fmt::format("    if (ppc.pc != {:#x}u)\n    {{\n      if (const BlockFn f = ChainLookup(ppc.pc))\n"
                           "        [[clang::musttail]] return f(ppc, c);\n    }}\n",
                           b.address);
    }
    if (!chain.empty())
      body += "  if (CanChain(ppc))\n  {\n" + chain + "  }\n";
  }
  body += "  return true;\n";

  bool used[32];
  std::string s = fmt::format("bool {}_{:08x}(PowerPC::PowerPCState& ppc, const Ctx& c)\n{{\n",
                              native ? "b" : "r", b.address);
  if (g_opt)
    s += "  bool x_slow = false;\n";
  s += CacheRegisters(std::move(body), used);
  return s + "}\n\n";
}


// ---------------------------------------------------------------------------------------------
// Funktionsmodus
// ---------------------------------------------------------------------------------------------
namespace
{
constexpr u32 MAX_FUNC_INSTRUCTIONS = 3000;

struct Exits
{
  std::vector<u32> intra;  // statische Ziele, die in der Funktion bleiben dürfen
  u32 call_target = 0;     // bl-Ziel (0 = keins)
  bool has_call = false;
};

u32 BranchTarget(UGeckoInstruction i, u32 a)
{
  if (i.OPCD == 18)
    return u32(SignExt26(i.LI << 2)) + (i.AA ? 0 : a);
  return u32(SignExt16(s16(i.BD << 2))) + (i.AA ? 0 : a);
}

Exits BlockExits(const BlockCode& b)
{
  Exits e;
  const u32 last_addr = b.address + 4 * u32(b.words.size() - 1);
  const u32 next = last_addr + 4;
  if (!b.ends_with_branch)
  {
    e.intra.push_back(next);
    return e;
  }
  const UGeckoInstruction i{b.words.back()};
  const std::string op = PPCTables::GetOpInfo(i, last_addr)->opname;
  if (op == "bx")
  {
    if (i.LK)
    {
      e.has_call = true;
      e.call_target = BranchTarget(i, last_addr);
      e.intra.push_back(next);  // Rückkehrstelle
    }
    else
      e.intra.push_back(BranchTarget(i, last_addr));
  }
  else if (op == "bcx")
  {
    if (i.LK)
    {
      e.has_call = true;
      e.call_target = BranchTarget(i, last_addr);
    }
    else
      e.intra.push_back(BranchTarget(i, last_addr));
    e.intra.push_back(next);
  }
  else if (op == "bclrx" || op == "bcctrx")
  {
    e.intra.push_back(next);  // nicht genommen bzw. Rückkehrstelle bei bctrl
  }
  return e;
}

// Wie PPCAnalyzer::IsBusyWaitLoop, aber ohne Registerregel (eher zu viele Schleifen gehen an
// Dolphin zurück, das ist korrekt und kostet höchstens Tempo).
bool MaybeBusyWait(const BlockCode& b)
{
  const u32 last_addr = b.address + 4 * u32(b.words.size() - 1);
  const UGeckoInstruction li{b.words.back()};
  const std::string op = PPCTables::GetOpInfo(li, last_addr)->opname;
  if (op != "bx" && op != "bcx")
    return false;
  if (li.LK || BranchTarget(li, last_addr) != b.address)
    return false;
  if (op == "bcx" && (li.BO & BO_DONT_DECREMENT_FLAG) == 0)
    return false;  // nutzt CTR
  for (size_t k = 0; k + 1 < b.words.size(); ++k)
  {
    const UGeckoInstruction i{b.words[k]};
    if (i.hex == 0x60000000)
      continue;
    const GekkoOPInfo* info = PPCTables::GetOpInfo(i, b.address + 4 * u32(k));
    if (info->type != OpType::Integer && info->type != OpType::Load)
      return false;
  }
  return true;
}
}  // namespace

std::vector<Func> Emitter::FindFunctions(const std::vector<BlockCode>& blocks)
{
  std::vector<Exits> exits(blocks.size());
  std::set<u32> entries;
  for (size_t k = 0; k < blocks.size(); ++k)
  {
    exits[k] = BlockExits(blocks[k]);
    if (exits[k].has_call && m_block_index.contains(exits[k].call_target))
      entries.insert(exits[k].call_target);
  }
  std::vector<Func> funcs;
  m_home.assign(blocks.size(), UINT32_MAX);
  // nur_neue: Rest-Blöcke (keine Aufrufziele) ziehen nur Blöcke ohne Heimat nach, sonst würde jeder
  // Zwischeneinstieg (z. B. nach FP-Unavailable) den ganzen Rest seiner Funktion verdoppeln.
  auto build = [&](u32 entry_idx, bool nur_neue) {
    Func f{blocks[entry_idx].address, {}};
    std::set<u32> seen{entry_idx};
    std::vector<u32> todo{entry_idx};
    u32 size = 0;
    while (!todo.empty())
    {
      const u32 k = todo.back();
      todo.pop_back();
      f.blocks.push_back(k);
      size += u32(blocks[k].words.size());
      if (size > MAX_FUNC_INSTRUCTIONS)
        continue;  // Rand: weitere Ziele werden über andere Funktionen erreicht
      for (u32 t : exits[k].intra)
      {
        auto it = m_block_index.find(t);
        if (it == m_block_index.end() || seen.contains(it->second))
          continue;
        if (entries.contains(t) && t != f.entry)
          continue;  // anderer Funktionsanfang
        if (nur_neue && m_home[it->second] != UINT32_MAX)
          continue;  // gehört schon zu einer Funktion: Sprung dorthin
        seen.insert(it->second);
        todo.push_back(it->second);
      }
    }
    std::sort(f.blocks.begin(), f.blocks.end());
    const u32 fi = u32(funcs.size());
    for (u32 k : f.blocks)
      if (m_home[k] == UINT32_MAX)
        m_home[k] = fi;
    funcs.push_back(std::move(f));
  };
  for (u32 e : entries)
    build(m_block_index.at(e), false);
  for (u32 k = 0; k < blocks.size(); ++k)
    if (m_home[k] == UINT32_MAX)
      build(k, true);
  m_func_entry.clear();
  for (const auto& f : funcs)
    m_func_entry.push_back(f.entry);
  return funcs;
}

void Emitter::FindSpinLoops(const std::vector<BlockCode>& blocks)
{
  // Wörter aller Blöcke nach Adresse
  std::unordered_map<u32, u32> word;
  for (const auto& b : blocks)
    for (size_t k = 0; k < b.words.size(); ++k)
      word[b.address + 4 * u32(k)] = b.words[k];
  auto name = [&](u32 a) -> std::string {
    auto it = word.find(a);
    if (it == word.end())
      return "";
    return PPCTables::GetOpInfo(UGeckoInstruction{it->second}, a)->opname;
  };
  // Zeitfunktion: nur Timebase lesen, vergleichen, verzweigen, zurückkehren (z. B. OSGetTime)
  std::unordered_map<u32, bool> time_fn;
  auto is_time_fn = [&](u32 t) {
    if (auto it = time_fn.find(t); it != time_fn.end())
      return it->second;
    bool ok = false, has_tb = false;
    for (u32 a = t; a < t + 4 * 16; a += 4)
    {
      const std::string n = name(a);
      if (n == "mftb")
        has_tb = true;
      else if (n == "bclrx")
      {
        ok = has_tb;
        break;
      }
      else if (n != "cmp" && n != "cmpl" && n != "bcx" && n != "orx" && n != "addi")
        break;
    }
    time_fn[t] = ok;
    return ok;
  };
  m_spin_edges.clear();
  for (const auto& b : blocks)
  {
    if (!b.ends_with_branch)
      continue;
    const u32 last = b.address + 4 * u32(b.words.size() - 1);
    const UGeckoInstruction li{b.words.back()};
    if (name(last) != "bcx" || li.LK || li.AA)
      continue;
    const u32 target = u32(SignExt16(s16(li.BD << 2))) + last;
    if (target > last || last - target > 4 * 64 || !m_block_index.contains(target))
      continue;
    bool ok = true, calls_time = false;
    for (u32 a = target; a < last && ok; a += 4)
    {
      const std::string n = name(a);
      const UGeckoInstruction i{word.count(a) ? word[a] : 0};
      if (n.empty())
        ok = false;
      else if (n == "bx")
      {
        const u32 t = u32(SignExt26(i.LI << 2)) + (i.AA ? 0 : a);
        if (i.LK && is_time_fn(t))
          calls_time = true;
        else
          ok = false;
      }
      else if (n == "bcx")
      {
        const u32 t = u32(SignExt16(s16(i.BD << 2))) + (i.AA ? 0 : a);
        ok = !i.LK && (t >= target && t <= last + 4 || t > last);
      }
      else
      {
        const GekkoOPInfo* info = PPCTables::GetOpInfo(i, a);
        ok = info->type == OpType::Integer || (info->type == OpType::Load && !(info->flags & FL_OUT_A));
      }
    }
    if (ok && calls_time)
      m_spin_edges.insert({b.address, target});
  }
}

std::string Emitter::EmitStub(const BlockCode& b)
{
  const u32 home = m_home[m_block_index.at(b.address)];
  return fmt::format("bool b_{:08x}(PowerPC::PowerPCState& ppc, const Ctx& c)\n{{\n"
                     "  bool f_{:08x}_{}(PowerPC::PowerPCState&, const Ctx&);\n"
                     "  [[clang::musttail]] return f_{:08x}_{}(ppc, c);\n}}\n",
                     b.address, m_func_entry[home], home, m_func_entry[home], home);
}

namespace
{
// Schnellwege für SDK-Matrixfunktionen (runtime/Mathe.h, werkzeuge/mathe-gen.py): gleiche Befehlswörter,
// bei maskierten Stellen (lis/addi mit Adresse) nur die oberen 16 Bit
struct MatheSignatur
{
  const char* name;
  std::vector<u32> words;
  std::vector<u32> masked;
};

const std::vector<MatheSignatur>& MatheSignaturen()
{
  static const std::vector<MatheSignatur> s = {
      {"PSMTXCopy", {0xe0030000u, 0xf0040000u, 0xe0230008u, 0xf0240008u, 0xe0430010u, 0xf0440010u, 0xe0630018u, 0xf0640018u, 0xe0830020u, 0xf0840020u, 0xe0a30028u, 0xf0a40028u, 0x4e800020u}, {}},
      {"PSMTXConcat", {0x9421ffc0u, 0xe0030000u, 0xd9c10008u, 0xe0c40000u, 0x3cc08038u, 0xe0e40008u, 0xd9e10010u, 0x38c65a08u, 0xdbe10028u, 0xe1040010u, 0x11860018u, 0xe0430010u, 0x11a70018u, 0xe3e60000u, 0x11c60098u, 0xe1240018u, 0x11e70098u, 0xe0230008u, 0x1188601eu, 0xe0630018u, 0x11c8709eu, 0xe1440020u, 0x11a9681eu, 0xe1640028u, 0x11e9789eu, 0xe0830020u, 0xe0a30028u, 0x118a605cu, 0x11ab685cu, 0x11ca70dcu, 0x11eb78dcu, 0xf1850000u, 0x10460118u, 0x11bf685eu, 0x10070118u, 0xf1c50010u, 0x11ff78deu, 0xf1a50008u, 0x1048111eu, 0x1009011eu, 0x104a115cu, 0xc9c10008u, 0xf1e50018u, 0x100b015cu, 0xf0450020u, 0x101f015eu, 0xc9e10010u, 0xf0050028u, 0xcbe10028u, 0x38210040u, 0x4e800020u}, {4, 7}},
      {"PSMTXMultVec", {0xe0040000u, 0xe0430000u, 0xe0248008u, 0x10820032u, 0xe0630008u, 0x10a3207au, 0xe1030010u, 0x10c52994u, 0xe1230018u, 0x11480032u, 0xf0c58000u, 0x1169507au, 0xe0430020u, 0x118b5b14u, 0xe0630028u, 0x10820032u, 0xf1858004u, 0x10a3207au, 0x10c52994u, 0xf0c58008u, 0x4e800020u}, {}},
  };
  return s;
}

// Aufruf des Schnellwegs, wenn der Funktionsanfang einer Signatur entspricht
std::string MatheAufruf(const BlockCode& b)
{
  for (const auto& s : MatheSignaturen())
  {
    if (b.words.size() < s.words.size())
      continue;
    bool gleich = true;
    std::string args;
    for (size_t i = 0; i < s.words.size() && gleich; ++i)
    {
      const bool maskiert = std::find(s.masked.begin(), s.masked.end(), u32(i)) != s.masked.end();
      gleich = maskiert ? (b.words[i] & 0xFFFF0000u) == (s.words[i] & 0xFFFF0000u) : b.words[i] == s.words[i];
      if (maskiert)
        args += fmt::format(", {:#010x}u", b.words[i]);
    }
    if (gleich)
      return fmt::format("  if (ppc.pc == {:#x}u && Mathe::An() && Mathe::{}(ppc, c{})) [[likely]]\n    return true;\n",
                         b.address, s.name, args);
  }
  return {};
}
}  // namespace

std::string Emitter::EmitFunction(const Func& f, u32 fi, const std::vector<BlockCode>& blocks)
{
  std::set<u32> labels;
  for (u32 k : f.blocks)
    labels.insert(blocks[k].address);
  auto fname = [&](u32 home) { return fmt::format("f_{:08x}_{}", m_func_entry[home], home); };
  auto decl = [&](u32 home) {
    return fmt::format("bool {}(PowerPC::PowerPCState&, const Ctx&);", fname(home));
  };

  std::string body;
  for (u32 k : f.blocks)
    if (blocks[k].address == m_func_entry[fi])
      body += MatheAufruf(blocks[k]);
  body += "  switch (ppc.pc)\n  {\n";
  for (u32 k : f.blocks)
    body += fmt::format("  case {0:#x}u: goto L_{0:08x};\n", blocks[k].address);
  body += "  default: return true;\n  }\n";

  for (u32 k : f.blocks)
  {
    const BlockCode& b = blocks[k];
    BodyInfo bi;
    body += fmt::format("L_{:08x}:\n  {{\n", b.address);
    body += BlockBody(b, true, bi);
    const Exits ex = BlockExits(b);
    const bool busy = MaybeBusyWait(b);
    body += fmt::format("  if (!CanChain(ppc)) [[unlikely]] {{ {}return true; }}\n", FLUSH);

    auto go_static = [&](u32 t) {
      auto it = m_block_index.find(t);
      if (it == m_block_index.end())
        return;
      if (t == b.address && busy)
        return;  // mögliche Warteschleife: über Dolphin (Idle-Erkennung)
      if (m_spin_edges.contains({b.address, t}))
      {
        // Zeit-Warteschleife: Rest der Zeitscheibe überspringen, danach prüft die Schleife erneut
        body += fmt::format("  if (ppc.pc == {:#x}u) {{ SpinIdle(c); goto X_ret; }}\n", t);
        return;
      }
      if (labels.contains(t))
        body += fmt::format("  if (ppc.pc == {:#x}u && g_valid[{}]) goto L_{:08x};\n", t, it->second, t);
      else
      {
        const u32 home = m_home[it->second];
        body += fmt::format("  if (ppc.pc == {:#x}u && g_valid[{}])\n  {{\n    {}\n    {}\n"
                            "    [[clang::musttail]] return {}(ppc, c);\n  }}\n",
                            t, it->second, FLUSH, decl(home), fname(home));
      }
    };

    const std::string op = PPCTables::GetOpInfo(bi.last, bi.last_addr)->opname;
    const bool is_bcctr = b.ends_with_branch && op == "bcctrx";
    const bool is_call_ctr = is_bcctr && bi.last.LK_3;
    if (ex.has_call)
    {
      // bl: echter Aufruf, danach an der Rückkehrstelle weiter
      auto it = m_block_index.find(ex.call_target);
      if (it != m_block_index.end())
      {
        const u32 home = m_home[it->second];
        const u32 ret = bi.next;
        body += fmt::format("  if (ppc.pc == {:#x}u && g_valid[{}] && g_depth < 256)\n  {{\n    {}\n    {}\n"
                            "    ++g_depth;\n    {}(ppc, c);\n    --g_depth;\n    {}\n",
                            ex.call_target, it->second, FLUSH, decl(home), fname(home), RELOAD);
        auto rt = m_block_index.find(ret);
        if (rt != m_block_index.end() && labels.contains(ret))
          body += fmt::format("    if (ppc.pc == {:#x}u && CanChain(ppc) && g_valid[{}]) goto L_{:08x};\n",
                              ret, rt->second, ret);
        body += fmt::format("    {}return true;\n  }}\n", FLUSH);
      }
      for (u32 t : ex.intra)
        if (t != bi.next || op == "bcx")
          go_static(t);
      if (op == "bcx")
        go_static(bi.next);
    }
    else if (is_call_ctr)
    {
      const u32 ret = bi.next;
      body += fmt::format("  if (const BlockFn fn = ChainLookup(ppc.pc); fn && g_depth < 256)\n  {{\n    {}\n"
                          "    ++g_depth;\n    fn(ppc, c);\n    --g_depth;\n    {}\n",
                          FLUSH, RELOAD);
      auto rt = m_block_index.find(ret);
      if (rt != m_block_index.end() && labels.contains(ret))
        body += fmt::format("    if (ppc.pc == {:#x}u && CanChain(ppc) && g_valid[{}]) goto L_{:08x};\n",
                            ret, rt->second, ret);
      body += fmt::format("    {}return true;\n  }}\n", FLUSH);
    }
    else
    {
      for (u32 t : ex.intra)
        go_static(t);
      // Blockende ohne Sprung (mtmsr u. a.): der Interpreter-Rumpf hat Ausnahmen schon geprüft und
      // pc gesetzt. Ist pc der Folgebefehl, direkt weiter statt über den Verteiler (Schalter)
      if (b.ends_with_branch && op != "bx" && op != "bcx" && op != "bclrx" && op != "bcctrx")
      {
        body += "  if (KetteNachEnde())\n  {\n";
        go_static(bi.next);
        body += "  }\n";
      }
      if (is_bcctr)
      {
        body += fmt::format("  {{\n    {}\n    if (const BlockFn fn = ChainLookup(ppc.pc))\n"
                            "      [[clang::musttail]] return fn(ppc, c);\n  }}\n",
                            FLUSH);
      }
    }
    body += fmt::format("  {}return true;\n  }}\n", FLUSH);
  }

  // Seiten-Cache und Verkettungsbedingung als lokale Variablen
  ReplaceAll(body, RELOAD, std::string(RELOAD) + " chain_ok = ChainAllowed(ppc);");
  ReplaceAll(body, "CanChain(ppc)", "(chain_ok && ppc.downcount > 0)");

  // Gemeinsame Ausstiege: einmal zurückschreiben statt an jeder Stelle
  {
    for (const char* kind : {"ExitException", "ExitFPUUnavailable"})
    {
      const std::string pre = std::string("{ ") + FLUSH + "return " + kind + "(ppc, c, ";
      std::string outs;
      size_t pos = 0;
      while (true)
      {
        const size_t hit = body.find(pre, pos);
        if (hit == std::string::npos)
        {
          outs.append(body, pos, std::string::npos);
          break;
        }
        const size_t args = hit + pre.size();
        const size_t comma = body.find(", ", args);
        const size_t close = body.find("); }", comma);
        outs.append(body, pos, hit - pos);
        outs += fmt::format("{{ x_pc = {}; x_cyc = {}; goto X_{}; }}", body.substr(args, comma - args),
                            body.substr(comma + 2, close - comma - 2), kind);
        pos = close + 4;
      }
      body = std::move(outs);
    }
    ReplaceAll(body, std::string(FLUSH) + "return true;", "goto X_ret;");
  }
  body += fmt::format("X_ret:\n  {}return true;\nX_ExitException:\n  {}return ExitException(ppc, c, x_pc, x_cyc);\n"
                      "X_ExitFPUUnavailable:\n  {}return ExitFPUUnavailable(ppc, c, x_pc, x_cyc);\n",
                      FLUSH, FLUSH, FLUSH);

  bool used[32];
  std::string s = fmt::format("bool {}(PowerPC::PowerPCState& ppc, const Ctx& c)\n{{\n", fname(fi));
  s += "  u32 x_pc = 0, x_cyc = 0;\n  bool chain_ok = ChainAllowed(ppc);\n";
  if (g_opt)
    s += "  bool x_slow = false;\n";
  s += CacheRegisters(std::move(body), used);
  return s + "}\n\n";
}

std::string Emitter::EmitTable(const std::string& game_id, const std::vector<BlockCode>& blocks,
                               bool with_ref)
{
  std::string s = FileHeader();
  for (const auto& b : blocks)
  {
    s += fmt::format("bool b_{:08x}(PowerPC::PowerPCState&, const Ctx&);\n", b.address);
    if (with_ref)
      s += fmt::format("bool r_{:08x}(PowerPC::PowerPCState&, const Ctx&);\n", b.address);
  }
  s += fmt::format("\nInterpOp g_ops[{}];\n", std::max<size_t>(1, m_op_words.size()));
  s += fmt::format("u16 g_valid[{}];\n", std::max<size_t>(1, blocks.size()));
  s += fmt::format("static const u32 s_op_words[{}] = {{\n", std::max<size_t>(1, m_op_words.size()));
  for (u32 w : m_op_words)
    s += fmt::format("  {:#010x}u,\n", w);
  s += "};\n\nstatic const Block s_blocks[] = {\n";
  for (const auto& b : blocks)
  {
    s += fmt::format("  {{{:#010x}u, {}, {:#010x}u, b_{:08x}, {}}},\n", b.address, b.words.size(),
                     HashInstructions(b.words.data(), static_cast<u32>(b.words.size())), b.address,
                     with_ref ? fmt::format("r_{:08x}", b.address) : "nullptr");
  }
  s += "};\n";
  s += FileFooter();
  s += fmt::format("\nextern \"C\" const WiiRecomp::Table wiirecomp_table = {{\"{}\", "
                   "WiiRecomp::Gen::s_blocks, {}, WiiRecomp::Gen::s_op_words, WiiRecomp::Gen::g_ops, "
                   "{}, WiiRecomp::Gen::g_valid}};\n",
                   game_id, blocks.size(), m_op_words.size());
  return s;
}
}  // namespace WiiRecomp::Gen
