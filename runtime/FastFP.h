// WiiRecomp: schnelle Paired-Single-Befehle auf Registerkopien (vom Generator direkt eingesetzt).
// Rechnen wie Dolphins JITs. Liefern false, wenn der genaue Interpreter-Rumpf nötig ist (Slow_*):
// FPSCR mit aktivierten Ausnahmen, NI oder anderer Rundung, gepflegte Statusbits oder NaN im Ergebnis.
#pragma once

#include <cmath>

#include "Core/PowerPC/Interpreter/Interpreter_FPUtils.h"
#include "Core/PowerPC/PowerPC.h"

namespace WiiRecomp::Gen
{
void Slow_ps_add(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_ps_sub(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_ps_mul(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_ps_madd(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_ps_msub(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_ps_nmadd(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_ps_nmsub(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_psq_l(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_psq_lu(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_psq_st(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);
void Slow_psq_stu(PowerPC::PowerPCState& ppc, const Ctx& c, UGeckoInstruction inst);

namespace Fast
{
// Schneller Weg erlaubt: keine Ausnahmen aktiviert, Runden zum nächsten (NI darf an sein: ForceSingle
// bildet das Nullsetzen sehr kleiner Werte nach), Statusbits nicht gepflegt. Sonst nullptr.
using Frei_t = const UReg_FPSCR*;
[[gnu::always_inline]] inline Frei_t Frei(const PowerPC::PowerPCState& ppc)
{
  return (ppc.fpscr.Hex & 0xFBu) == 0 && !g_fp_status ? &ppc.fpscr : nullptr;
}

[[gnu::always_inline]] inline bool Setzen(Frei_t fpscr, PowerPC::PairedSingle& d, double r0, double r1)
{
  if (std::isnan(r0) || std::isnan(r1)) [[unlikely]]
    return false;
  d.SetBoth(ForceSingle(*fpscr, r0), ForceSingle(*fpscr, r1));
  return true;
}

// op 0: ps_add, 1: ps_sub
template <int op>
[[gnu::always_inline]] inline bool AddSub(Frei_t frei, PowerPC::PairedSingle& d, const PowerPC::PairedSingle& a,
                                          const PowerPC::PairedSingle& b)
{
  if (!frei) [[unlikely]]
    return false;
  const double a0 = a.PS0AsDouble(), a1 = a.PS1AsDouble(), b0 = b.PS0AsDouble(), b1 = b.PS1AsDouble();
  return op == 0 ? Setzen(frei, d, a0 + b0, a1 + b1) : Setzen(frei, d, a0 - b0, a1 - b1);
}

[[gnu::always_inline]] inline bool Mul(Frei_t frei, PowerPC::PairedSingle& d, const PowerPC::PairedSingle& a,
                                       const PowerPC::PairedSingle& c)
{
  if (!frei) [[unlikely]]
    return false;
  const double c0 = Force25Bit(c.PS0AsDouble()), c1 = Force25Bit(c.PS1AsDouble());
  return Setzen(frei, d, a.PS0AsDouble() * c0, a.PS1AsDouble() * c1);
}

// op 3: ps_madd, 4: ps_msub, 5: ps_nmadd, 6: ps_nmsub
template <int op>
[[gnu::always_inline]] inline bool Madd(Frei_t frei, PowerPC::PairedSingle& d, const PowerPC::PairedSingle& a,
                                        const PowerPC::PairedSingle& b, const PowerPC::PairedSingle& c)
{
  if (!frei) [[unlikely]]
    return false;
  constexpr bool sub = op == 4 || op == 6, neg = op == 5 || op == 6;
  const double c0 = Force25Bit(c.PS0AsDouble()), c1 = Force25Bit(c.PS1AsDouble());
  const double b0 = sub ? -b.PS0AsDouble() : b.PS0AsDouble(), b1 = sub ? -b.PS1AsDouble() : b.PS1AsDouble();
  double r0 = std::fma(a.PS0AsDouble(), c0, b0), r1 = std::fma(a.PS1AsDouble(), c1, b1);
  if (neg)
    r0 = -r0, r1 = -r1;
  return Setzen(frei, d, r0, r1);
}
}  // namespace Fast
}  // namespace WiiRecomp::Gen
