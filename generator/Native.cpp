// WiiRecomp-Generator: native Übersetzung einzelner Instruktionen (Stufe 1).
//
// Jede Übersetzung bildet exakt Dolphins Interpreter nach (Interpreter_*.cpp), mit den
// Feldern der Instruktion als Konstanten. Was hier fehlt, läuft über den Interpreter.
// Load/Store-Instruktionen schreiben Register nur, wenn kein DSI auftrat (wie der Interpreter);
// die Exception-Prüfung danach setzt Emit.cpp.

#include <functional>
#include <initializer_list>
#include <string>
#include <unordered_map>

#include <fmt/format.h>

#include "Core/PowerPC/Gekko.h"
#include "Core/PowerPC/PPCTables.h"
#include "Emit.h"

namespace WiiRecomp::Gen
{
namespace
{
using R = std::optional<std::string>;
using Fn = std::function<R(UGeckoInstruction, u32)>;

std::string Hex(u32 v)
{
  return fmt::format("{:#x}u", v);
}
std::string Simm(UGeckoInstruction i)
{
  return Hex(u32(s32(i.SIMM_16)));
}
std::string Gpr(u32 r)
{
  return fmt::format("ppc.gpr[{}]", r);
}
std::string Cr0(UGeckoInstruction i, const std::string& reg)
{
  return i.Rc ? fmt::format("  UpdateCR0(ppc, {});\n", reg) : "";
}

std::string EaD(UGeckoInstruction i)
{
  return i.RA ? fmt::format("{} + {}", Gpr(i.RA), Simm(i)) : Simm(i);
}
std::string EaDU(UGeckoInstruction i)
{
  return fmt::format("{} + {}", Gpr(i.RA), Simm(i));
}
std::string EaX(UGeckoInstruction i)
{
  return i.RA ? fmt::format("{} + {}", Gpr(i.RA), Gpr(i.RB)) : Gpr(i.RB);
}
std::string EaXU(UGeckoInstruction i)
{
  return fmt::format("{} + {}", Gpr(i.RA), Gpr(i.RB));
}

std::string LoadInt(const char* type, bool sext, u32 rd, u32 ra, const std::string& ea, bool update)
{
  std::string val = fmt::format("Load<{}>(ppc, c, ea)", type);
  if (sext)
    val = fmt::format("u32(s32(s16({})))", val);
  std::string s = fmt::format("  {{\n    const u32 ea = {};\n    const u32 v = {};\n", ea, val);
  s += "    if (!(ppc.Exceptions & EXCEPTION_DSI)) [[likely]]\n    {\n";
  s += fmt::format("      ppc.gpr[{}] = v;\n", rd);
  if (update)
    s += fmt::format("      ppc.gpr[{}] = ea;\n", ra);
  return s + "    }\n  }\n";
}

std::string StoreInt(const char* type, u32 rs, u32 ra, const std::string& ea, bool update)
{
  std::string s = fmt::format("  {{\n    const u32 ea = {};\n    Store<{}>(ppc, c, ea, ppc.gpr[{}]);\n",
                              ea, type, rs);
  if (update)
    s += fmt::format("    if (!(ppc.Exceptions & EXCEPTION_DSI)) [[likely]]\n      ppc.gpr[{}] = ea;\n",
                     ra);
  return s + "  }\n";
}

std::string LoadFloat(bool dbl, u32 fd, u32 ra, const std::string& ea, bool update)
{
  std::string s = fmt::format("  {{\n    const u32 ea = {};\n", ea);
  s += "    if ((ea & 3) != 0) [[unlikely]]\n    {\n      GenerateAlignmentException(ppc, ea);\n    }\n";
  s += "    else\n    {\n";
  s += dbl ? "      const u64 v = Load<u64>(ppc, c, ea);\n" : "      const u32 v = Load<u32>(ppc, c, ea);\n";
  s += "      if (!(ppc.Exceptions & EXCEPTION_DSI)) [[likely]]\n      {\n";
  s += dbl ? fmt::format("        ppc.ps[{}].SetPS0(v);\n", fd) :
             fmt::format("        ppc.ps[{}].Fill(ConvertToDouble(v));\n", fd);
  if (update)
    s += fmt::format("        ppc.gpr[{}] = ea;\n", ra);
  return s + "      }\n    }\n  }\n";
}

std::string StoreFloat(bool dbl, u32 fs, u32 ra, const std::string& ea, bool update)
{
  std::string s = fmt::format("  {{\n    const u32 ea = {};\n", ea);
  s += "    if ((ea & 3) != 0) [[unlikely]]\n    {\n      GenerateAlignmentException(ppc, ea);\n    }\n";
  s += "    else\n    {\n";
  s += dbl ? fmt::format("      Store<u64>(ppc, c, ea, ppc.ps[{}].PS0AsU64());\n", fs) :
             fmt::format("      Store<u32>(ppc, c, ea, ConvertToSingle(ppc.ps[{}].PS0AsU64()));\n", fs);
  if (update)
    s += fmt::format("      if (!(ppc.Exceptions & EXCEPTION_DSI)) [[likely]]\n        ppc.gpr[{}] = ea;\n",
                     ra);
  return s + "    }\n  }\n";
}

std::string AddForm(bool update_ca, u32 rd, bool rc, const std::string& a, const std::string& b,
                    const std::string& carry)
{
  return fmt::format("  ppc.gpr[{}] = Add<{}, {}>(ppc, {}, {}, {});\n", rd, update_ca, rc, a, b, carry);
}

std::string CondTest(u32 bo, u32 bi)
{
  if (bo & 0x10)
    return "true";
  return fmt::format("ppc.cr.GetBit({}) == {}u", bi, (bo >> 3) & 1);
}

std::string CounterTest(u32 bo)
{
  if (bo & 0x04)
    return "true";
  return fmt::format("(ppc.spr[SPR_CTR] != 0) == {}", ((bo >> 1) & 1) ? "false" : "true");
}

std::unordered_map<std::string, Fn> BuildTable()
{
  std::unordered_map<std::string, Fn> m;
  // ---- D-Form ----
  m["addi"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = {};\n", Gpr(i.RD), i.RA ? Gpr(i.RA) + " + " + Simm(i) : Simm(i));
  };
  m["addis"] = [](UGeckoInstruction i, u32) -> R {
    const std::string imm = Hex(u32(i.SIMM_16 << 16));
    return fmt::format("  {} = {};\n", Gpr(i.RD), i.RA ? Gpr(i.RA) + " + " + imm : imm);
  };
  m["addic"] = [](UGeckoInstruction i, u32) -> R {
    return AddForm(true, i.RD, false, Gpr(i.RA), Simm(i), "0");
  };
  m["addic_rc"] = [](UGeckoInstruction i, u32) -> R {
    return AddForm(true, i.RD, true, Gpr(i.RA), Simm(i), "0");
  };
  m["subfic"] = [](UGeckoInstruction i, u32) -> R {
    return AddForm(true, i.RD, false, "~" + Gpr(i.RA), Simm(i), "1");
  };
  m["mulli"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = u32(s32({}) * {});\n", Gpr(i.RD), Gpr(i.RA), s32(i.SIMM_16));
  };
  m["ori"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = {} | {};\n", Gpr(i.RA), Gpr(i.RS), Hex(i.UIMM));
  };
  m["oris"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = {} | {};\n", Gpr(i.RA), Gpr(i.RS), Hex(u32{i.UIMM} << 16));
  };
  m["xori"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = {} ^ {};\n", Gpr(i.RA), Gpr(i.RS), Hex(i.UIMM));
  };
  m["xoris"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = {} ^ {};\n", Gpr(i.RA), Gpr(i.RS), Hex(u32{i.UIMM} << 16));
  };
  m["andi_rc"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {0} = {1} & {2};\n  UpdateCR0(ppc, {0});\n", Gpr(i.RA), Gpr(i.RS),
                       Hex(i.UIMM));
  };
  m["andis_rc"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {0} = {1} & {2};\n  UpdateCR0(ppc, {0});\n", Gpr(i.RA), Gpr(i.RS),
                       Hex(u32{i.UIMM} << 16));
  };
  m["cmpi"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  IntCompare<s32>(ppc, {}, s32({}), s32({}));\n", u32(i.CRFD), Gpr(i.RA),
                       s32(i.SIMM_16));
  };
  m["cmpli"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  IntCompare<u32>(ppc, {}, {}, {});\n", u32(i.CRFD), Gpr(i.RA), Hex(i.UIMM));
  };
  // ---- X-Form Logik ----
  auto logic = [&m](const char* name, const char* expr) {
    m[name] = [expr](UGeckoInstruction i, u32) -> R {
      const std::string e = fmt::format(fmt::runtime(expr), Gpr(i.RS), Gpr(i.RB));
      return fmt::format("  {} = {};\n", Gpr(i.RA), e) + Cr0(i, Gpr(i.RA));
    };
  };
  logic("andx", "{0} & {1}");
  logic("andcx", "{0} & ~{1}");
  logic("orx", "{0} | {1}");
  logic("orcx", "{0} | (~{1})");
  logic("xorx", "{0} ^ {1}");
  logic("norx", "~({0} | {1})");
  logic("nandx", "~({0} & {1})");
  logic("eqvx", "~({0} ^ {1})");
  logic("slwx", "({1} & 0x20u) != 0 ? 0u : ({0} << ({1} & 0x1fu))");
  logic("srwx", "({1} & 0x20u) != 0 ? 0u : ({0} >> ({1} & 0x1fu))");
  m["extsbx"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = u32(s32(s8({})));\n", Gpr(i.RA), Gpr(i.RS)) + Cr0(i, Gpr(i.RA));
  };
  m["extshx"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = u32(s32(s16({})));\n", Gpr(i.RA), Gpr(i.RS)) + Cr0(i, Gpr(i.RA));
  };
  m["cntlzwx"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = u32(std::countl_zero({}));\n", Gpr(i.RA), Gpr(i.RS)) +
           Cr0(i, Gpr(i.RA));
  };
  m["srawix"] = [](UGeckoInstruction i, u32) -> R {
    const u32 sh = i.SH;
    std::string s = fmt::format("  {{\n    const s32 rrs = s32({});\n", Gpr(i.RS));
    s += fmt::format("    {} = u32(rrs >> {});\n", Gpr(i.RA), sh);
    if (sh == 0)
      s += "    ppc.SetCarry(0);\n";
    else
      s += fmt::format("    ppc.SetCarry(rrs < 0 && (u32(rrs) << {}) != 0);\n", 32 - sh);
    return s + "  }\n" + Cr0(i, Gpr(i.RA));
  };
  m["srawx"] = [](UGeckoInstruction i, u32) -> R {
    std::string s = fmt::format("  {{\n    const u32 rb = {};\n    const s32 rrs = s32({});\n",
                                Gpr(i.RB), Gpr(i.RS));
    s += "    if ((rb & 0x20) != 0)\n    {\n";
    s += fmt::format("      {} = rrs < 0 ? 0xFFFFFFFFu : 0u;\n", Gpr(i.RA));
    s += "      ppc.SetCarry(rrs < 0 ? 1 : 0);\n    }\n    else\n    {\n";
    s += "      const u32 amount = rb & 0x1f;\n";
    s += fmt::format("      {} = u32(rrs >> amount);\n", Gpr(i.RA));
    s += "      ppc.SetCarry(rrs < 0 && amount > 0 && (u32(rrs) << (32 - amount)) != 0);\n";
    return s + "    }\n  }\n" + Cr0(i, Gpr(i.RA));
  };
  // ---- Rotation ----
  m["rlwinmx"] = [](UGeckoInstruction i, u32) -> R {
    const u32 mask = MakeRotationMask(i.MB, i.ME);
    const std::string rot = i.SH ? fmt::format("std::rotl({}, {})", Gpr(i.RS), u32(i.SH)) : Gpr(i.RS);
    return fmt::format("  {} = {} & {};\n", Gpr(i.RA), rot, Hex(mask)) + Cr0(i, Gpr(i.RA));
  };
  m["rlwimix"] = [](UGeckoInstruction i, u32) -> R {
    const u32 mask = MakeRotationMask(i.MB, i.ME);
    const std::string rot = i.SH ? fmt::format("std::rotl({}, {})", Gpr(i.RS), u32(i.SH)) : Gpr(i.RS);
    return fmt::format("  {0} = ({0} & {1}) | ({2} & {3});\n", Gpr(i.RA), Hex(~mask), rot,
                       Hex(mask)) +
           Cr0(i, Gpr(i.RA));
  };
  m["rlwnmx"] = [](UGeckoInstruction i, u32) -> R {
    const u32 mask = MakeRotationMask(i.MB, i.ME);
    return fmt::format("  {} = std::rotl({}, int({} & 0x1fu)) & {};\n", Gpr(i.RA), Gpr(i.RS),
                       Gpr(i.RB), Hex(mask)) +
           Cr0(i, Gpr(i.RA));
  };
  // ---- XO-Form Arithmetik (OE-Varianten heißen in Dolphin eigens, z. B. addox) ----
  auto xo = [&m](const char* name, bool ca, const char* a, const char* b, const char* carry) {
    m[name] = [=](UGeckoInstruction i, u32) -> R {
      if (i.OE)
        return std::nullopt;
      auto subst = [&](const std::string& x) -> std::string {
        if (x == "A")
          return Gpr(i.RA);
        if (x == "~A")
          return "~" + Gpr(i.RA);
        if (x == "B")
          return Gpr(i.RB);
        if (x == "CA")
          return "ppc.GetCarry()";
        return x;
      };
      return AddForm(ca, i.RD, i.Rc, subst(a), subst(b), subst(carry));
    };
  };
  xo("addx", false, "A", "B", "0");
  xo("subfx", false, "~A", "B", "1");
  xo("negx", false, "~A", "0", "1");
  xo("addcx", true, "A", "B", "0");
  xo("addex", true, "A", "B", "CA");
  xo("addzex", true, "A", "0", "CA");
  xo("addmex", true, "A", "0xFFFFFFFFu", "CA");
  xo("subfcx", true, "~A", "B", "1");
  xo("subfex", true, "~A", "B", "CA");
  xo("subfzex", true, "~A", "0", "CA");
  xo("subfmex", true, "~A", "0xFFFFFFFFu", "CA");
  m["mullwx"] = [](UGeckoInstruction i, u32) -> R {
    if (i.OE)
      return std::nullopt;
    return fmt::format("  {} = u32(s64(s32({})) * s64(s32({})));\n", Gpr(i.RD), Gpr(i.RA),
                       Gpr(i.RB)) +
           Cr0(i, Gpr(i.RD));
  };
  m["mulhwx"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = u32((s64(s32({})) * s64(s32({}))) >> 32);\n", Gpr(i.RD), Gpr(i.RA),
                       Gpr(i.RB)) +
           Cr0(i, Gpr(i.RD));
  };
  m["mulhwux"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = u32((u64({}) * u64({})) >> 32);\n", Gpr(i.RD), Gpr(i.RA),
                       Gpr(i.RB)) +
           Cr0(i, Gpr(i.RD));
  };
  m["divwx"] = [](UGeckoInstruction i, u32) -> R {
    if (i.OE)
      return std::nullopt;
    std::string s = fmt::format("  {{\n    const s32 a = s32({});\n    const s32 b = s32({});\n",
                                Gpr(i.RA), Gpr(i.RB));
    s += "    if (b == 0 || (u32(a) == 0x80000000u && b == -1))\n";
    s += fmt::format("      {0} = a < 0 ? 0xFFFFFFFFu : 0u;\n    else\n      {0} = u32(a / b);\n  }}\n",
                     Gpr(i.RD));
    return s + Cr0(i, Gpr(i.RD));
  };
  m["divwux"] = [](UGeckoInstruction i, u32) -> R {
    if (i.OE)
      return std::nullopt;
    return fmt::format("  {{\n    const u32 a = {};\n    const u32 b = {};\n    {} = b == 0 ? 0u : a / b;\n  }}\n",
                       Gpr(i.RA), Gpr(i.RB), Gpr(i.RD)) +
           Cr0(i, Gpr(i.RD));
  };
  m["cmp"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  IntCompare<s32>(ppc, {}, s32({}), s32({}));\n", u32(i.CRFD), Gpr(i.RA),
                       Gpr(i.RB));
  };
  m["cmpl"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  IntCompare<u32>(ppc, {}, {}, {});\n", u32(i.CRFD), Gpr(i.RA), Gpr(i.RB));
  };
  // ---- Laden/Speichern ----
  struct LS
  {
    const char* name;
    const char* type;
    bool sext, store, update, indexed;
  };
  for (const LS& l : std::initializer_list<LS>{
           {"lbz", "u8", false, false, false, false},  {"lbzu", "u8", false, false, true, false},
           {"lbzx", "u8", false, false, false, true},  {"lbzux", "u8", false, false, true, true},
           {"lhz", "u16", false, false, false, false}, {"lhzu", "u16", false, false, true, false},
           {"lhzx", "u16", false, false, false, true}, {"lhzux", "u16", false, false, true, true},
           {"lha", "u16", true, false, false, false},  {"lhau", "u16", true, false, true, false},
           {"lhax", "u16", true, false, false, true},  {"lhaux", "u16", true, false, true, true},
           {"lwz", "u32", false, false, false, false}, {"lwzu", "u32", false, false, true, false},
           {"lwzx", "u32", false, false, false, true}, {"lwzux", "u32", false, false, true, true},
           {"stb", "u8", false, true, false, false},   {"stbu", "u8", false, true, true, false},
           {"stbx", "u8", false, true, false, true},   {"stbux", "u8", false, true, true, true},
           {"sth", "u16", false, true, false, false},  {"sthu", "u16", false, true, true, false},
           {"sthx", "u16", false, true, false, true},  {"sthux", "u16", false, true, true, true},
           {"stw", "u32", false, true, false, false},  {"stwu", "u32", false, true, true, false},
           {"stwx", "u32", false, true, false, true},  {"stwux", "u32", false, true, true, true},
       })
  {
    m[l.name] = [l](UGeckoInstruction i, u32) -> R {
      const std::string ea = l.indexed ? (l.update ? EaXU(i) : EaX(i)) : (l.update ? EaDU(i) : EaD(i));
      return l.store ? StoreInt(l.type, i.RS, i.RA, ea, l.update) :
                       LoadInt(l.type, l.sext, i.RD, i.RA, ea, l.update);
    };
  }
  struct LSF
  {
    const char* name;
    bool dbl, store, update, indexed;
  };
  for (const LSF& l : std::initializer_list<LSF>{
           {"lfs", false, false, false, false}, {"lfsu", false, false, true, false},
           {"lfsx", false, false, false, true}, {"lfsux", false, false, true, true},
           {"lfd", true, false, false, false},  {"lfdu", true, false, true, false},
           {"lfdx", true, false, false, true},  {"lfdux", true, false, true, true},
           {"stfs", false, true, false, false}, {"stfsu", false, true, true, false},
           {"stfsx", false, true, false, true}, {"stfsux", false, true, true, true},
           {"stfd", true, true, false, false},  {"stfdu", true, true, true, false},
           {"stfdx", true, true, false, true},  {"stfdux", true, true, true, true},
       })
  {
    m[l.name] = [l](UGeckoInstruction i, u32) -> R {
      const std::string ea = l.indexed ? (l.update ? EaXU(i) : EaX(i)) : (l.update ? EaDU(i) : EaD(i));
      return l.store ? StoreFloat(l.dbl, i.FS, i.RA, ea, l.update) :
                       LoadFloat(l.dbl, i.FD, i.RA, ea, l.update);
    };
  }
  // ---- Sprünge (pc/npc setzt Emit.cpp vorher) ----
  m["bx"] = [](UGeckoInstruction i, u32 a) -> R {
    const u32 target = u32(SignExt26(i.LI << 2)) + (i.AA ? 0 : a);
    std::string s = i.LK ? fmt::format("  ppc.spr[SPR_LR] = {};\n", Hex(a + 4)) : "";
    return s + fmt::format("  ppc.npc = {};\n", Hex(target));
  };
  m["bcx"] = [](UGeckoInstruction i, u32 a) -> R {
    const u32 bo = i.BO;
    const u32 target = u32(SignExt16(s16(i.BD << 2))) + (i.AA ? 0 : a);
    std::string s;
    if ((bo & BO_DONT_DECREMENT_FLAG) == 0)
      s += "  ppc.spr[SPR_CTR]--;\n";
    s += fmt::format("  if (({}) && ({}))\n  {{\n", CounterTest(bo), CondTest(bo, i.BI));
    if (i.LK)
      s += fmt::format("    ppc.spr[SPR_LR] = {};\n", Hex(a + 4));
    return s + fmt::format("    ppc.npc = {};\n  }}\n", Hex(target));
  };
  m["bclrx"] = [](UGeckoInstruction i, u32 a) -> R {
    const u32 bo = i.BO_2;
    std::string s;
    if ((bo & BO_DONT_DECREMENT_FLAG) == 0)
      s += "  ppc.spr[SPR_CTR]--;\n";
    s += fmt::format("  if (({}) && ({}))\n  {{\n", CounterTest(bo), CondTest(bo, i.BI_2));
    s += "    ppc.npc = ppc.spr[SPR_LR] & ~3u;\n";
    if (i.LK_3)
      s += fmt::format("    ppc.spr[SPR_LR] = {};\n", Hex(a + 4));
    return s + "  }\n";
  };
  m["bcctrx"] = [](UGeckoInstruction i, u32 a) -> R {
    const u32 bo = i.BO_2;
    if ((bo & BO_DONT_DECREMENT_FLAG) == 0)
      return std::nullopt;  // ungültige Form
    std::string s = fmt::format("  if ({})\n  {{\n", CondTest(bo, i.BI_2));
    s += "    ppc.npc = ppc.spr[SPR_CTR] & ~3u;\n";
    if (i.LK_3)
      s += fmt::format("    ppc.spr[SPR_LR] = {};\n", Hex(a + 4));
    return s + "  }\n";
  };
  // ---- Systemregister (nur LR/CTR) ----
  m["mfspr"] = [](UGeckoInstruction i, u32) -> R {
    const u32 spr = (i.SPRU << 5) | (i.SPRL & 0x1F);
    if (spr != SPR_LR && spr != SPR_CTR)
      return std::nullopt;
    return fmt::format("  {} = ppc.spr[{}];\n", Gpr(i.RD), spr);
  };
  m["mtspr"] = [](UGeckoInstruction i, u32) -> R {
    const u32 spr = (i.SPRU << 5) | (i.SPRL & 0x1F);
    if (spr != SPR_LR && spr != SPR_CTR)
      return std::nullopt;
    return fmt::format("  ppc.spr[{}] = {};\n", spr, Gpr(i.RS));
  };
  m["mfcr"] = [](UGeckoInstruction i, u32) -> R {
    return fmt::format("  {} = ppc.cr.Get();\n", Gpr(i.RD));
  };
  m["mtcrf"] = [](UGeckoInstruction i, u32) -> R {
    const u32 crm = i.CRM;
    if (crm == 0xFF)
      return fmt::format("  ppc.cr.Set({});\n", Gpr(i.RS));
    u32 mask = 0;
    for (u32 k = 0; k < 8; k++)
      if (crm & (1U << k))
        mask |= 0xFU << (k * 4);
    return fmt::format("  ppc.cr.Set((ppc.cr.Get() & {}) | ({} & {}));\n", Hex(~mask), Gpr(i.RS),
                       Hex(mask));
  };
  m["fmrx"] = [](UGeckoInstruction i, u32) -> R {
    if (i.Rc)
      return std::nullopt;
    return fmt::format("  ppc.ps[{}].SetPS0(ppc.ps[{}].PS0AsU64());\n", u32(i.FD), u32(i.FB));
  };
  return m;
}
}  // namespace

std::optional<std::string> EmitNative(UGeckoInstruction inst, u32 address)
{
  static const auto table = BuildTable();
  const GekkoOPInfo* info = PPCTables::GetOpInfo(inst, address);
  auto it = table.find(info->opname);
  if (it == table.end())
    return std::nullopt;
  return it->second(inst, address);
}
}  // namespace WiiRecomp::Gen
