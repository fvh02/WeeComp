// Erzeugt von werkzeuge/mathe-gen.py: Schnellwege für SDK-Matrixfunktionen (PSMTX*).
// Gleiche Rechnung wie der übersetzte Code (Dolphins Interpreter-Rümpfe), aber Speicherseiten,
// FPU- und GQR-Zustand werden einmal vorab geprüft statt nach jedem Befehl. Liefert false, wenn
// der Schnellweg nicht passt; dann läuft der übersetzte Code.
#pragma once

#include <cstdlib>

namespace WiiRecomp::Gen::Mathe
{
inline bool An()
{
  static const bool an = [] { const char* e = std::getenv("WIIRECOMP_NATIV"); return e && e[0] == '1'; }();
  return an;
}

// Host-Zeiger für [ea, ea+n), wenn ganz in einer gecachten Seite
inline u8* Bereich(const PowerPC::PowerPCState& ppc, const Ctx& c, u32 ea, u32 n)
{
  const u32 off = ea & (PowerPC::BAT_PAGE_SIZE - 1);
  u8* page = HostPage(ppc, c, ea);
  return (page && off <= PowerPC::BAT_PAGE_SIZE - n) ? page + off : nullptr;
}

// PSMTXCopy
inline bool PSMTXCopy(PowerPC::PowerPCState& ppc, const Ctx& c)
{
  if (!ppc.msr.FP || HID2(ppc).LSQE == 0 || (ppc.spr[SPR_GQR0] & 0x70007u) != 0) [[unlikely]]
    return false;
  u32 g1 = ppc.gpr[1];
  u32 g3 = ppc.gpr[3];
  u32 g4 = ppc.gpr[4];
  u8* p[12];
  {
    u32 g1 = ppc.gpr[1];
    u32 g3 = ppc.gpr[3];
    u32 g4 = ppc.gpr[4];
    if (!(p[0] = Bereich(ppc, c, g3 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[1] = Bereich(ppc, c, g4 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[2] = Bereich(ppc, c, g3 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[3] = Bereich(ppc, c, g4 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[4] = Bereich(ppc, c, g3 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[5] = Bereich(ppc, c, g4 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[6] = Bereich(ppc, c, g3 + 0x18u, 8))) [[unlikely]] return false;
    if (!(p[7] = Bereich(ppc, c, g4 + 0x18u, 8))) [[unlikely]] return false;
    if (!(p[8] = Bereich(ppc, c, g3 + 0x20u, 8))) [[unlikely]] return false;
    if (!(p[9] = Bereich(ppc, c, g4 + 0x20u, 8))) [[unlikely]] return false;
    if (!(p[10] = Bereich(ppc, c, g3 + 0x28u, 8))) [[unlikely]] return false;
    if (!(p[11] = Bereich(ppc, c, g4 + 0x28u, 8))) [[unlikely]] return false;
  }
  { const u64 v = LoadFrom<u64>(p[0], 0); ppc.ps[0].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[1], 0, (u64{ConvertToSingleFTZ(ppc.ps[0].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[0].PS1AsU64())});
  { const u64 v = LoadFrom<u64>(p[2], 0); ppc.ps[1].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[3], 0, (u64{ConvertToSingleFTZ(ppc.ps[1].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[1].PS1AsU64())});
  { const u64 v = LoadFrom<u64>(p[4], 0); ppc.ps[2].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[5], 0, (u64{ConvertToSingleFTZ(ppc.ps[2].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[2].PS1AsU64())});
  { const u64 v = LoadFrom<u64>(p[6], 0); ppc.ps[3].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[7], 0, (u64{ConvertToSingleFTZ(ppc.ps[3].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[3].PS1AsU64())});
  { const u64 v = LoadFrom<u64>(p[8], 0); ppc.ps[4].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[9], 0, (u64{ConvertToSingleFTZ(ppc.ps[4].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[4].PS1AsU64())});
  { const u64 v = LoadFrom<u64>(p[10], 0); ppc.ps[5].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[11], 0, (u64{ConvertToSingleFTZ(ppc.ps[5].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[5].PS1AsU64())});
  ppc.gpr[1] = g1;
  ppc.gpr[3] = g3;
  ppc.gpr[4] = g4;
  ppc.npc = ppc.spr[SPR_LR] & ~3u;
  return ExitEnd(ppc, 13, 12, 12);
}

// PSMTXConcat
inline bool PSMTXConcat(PowerPC::PowerPCState& ppc, const Ctx& c, u32 w4, u32 w7)
{
  if (!ppc.msr.FP || HID2(ppc).LSQE == 0 || (ppc.spr[SPR_GQR0] & 0x70007u) != 0) [[unlikely]]
    return false;
  u32 g0 = ppc.gpr[0];
  u32 g1 = ppc.gpr[1];
  u32 g3 = ppc.gpr[3];
  u32 g4 = ppc.gpr[4];
  u32 g5 = ppc.gpr[5];
  u32 g6 = ppc.gpr[6];
  u8* p[26];
  {
    u32 g0 = ppc.gpr[0];
    u32 g1 = ppc.gpr[1];
    u32 g3 = ppc.gpr[3];
    u32 g4 = ppc.gpr[4];
    u32 g5 = ppc.gpr[5];
    u32 g6 = ppc.gpr[6];
    if (!(p[0] = Bereich(ppc, c, g1 + 0xffffffc0u, 4))) [[unlikely]] return false;
    g1 = g1 + 0xffffffc0u;
    if (!(p[1] = Bereich(ppc, c, g3 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[2] = Bereich(ppc, c, g1 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[3] = Bereich(ppc, c, g4 + 0x0u, 8))) [[unlikely]] return false;
    g6 = 0u + ((w4 & 0xffffu) << 16);
    if (!(p[4] = Bereich(ppc, c, g4 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[5] = Bereich(ppc, c, g1 + 0x10u, 8))) [[unlikely]] return false;
    g6 = g6 + u32(s32(s16(w7 & 0xffffu)));
    if (!(p[6] = Bereich(ppc, c, g1 + 0x28u, 8))) [[unlikely]] return false;
    if (!(p[7] = Bereich(ppc, c, g4 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[8] = Bereich(ppc, c, g3 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[9] = Bereich(ppc, c, g6 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[10] = Bereich(ppc, c, g4 + 0x18u, 8))) [[unlikely]] return false;
    if (!(p[11] = Bereich(ppc, c, g3 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[12] = Bereich(ppc, c, g3 + 0x18u, 8))) [[unlikely]] return false;
    if (!(p[13] = Bereich(ppc, c, g4 + 0x20u, 8))) [[unlikely]] return false;
    if (!(p[14] = Bereich(ppc, c, g4 + 0x28u, 8))) [[unlikely]] return false;
    if (!(p[15] = Bereich(ppc, c, g3 + 0x20u, 8))) [[unlikely]] return false;
    if (!(p[16] = Bereich(ppc, c, g3 + 0x28u, 8))) [[unlikely]] return false;
    if (!(p[17] = Bereich(ppc, c, g5 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[18] = Bereich(ppc, c, g5 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[19] = Bereich(ppc, c, g5 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[20] = Bereich(ppc, c, g1 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[21] = Bereich(ppc, c, g5 + 0x18u, 8))) [[unlikely]] return false;
    if (!(p[22] = Bereich(ppc, c, g5 + 0x20u, 8))) [[unlikely]] return false;
    if (!(p[23] = Bereich(ppc, c, g1 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[24] = Bereich(ppc, c, g5 + 0x28u, 8))) [[unlikely]] return false;
    if (!(p[25] = Bereich(ppc, c, g1 + 0x28u, 8))) [[unlikely]] return false;
    g1 = g1 + 0x40u;
  }
  StoreTo<u32>(p[0], 0, g1); g1 = g1 + 0xffffffc0u;
  { const u64 v = LoadFrom<u64>(p[2], 0); ppc.ps[0].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[3], 0, ppc.ps[14].PS0AsU64());
  { const u64 v = LoadFrom<u64>(p[4], 0); ppc.ps[6].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  g6 = 0u + ((w4 & 0xffffu) << 16);
  { const u64 v = LoadFrom<u64>(p[6], 0); ppc.ps[7].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  StoreTo<u64>(p[7], 0, ppc.ps[15].PS0AsU64());
  g6 = g6 + u32(s32(s16(w7 & 0xffffu)));
  StoreTo<u64>(p[9], 0, ppc.ps[31].PS0AsU64());
  { const u64 v = LoadFrom<u64>(p[10], 0); ppc.ps[8].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_muls0(ic, UGeckoInstruction{0x11860018u}); }
  { const u64 v = LoadFrom<u64>(p[11], 0); ppc.ps[2].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_muls0(ic, UGeckoInstruction{0x11a70018u}); }
  { const u64 v = LoadFrom<u64>(p[12], 0); ppc.ps[31].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_muls0(ic, UGeckoInstruction{0x11c60098u}); }
  { const u64 v = LoadFrom<u64>(p[13], 0); ppc.ps[9].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_muls0(ic, UGeckoInstruction{0x11e70098u}); }
  { const u64 v = LoadFrom<u64>(p[14], 0); ppc.ps[1].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x1188601eu}); }
  { const u64 v = LoadFrom<u64>(p[15], 0); ppc.ps[3].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x11c8709eu}); }
  { const u64 v = LoadFrom<u64>(p[16], 0); ppc.ps[10].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x11a9681eu}); }
  { const u64 v = LoadFrom<u64>(p[17], 0); ppc.ps[11].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x11e9789eu}); }
  { const u64 v = LoadFrom<u64>(p[18], 0); ppc.ps[4].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { const u64 v = LoadFrom<u64>(p[19], 0); ppc.ps[5].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds0(ic, UGeckoInstruction{0x118a605cu}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds0(ic, UGeckoInstruction{0x11ab685cu}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds0(ic, UGeckoInstruction{0x11ca70dcu}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds0(ic, UGeckoInstruction{0x11eb78dcu}); }
  StoreTo<u64>(p[20], 0, (u64{ConvertToSingleFTZ(ppc.ps[12].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[12].PS1AsU64())});
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_muls0(ic, UGeckoInstruction{0x10460118u}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x11bf685eu}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_muls0(ic, UGeckoInstruction{0x10070118u}); }
  StoreTo<u64>(p[21], 0, (u64{ConvertToSingleFTZ(ppc.ps[14].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[14].PS1AsU64())});
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x11ff78deu}); }
  StoreTo<u64>(p[22], 0, (u64{ConvertToSingleFTZ(ppc.ps[13].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[13].PS1AsU64())});
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x1048111eu}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x1009011eu}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds0(ic, UGeckoInstruction{0x104a115cu}); }
  ppc.ps[14].SetPS0(LoadFrom<u64>(p[23], 0));
  StoreTo<u64>(p[24], 0, (u64{ConvertToSingleFTZ(ppc.ps[15].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[15].PS1AsU64())});
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds0(ic, UGeckoInstruction{0x100b015cu}); }
  StoreTo<u64>(p[25], 0, (u64{ConvertToSingleFTZ(ppc.ps[2].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[2].PS1AsU64())});
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madds1(ic, UGeckoInstruction{0x101f015eu}); }
  ppc.ps[15].SetPS0(LoadFrom<u64>(p[26], 0));
  StoreTo<u64>(p[27], 0, (u64{ConvertToSingleFTZ(ppc.ps[0].PS0AsU64())} << 32) | u64{ConvertToSingleFTZ(ppc.ps[0].PS1AsU64())});
  ppc.ps[31].SetPS0(LoadFrom<u64>(p[28], 0));
  g1 = g1 + 0x40u;
  ppc.gpr[1] = g1;
  ppc.gpr[0] = g0;
  ppc.gpr[3] = g3;
  ppc.gpr[4] = g4;
  ppc.gpr[5] = g5;
  ppc.gpr[6] = g6;
  ppc.npc = ppc.spr[SPR_LR] & ~3u;
  return ExitEnd(ppc, 51, 26, 46);
}

// PSMTXMultVec
inline bool PSMTXMultVec(PowerPC::PowerPCState& ppc, const Ctx& c)
{
  if (!ppc.msr.FP || HID2(ppc).LSQE == 0 || (ppc.spr[SPR_GQR0] & 0x70007u) != 0) [[unlikely]]
    return false;
  u32 g1 = ppc.gpr[1];
  u32 g3 = ppc.gpr[3];
  u32 g4 = ppc.gpr[4];
  u32 g5 = ppc.gpr[5];
  u8* p[11];
  {
    u32 g1 = ppc.gpr[1];
    u32 g3 = ppc.gpr[3];
    u32 g4 = ppc.gpr[4];
    u32 g5 = ppc.gpr[5];
    if (!(p[0] = Bereich(ppc, c, g4 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[1] = Bereich(ppc, c, g3 + 0x0u, 8))) [[unlikely]] return false;
    if (!(p[2] = Bereich(ppc, c, g4 + 0x8u, 4))) [[unlikely]] return false;
    if (!(p[3] = Bereich(ppc, c, g3 + 0x8u, 8))) [[unlikely]] return false;
    if (!(p[4] = Bereich(ppc, c, g3 + 0x10u, 8))) [[unlikely]] return false;
    if (!(p[5] = Bereich(ppc, c, g3 + 0x18u, 8))) [[unlikely]] return false;
    if (!(p[6] = Bereich(ppc, c, g5 + 0x0u, 4))) [[unlikely]] return false;
    if (!(p[7] = Bereich(ppc, c, g3 + 0x20u, 8))) [[unlikely]] return false;
    if (!(p[8] = Bereich(ppc, c, g3 + 0x28u, 8))) [[unlikely]] return false;
    if (!(p[9] = Bereich(ppc, c, g5 + 0x4u, 4))) [[unlikely]] return false;
    if (!(p[10] = Bereich(ppc, c, g5 + 0x8u, 4))) [[unlikely]] return false;
  }
  { const u64 v = LoadFrom<u64>(p[0], 0); ppc.ps[0].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { const u64 v = LoadFrom<u64>(p[1], 0); ppc.ps[2].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { const u32 v = LoadFrom<u32>(p[2], 0); ppc.ps[1].SetBoth(std::bit_cast<double>(ConvertToDouble(v)), 1.0); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_mul(ic, UGeckoInstruction{0x10820032u}); }
  { const u64 v = LoadFrom<u64>(p[3], 0); ppc.ps[3].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madd(ic, UGeckoInstruction{0x10a3207au}); }
  { const u64 v = LoadFrom<u64>(p[4], 0); ppc.ps[8].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_sum0(ic, UGeckoInstruction{0x10c52994u}); }
  { const u64 v = LoadFrom<u64>(p[5], 0); ppc.ps[9].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_mul(ic, UGeckoInstruction{0x11480032u}); }
  StoreTo<u32>(p[6], 0, ConvertToSingleFTZ(ppc.ps[6].PS0AsU64()));
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madd(ic, UGeckoInstruction{0x1169507au}); }
  { const u64 v = LoadFrom<u64>(p[7], 0); ppc.ps[2].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_sum0(ic, UGeckoInstruction{0x118b5b14u}); }
  { const u64 v = LoadFrom<u64>(p[8], 0); ppc.ps[3].SetBoth(std::bit_cast<double>(ConvertToDouble(u32(v >> 32))), std::bit_cast<double>(ConvertToDouble(u32(v)))); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_mul(ic, UGeckoInstruction{0x10820032u}); }
  StoreTo<u32>(p[9], 0, ConvertToSingleFTZ(ppc.ps[12].PS0AsU64()));
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_madd(ic, UGeckoInstruction{0x10a3207au}); }
  { FastMMU m{ppc, c}; Inline::IC ic{ppc, m}; Inline::ps_sum0(ic, UGeckoInstruction{0x10c52994u}); }
  StoreTo<u32>(p[10], 0, ConvertToSingleFTZ(ppc.ps[6].PS0AsU64()));
  ppc.gpr[1] = g1;
  ppc.gpr[3] = g3;
  ppc.gpr[4] = g4;
  ppc.gpr[5] = g5;
  ppc.npc = ppc.spr[SPR_LR] & ~3u;
  return ExitEnd(ppc, 21, 11, 20);
}

}  // namespace WiiRecomp::Gen::Mathe
