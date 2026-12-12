// Erzeugt von werkzeuge/interp_inline.py aus Dolphins Interpreter. Nicht von Hand ändern.
#pragma once

#include "Common/Assert.h"
#include "Common/CommonTypes.h"
#include "Common/FloatUtils.h"
#include "Core/PowerPC/Gekko.h"
#include "Core/PowerPC/Interpreter/ExceptionUtils.h"
#include "Core/PowerPC/Interpreter/Interpreter_FPUtils.h"
#include "Core/PowerPC/MMU.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>
#include <type_traits>
#include <utility>
#include "Core/PowerPC/Interpreter/Interpreter.h"

namespace WiiRecomp::Inline
{
struct IC
{
  PowerPC::PowerPCState& m_ppc_state;
  FastMMU& m_mmu;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
// ---- aus Interpreter_FloatingPoint.cpp ----














namespace
{
// Apply current rounding mode
enum class RoundingMode
{
  Nearest = 0b00,
  TowardsZero = 0b01,
  TowardsPositiveInfinity = 0b10,
  TowardsNegativeInfinity = 0b11
};

void SetFI(PowerPC::PowerPCState& ppc_state, u32 FI)
{
  if (FI != 0)
  {
    SetFPException(ppc_state, FPSCR_XX);
  }
  { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FI = FI; }
}

// Round a number to an integer in the same direction as the CPU rounding mode,
// without setting any CPU flags or being careful about NaNs
double RoundToIntegerMode(double number)
{
  // This value is 2^52 -- The first number in which double precision floating point
  // numbers can only store subsequent integers, and no longer any decimals
  // This keeps the sign of the unrounded value because it needs to scale it
  // upwards when added
  const double int_precision = std::copysign(4503599627370496.0, number);

  // By adding this value to the original number,
  // it will be forced to decide a integer to round to
  // This rounding will be the same as the CPU rounding mode
  return (number + int_precision) - int_precision;
}

// Note that the convert to integer operation is defined
// in Appendix C.4.2 in PowerPC Microprocessor Family:
// The Programming Environments Manual for 32 and 64-bit Microprocessors
void ConvertToInteger(PowerPC::PowerPCState& ppc_state, UGeckoInstruction inst,
                      RoundingMode rounding_mode)
{
  const double b = ppc_state.ps[inst.FB].PS0AsDouble();
  double rounded;
  u32 value;
  bool exception_occurred = false;

  // To reduce complexity, this takes in a rounding mode in a switch case,
  // rather than always judging based on the emulated CPU rounding mode
  switch (rounding_mode)
  {
  case RoundingMode::Nearest:
    // On generic platforms, the rounding should be assumed to be ties to even
    // For targeted platforms this would work for any rounding mode,
    // but it's mainly just kept in to replace roundeven,
    // due to its lack in the C++17 (and possible lack for future versions)
    rounded = RoundToIntegerMode(b);
    break;
  case RoundingMode::TowardsZero:
    rounded = std::trunc(b);
    break;
  case RoundingMode::TowardsPositiveInfinity:
    rounded = std::ceil(b);
    break;
  case RoundingMode::TowardsNegativeInfinity:
    rounded = std::floor(b);
    break;
  default:
    std::unreachable();
  }

  if (std::isnan(b))
  {
    if (Common::IsSNAN(b))
      SetFPException(ppc_state, FPSCR_VXSNAN);

    value = 0x80000000;
    SetFPException(ppc_state, FPSCR_VXCVI);
    exception_occurred = true;
  }
  else if (rounded >= static_cast<double>(0x80000000))
  {
    // Positive large operand or +inf
    value = 0x7fffffff;
    SetFPException(ppc_state, FPSCR_VXCVI);
    exception_occurred = true;
  }
  else if (rounded < -static_cast<double>(0x80000000))
  {
    // Negative large operand or -inf
    value = 0x80000000;
    SetFPException(ppc_state, FPSCR_VXCVI);
    exception_occurred = true;
  }
  else
  {
    s32 signed_value = static_cast<s32>(rounded);
    value = static_cast<u32>(signed_value);
    const double di = static_cast<double>(signed_value);
    if (di == b)
    {
      { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }
    }
    else
    {
      // Also sets FPSCR[XX]
      SetFI(ppc_state, 1);
      { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FR = fabs(di) > fabs(b); }
    }
  }

  if (exception_occurred)
  {
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }
  }

  if (!exception_occurred || ppc_state.fpscr.VE == 0)
  {
    // Based on HW tests
    // FPRF is not affected
    u64 result = 0xfff8000000000000ull | value;
    if (value == 0 && std::signbit(b))
      result |= 0x100000000ull;

    ppc_state.ps[inst.FD].SetPS0(result);
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}
}  // Anonymous namespace

inline void Helper_FloatCompareOrdered(PowerPC::PowerPCState& ppc_state,
                                             UGeckoInstruction inst, double fa, double fb)
{
  FPCC compare_result;

  if (std::isnan(fa) || std::isnan(fb))
  {
    compare_result = FPCC::FU;
    if (Common::IsSNAN(fa) || Common::IsSNAN(fb))
    {
      SetFPException(ppc_state, FPSCR_VXSNAN);
      if (ppc_state.fpscr.VE == 0)
      {
        SetFPException(ppc_state, FPSCR_VXVC);
      }
    }
    else  // QNaN
    {
      SetFPException(ppc_state, FPSCR_VXVC);
    }
  }
  else if (fa < fb)
  {
    compare_result = FPCC::FL;
  }
  else if (fa > fb)
  {
    compare_result = FPCC::FG;
  }
  else  // Equals
  {
    compare_result = FPCC::FE;
  }

  const u32 compare_value = static_cast<u32>(compare_result);

  // Clear and set the FPCC bits accordingly.
  ppc_state.fpscr.FPRF = (ppc_state.fpscr.FPRF & ~FPCC_MASK) | compare_value;

  ppc_state.cr.SetField(inst.CRFD, compare_value);
}

inline void Helper_FloatCompareUnordered(PowerPC::PowerPCState& ppc_state,
                                               UGeckoInstruction inst, double fa, double fb)
{
  FPCC compare_result;

  if (std::isnan(fa) || std::isnan(fb))
  {
    compare_result = FPCC::FU;

    if (Common::IsSNAN(fa) || Common::IsSNAN(fb))
    {
      SetFPException(ppc_state, FPSCR_VXSNAN);
    }
  }
  else if (fa < fb)
  {
    compare_result = FPCC::FL;
  }
  else if (fa > fb)
  {
    compare_result = FPCC::FG;
  }
  else  // Equals
  {
    compare_result = FPCC::FE;
  }

  const u32 compare_value = static_cast<u32>(compare_result);

  // Clear and set the FPCC bits accordingly.
  ppc_state.fpscr.FPRF = (ppc_state.fpscr.FPRF & ~FPCC_MASK) | compare_value;

  ppc_state.cr.SetField(inst.CRFD, compare_value);
}

[[gnu::always_inline]] inline void fcmpo(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  Helper_FloatCompareOrdered(ppc_state, inst, a.PS0AsDouble(), b.PS0AsDouble());
}

[[gnu::always_inline]] inline void fcmpu(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  Helper_FloatCompareUnordered(ppc_state, inst, a.PS0AsDouble(), b.PS0AsDouble());
}

[[gnu::always_inline]] inline void fctiwx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ConvertToInteger(ppc_state, inst, static_cast<RoundingMode>(ppc_state.fpscr.RN.Value()));
}

[[gnu::always_inline]] inline void fctiwzx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ConvertToInteger(ppc_state, inst, RoundingMode::TowardsZero);
}

[[gnu::always_inline]] inline void fmrx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ppc_state.ps[inst.FD].SetPS0(ppc_state.ps[inst.FB].PS0AsU64());

  // This is a binary instruction. Does not alter FPSCR
  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fabsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ppc_state.ps[inst.FD].SetPS0(fabs(ppc_state.ps[inst.FB].PS0AsDouble()));

  // This is a binary instruction. Does not alter FPSCR
  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fnabsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ppc_state.ps[inst.FD].SetPS0(ppc_state.ps[inst.FB].PS0AsU64() | (UINT64_C(1) << 63));

  // This is a binary instruction. Does not alter FPSCR
  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fnegx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ppc_state.ps[inst.FD].SetPS0(ppc_state.ps[inst.FB].PS0AsU64() ^ (UINT64_C(1) << 63));

  // This is a binary instruction. Does not alter FPSCR
  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fselx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  ppc_state.ps[inst.FD].SetPS0((a.PS0AsDouble() >= -0.0) ? c.PS0AsDouble() : b.PS0AsDouble());

  // This is a binary instruction. Does not alter FPSCR
  if (inst.Rc)
    ppc_state.UpdateCR1();
}

// !!! warning !!!
// PS1 must be set to the value of PS0 or DragonballZ will be f**ked up
// PS1 is said to be undefined
[[gnu::always_inline]] inline void frspx(IC& interpreter, UGeckoInstruction inst)  // round to single
{
  auto& ppc_state = interpreter.m_ppc_state;
  const double b = ppc_state.ps[inst.FB].PS0AsDouble();
  const float rounded = ForceSingle(ppc_state.fpscr, b);

  if (std::isnan(b))
  {
    const bool is_snan = Common::IsSNAN(b);

    if (is_snan)
      SetFPException(ppc_state, FPSCR_VXSNAN);

    if (!is_snan || ppc_state.fpscr.VE == 0)
    {
      ppc_state.ps[inst.FD].Fill(rounded);
      { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(rounded); }
    }

    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }
  }
  else
  {
    SetFI(ppc_state, b != rounded);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FR = fabs(rounded) > fabs(b); }
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(rounded); }
    ppc_state.ps[inst.FD].Fill(rounded);
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fmulx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product = NI_mul(ppc_state, a.PS0AsDouble(), c.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const double result = ForceDouble(ppc_state.fpscr, product.value);

    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FI = 0; }  // are these flags important?
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FR = 0; }
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}
[[gnu::always_inline]] inline void fmulsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& c = ppc_state.ps[inst.FC];

  const double c_value = Force25Bit(c.PS0AsDouble());
  const FPResult product = NI_mul(ppc_state, a.PS0AsDouble(), c_value);

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const float result = ForceSingle(ppc_state.fpscr, product.value);

    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FI = 0; }
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FR = 0; }
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fmaddx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_madd<false>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const double result = ForceDouble(ppc_state.fpscr, product.value);
    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fmaddsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_madd<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const float result = ForceSingle(ppc_state.fpscr, product.value);

    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FI = product.value != result; }
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.FR = 0; }
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void faddx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const FPResult sum = NI_add(ppc_state, a.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || sum.HasNoInvalidExceptions())
  {
    const double result = ForceDouble(ppc_state.fpscr, sum.value);
    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}
[[gnu::always_inline]] inline void faddsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const FPResult sum = NI_add(ppc_state, a.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || sum.HasNoInvalidExceptions())
  {
    const float result = ForceSingle(ppc_state.fpscr, sum.value);
    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fdivx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const FPResult quotient = NI_div(ppc_state, a.PS0AsDouble(), b.PS0AsDouble());
  const bool not_divide_by_zero = ppc_state.fpscr.ZE == 0 || quotient.exception != FPSCR_ZX;
  const bool not_invalid = ppc_state.fpscr.VE == 0 || quotient.HasNoInvalidExceptions();

  if (not_divide_by_zero && not_invalid)
  {
    const double result = ForceDouble(ppc_state.fpscr, quotient.value);
    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  // FR,FI,OX,UX???
  if (inst.Rc)
    ppc_state.UpdateCR1();
}
[[gnu::always_inline]] inline void fdivsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const FPResult quotient = NI_div(ppc_state, a.PS0AsDouble(), b.PS0AsDouble());
  const bool not_divide_by_zero = ppc_state.fpscr.ZE == 0 || quotient.exception != FPSCR_ZX;
  const bool not_invalid = ppc_state.fpscr.VE == 0 || quotient.HasNoInvalidExceptions();

  if (not_divide_by_zero && not_invalid)
  {
    const float result = ForceSingle(ppc_state.fpscr, quotient.value);
    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

// Single precision only.
[[gnu::always_inline]] inline void fresx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const double b = ppc_state.ps[inst.FB].PS0AsDouble();

  const auto compute_result = [&ppc_state, inst](double value) {
    const double result = Common::ApproximateReciprocal(value);
    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(float(result)); }
  };

  if (b == 0.0)
  {
    SetFPException(ppc_state, FPSCR_ZX);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    if (ppc_state.fpscr.ZE == 0)
      compute_result(b);
  }
  else if (Common::IsSNAN(b))
  {
    SetFPException(ppc_state, FPSCR_VXSNAN);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    if (ppc_state.fpscr.VE == 0)
      compute_result(b);
  }
  else
  {
    if (std::isnan(b) || std::isinf(b))
      { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    compute_result(b);
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void frsqrtex(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const double b = ppc_state.ps[inst.FB].PS0AsDouble();

  const auto compute_result = [&ppc_state, inst](double value) {
    const double result = Common::ApproximateReciprocalSquareRoot(value);
    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  };

  if (b < 0.0)
  {
    SetFPException(ppc_state, FPSCR_VXSQRT);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    if (ppc_state.fpscr.VE == 0)
      compute_result(b);
  }
  else if (b == 0.0)
  {
    SetFPException(ppc_state, FPSCR_ZX);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    if (ppc_state.fpscr.ZE == 0)
      compute_result(b);
  }
  else if (Common::IsSNAN(b))
  {
    SetFPException(ppc_state, FPSCR_VXSNAN);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    if (ppc_state.fpscr.VE == 0)
      compute_result(b);
  }
  else
  {
    if (std::isnan(b) || std::isinf(b))
      { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

    compute_result(b);
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fmsubx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_msub<false>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const double result = ForceDouble(ppc_state.fpscr, product.value);
    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fmsubsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_msub<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const float result = ForceSingle(ppc_state.fpscr, product.value);
    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fnmaddx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_madd<false>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const double tmp = ForceDouble(ppc_state.fpscr, product.value);
    const double result = std::isnan(tmp) ? tmp : -tmp;

    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fnmaddsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_madd<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const float tmp = ForceSingle(ppc_state.fpscr, product.value);
    const float result = std::isnan(tmp) ? tmp : -tmp;

    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fnmsubx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_msub<false>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const double tmp = ForceDouble(ppc_state.fpscr, product.value);
    const double result = std::isnan(tmp) ? tmp : -tmp;

    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fnmsubsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const FPResult product =
      NI_msub<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || product.HasNoInvalidExceptions())
  {
    const float tmp = ForceSingle(ppc_state.fpscr, product.value);
    const float result = std::isnan(tmp) ? tmp : -tmp;

    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fsubx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const FPResult difference = NI_sub(ppc_state, a.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || difference.HasNoInvalidExceptions())
  {
    const double result = ForceDouble(ppc_state.fpscr, difference.value);
    ppc_state.ps[inst.FD].SetPS0(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFDouble(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void fsubsx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const FPResult difference = NI_sub(ppc_state, a.PS0AsDouble(), b.PS0AsDouble());

  if (ppc_state.fpscr.VE == 0 || difference.HasNoInvalidExceptions())
  {
    const float result = ForceSingle(ppc_state.fpscr, difference.value);
    ppc_state.ps[inst.FD].Fill(result);
    { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(result); }
  }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

// ---- aus Interpreter_Paired.cpp ----











// These "binary instructions" do not alter FPSCR.
[[gnu::always_inline]] inline void ps_sel(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  ppc_state.ps[inst.FD].SetBoth(a.PS0AsDouble() >= -0.0 ? c.PS0AsDouble() : b.PS0AsDouble(),
                                a.PS1AsDouble() >= -0.0 ? c.PS1AsDouble() : b.PS1AsDouble());

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_neg(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(b.PS0AsU64() ^ (UINT64_C(1) << 63),
                                b.PS1AsU64() ^ (UINT64_C(1) << 63));

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_mr(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  ppc_state.ps[inst.FD] = ppc_state.ps[inst.FB];

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_nabs(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(b.PS0AsU64() | (UINT64_C(1) << 63),
                                b.PS1AsU64() | (UINT64_C(1) << 63));

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_abs(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(b.PS0AsU64() & ~(UINT64_C(1) << 63),
                                b.PS1AsU64() & ~(UINT64_C(1) << 63));

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

// These are just moves, double is OK.
[[gnu::always_inline]] inline void ps_merge00(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(a.PS0AsDouble(), b.PS0AsDouble());

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_merge01(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(a.PS0AsDouble(), b.PS1AsDouble());

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_merge10(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(a.PS1AsDouble(), b.PS0AsDouble());

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_merge11(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  ppc_state.ps[inst.FD].SetBoth(a.PS1AsDouble(), b.PS1AsDouble());

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

// From here on, the real deal.
[[gnu::always_inline]] inline void ps_div(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const float ps0 =
      ForceSingle(ppc_state.fpscr, NI_div(ppc_state, a.PS0AsDouble(), b.PS0AsDouble()).value);
  const float ps1 =
      ForceSingle(ppc_state.fpscr, NI_div(ppc_state, a.PS1AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_res(IC& interpreter, UGeckoInstruction inst)
{
  // this code is based on the real hardware tests
  auto& ppc_state = interpreter.m_ppc_state;
  const double a = ppc_state.ps[inst.FB].PS0AsDouble();
  const double b = ppc_state.ps[inst.FB].PS1AsDouble();

  if (a == 0.0 || b == 0.0)
  {
    SetFPException(ppc_state, FPSCR_ZX);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }
  }

  if (std::isnan(a) || std::isinf(a) || std::isnan(b) || std::isinf(b))
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

  if (Common::IsSNAN(a) || Common::IsSNAN(b))
    SetFPException(ppc_state, FPSCR_VXSNAN);

  const double ps0 = Common::ApproximateReciprocal(a);
  const double ps1 = Common::ApproximateReciprocal(b);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(float(ps0)); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_rsqrte(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const double ps0 = ppc_state.ps[inst.FB].PS0AsDouble();
  const double ps1 = ppc_state.ps[inst.FB].PS1AsDouble();

  if (ps0 == 0.0 || ps1 == 0.0)
  {
    SetFPException(ppc_state, FPSCR_ZX);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }
  }

  if (ps0 < 0.0 || ps1 < 0.0)
  {
    SetFPException(ppc_state, FPSCR_VXSQRT);
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }
  }

  if (std::isnan(ps0) || std::isinf(ps0) || std::isnan(ps1) || std::isinf(ps1))
    { if (::WiiRecomp::g_fp_status) ppc_state.fpscr.ClearFIFR(); }

  if (Common::IsSNAN(ps0) || Common::IsSNAN(ps1))
    SetFPException(ppc_state, FPSCR_VXSNAN);

  const float dst_ps0 = ForceSingle(ppc_state.fpscr, Common::ApproximateReciprocalSquareRoot(ps0));
  const float dst_ps1 = ForceSingle(ppc_state.fpscr, Common::ApproximateReciprocalSquareRoot(ps1));

  ppc_state.ps[inst.FD].SetBoth(dst_ps0, dst_ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(dst_ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_sub(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const float ps0 =
      ForceSingle(ppc_state.fpscr, NI_sub(ppc_state, a.PS0AsDouble(), b.PS0AsDouble()).value);
  const float ps1 =
      ForceSingle(ppc_state.fpscr, NI_sub(ppc_state, a.PS1AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_add(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  const float ps0 =
      ForceSingle(ppc_state.fpscr, NI_add(ppc_state, a.PS0AsDouble(), b.PS0AsDouble()).value);
  const float ps1 =
      ForceSingle(ppc_state.fpscr, NI_add(ppc_state, a.PS1AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_mul(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& c = ppc_state.ps[inst.FC];

  const double c0 = Force25Bit(c.PS0AsDouble());
  const double c1 = Force25Bit(c.PS1AsDouble());

  const float ps0 = ForceSingle(ppc_state.fpscr, NI_mul(ppc_state, a.PS0AsDouble(), c0).value);
  const float ps1 = ForceSingle(ppc_state.fpscr, NI_mul(ppc_state, a.PS1AsDouble(), c1).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_msub(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float ps0 = ForceSingle(
      ppc_state.fpscr,
      NI_msub<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble()).value);
  const float ps1 = ForceSingle(
      ppc_state.fpscr,
      NI_msub<true>(ppc_state, a.PS1AsDouble(), c.PS1AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_madd(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float ps0 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble()).value);
  const float ps1 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS1AsDouble(), c.PS1AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_nmsub(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float tmp0 = ForceSingle(
      ppc_state.fpscr,
      NI_msub<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble()).value);
  const float tmp1 = ForceSingle(
      ppc_state.fpscr,
      NI_msub<true>(ppc_state, a.PS1AsDouble(), c.PS1AsDouble(), b.PS1AsDouble()).value);

  const float ps0 = std::isnan(tmp0) ? tmp0 : -tmp0;
  const float ps1 = std::isnan(tmp1) ? tmp1 : -tmp1;

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_nmadd(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float tmp0 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble()).value);
  const float tmp1 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS1AsDouble(), c.PS1AsDouble(), b.PS1AsDouble()).value);

  const float ps0 = std::isnan(tmp0) ? tmp0 : -tmp0;
  const float ps1 = std::isnan(tmp1) ? tmp1 : -tmp1;

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_sum0(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float ps0 =
      ForceSingle(ppc_state.fpscr, NI_add(ppc_state, a.PS0AsDouble(), b.PS1AsDouble()).value);
  const float ps1 = ForceSingle(ppc_state.fpscr, c.PS1AsDouble());

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_sum1(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float ps0 = ForceSingle(ppc_state.fpscr, c.PS0AsDouble());
  const float ps1 =
      ForceSingle(ppc_state.fpscr, NI_add(ppc_state, a.PS0AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps1); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_muls0(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& c = ppc_state.ps[inst.FC];

  const double c0 = Force25Bit(c.PS0AsDouble());
  const float ps0 = ForceSingle(ppc_state.fpscr, NI_mul(ppc_state, a.PS0AsDouble(), c0).value);
  const float ps1 = ForceSingle(ppc_state.fpscr, NI_mul(ppc_state, a.PS1AsDouble(), c0).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_muls1(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& c = ppc_state.ps[inst.FC];

  const double c1 = Force25Bit(c.PS1AsDouble());
  const float ps0 = ForceSingle(ppc_state.fpscr, NI_mul(ppc_state, a.PS0AsDouble(), c1).value);
  const float ps1 = ForceSingle(ppc_state.fpscr, NI_mul(ppc_state, a.PS1AsDouble(), c1).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_madds0(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float ps0 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS0AsDouble(), c.PS0AsDouble(), b.PS0AsDouble()).value);
  const float ps1 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS1AsDouble(), c.PS0AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_madds1(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];
  const auto& c = ppc_state.ps[inst.FC];

  const float ps0 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS0AsDouble(), c.PS1AsDouble(), b.PS0AsDouble()).value);
  const float ps1 = ForceSingle(
      ppc_state.fpscr,
      NI_madd<true>(ppc_state, a.PS1AsDouble(), c.PS1AsDouble(), b.PS1AsDouble()).value);

  ppc_state.ps[inst.FD].SetBoth(ps0, ps1);
  { if (::WiiRecomp::g_fp_status) ppc_state.UpdateFPRFSingle(ps0); }

  if (inst.Rc)
    ppc_state.UpdateCR1();
}

[[gnu::always_inline]] inline void ps_cmpu0(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  Helper_FloatCompareUnordered(ppc_state, inst, a.PS0AsDouble(), b.PS0AsDouble());
}

[[gnu::always_inline]] inline void ps_cmpo0(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  Helper_FloatCompareOrdered(ppc_state, inst, a.PS0AsDouble(), b.PS0AsDouble());
}

[[gnu::always_inline]] inline void ps_cmpu1(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  Helper_FloatCompareUnordered(ppc_state, inst, a.PS1AsDouble(), b.PS1AsDouble());
}

[[gnu::always_inline]] inline void ps_cmpo1(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const auto& a = ppc_state.ps[inst.FA];
  const auto& b = ppc_state.ps[inst.FB];

  Helper_FloatCompareOrdered(ppc_state, inst, a.PS1AsDouble(), b.PS1AsDouble());
}

// ---- aus Interpreter_LoadStorePaired.cpp ----



















// dequantize table
const float m_dequantizeTable[] = {
    1.0 / (1ULL << 0),  1.0 / (1ULL << 1),  1.0 / (1ULL << 2),  1.0 / (1ULL << 3),
    1.0 / (1ULL << 4),  1.0 / (1ULL << 5),  1.0 / (1ULL << 6),  1.0 / (1ULL << 7),
    1.0 / (1ULL << 8),  1.0 / (1ULL << 9),  1.0 / (1ULL << 10), 1.0 / (1ULL << 11),
    1.0 / (1ULL << 12), 1.0 / (1ULL << 13), 1.0 / (1ULL << 14), 1.0 / (1ULL << 15),
    1.0 / (1ULL << 16), 1.0 / (1ULL << 17), 1.0 / (1ULL << 18), 1.0 / (1ULL << 19),
    1.0 / (1ULL << 20), 1.0 / (1ULL << 21), 1.0 / (1ULL << 22), 1.0 / (1ULL << 23),
    1.0 / (1ULL << 24), 1.0 / (1ULL << 25), 1.0 / (1ULL << 26), 1.0 / (1ULL << 27),
    1.0 / (1ULL << 28), 1.0 / (1ULL << 29), 1.0 / (1ULL << 30), 1.0 / (1ULL << 31),
    (1ULL << 32),       (1ULL << 31),       (1ULL << 30),       (1ULL << 29),
    (1ULL << 28),       (1ULL << 27),       (1ULL << 26),       (1ULL << 25),
    (1ULL << 24),       (1ULL << 23),       (1ULL << 22),       (1ULL << 21),
    (1ULL << 20),       (1ULL << 19),       (1ULL << 18),       (1ULL << 17),
    (1ULL << 16),       (1ULL << 15),       (1ULL << 14),       (1ULL << 13),
    (1ULL << 12),       (1ULL << 11),       (1ULL << 10),       (1ULL << 9),
    (1ULL << 8),        (1ULL << 7),        (1ULL << 6),        (1ULL << 5),
    (1ULL << 4),        (1ULL << 3),        (1ULL << 2),        (1ULL << 1),
};

// quantize table
const float m_quantizeTable[] = {
    (1ULL << 0),        (1ULL << 1),        (1ULL << 2),        (1ULL << 3),
    (1ULL << 4),        (1ULL << 5),        (1ULL << 6),        (1ULL << 7),
    (1ULL << 8),        (1ULL << 9),        (1ULL << 10),       (1ULL << 11),
    (1ULL << 12),       (1ULL << 13),       (1ULL << 14),       (1ULL << 15),
    (1ULL << 16),       (1ULL << 17),       (1ULL << 18),       (1ULL << 19),
    (1ULL << 20),       (1ULL << 21),       (1ULL << 22),       (1ULL << 23),
    (1ULL << 24),       (1ULL << 25),       (1ULL << 26),       (1ULL << 27),
    (1ULL << 28),       (1ULL << 29),       (1ULL << 30),       (1ULL << 31),
    1.0 / (1ULL << 32), 1.0 / (1ULL << 31), 1.0 / (1ULL << 30), 1.0 / (1ULL << 29),
    1.0 / (1ULL << 28), 1.0 / (1ULL << 27), 1.0 / (1ULL << 26), 1.0 / (1ULL << 25),
    1.0 / (1ULL << 24), 1.0 / (1ULL << 23), 1.0 / (1ULL << 22), 1.0 / (1ULL << 21),
    1.0 / (1ULL << 20), 1.0 / (1ULL << 19), 1.0 / (1ULL << 18), 1.0 / (1ULL << 17),
    1.0 / (1ULL << 16), 1.0 / (1ULL << 15), 1.0 / (1ULL << 14), 1.0 / (1ULL << 13),
    1.0 / (1ULL << 12), 1.0 / (1ULL << 11), 1.0 / (1ULL << 10), 1.0 / (1ULL << 9),
    1.0 / (1ULL << 8),  1.0 / (1ULL << 7),  1.0 / (1ULL << 6),  1.0 / (1ULL << 5),
    1.0 / (1ULL << 4),  1.0 / (1ULL << 3),  1.0 / (1ULL << 2),  1.0 / (1ULL << 1),
};

template <typename SType>
SType ScaleAndClamp(double ps, u32 st_scale)
{
  const float conv_ps = float(ps) * m_quantizeTable[st_scale];
  constexpr float min = float(std::numeric_limits<SType>::min());
  constexpr float max = float(std::numeric_limits<SType>::max());

  return SType(std::clamp(conv_ps, min, max));
}

template <typename T>
static inline T ReadUnpaired(FastMMU& mmu, u32 addr)
{
  return mmu.Read<T>(addr);
}

template <typename T>
static inline std::pair<T, T> ReadPair(FastMMU& mmu, u32 addr);

template <>
std::pair<u8, u8> ReadPair<u8>(FastMMU& mmu, u32 addr)
{
  const u16 val = mmu.Read<u16>(addr);
  return {u8(val >> 8), u8(val)};
}

template <>
std::pair<u16, u16> ReadPair<u16>(FastMMU& mmu, u32 addr)
{
  const u32 val = mmu.Read<u32>(addr);
  return {u16(val >> 16), u16(val)};
}

template <>
std::pair<u32, u32> ReadPair<u32>(FastMMU& mmu, u32 addr)
{
  const u64 val = mmu.Read<u64>(addr);
  return {u32(val >> 32), u32(val)};
}

template <typename T>
static inline void WriteUnpaired(FastMMU& mmu, T val, u32 addr)
{
  mmu.Write<T>(val, addr);
}

template <typename T>
static inline void WritePair(FastMMU& mmu, T val1, T val2, u32 addr);

template <>
void WritePair<u8>(FastMMU& mmu, u8 val1, u8 val2, u32 addr)
{
  mmu.Write<u16>((u16{val1} << 8) | u16{val2}, addr);
}

template <>
void WritePair<u16>(FastMMU& mmu, u16 val1, u16 val2, u32 addr)
{
  mmu.Write<u32>((u32{val1} << 16) | u32{val2}, addr);
}

template <>
void WritePair<u32>(FastMMU& mmu, u32 val1, u32 val2, u32 addr)
{
  mmu.Write<u64>((u64{val1} << 32) | u64{val2}, addr);
}

template <typename T>
void QuantizeAndStore(FastMMU& mmu, double ps0, double ps1, u32 addr, u32 instW, u32 st_scale)
{
  using U = std::make_unsigned_t<T>;

  const U conv_ps0 = U(ScaleAndClamp<T>(ps0, st_scale));
  if (instW)
  {
    WriteUnpaired<U>(mmu, conv_ps0, addr);
  }
  else
  {
    const U conv_ps1 = U(ScaleAndClamp<T>(ps1, st_scale));
    WritePair<U>(mmu, conv_ps0, conv_ps1, addr);
  }
}

static inline void Helper_Quantize(FastMMU& mmu, const PowerPC::PowerPCState* ppcs, u32 addr,
                            u32 instI, u32 instRS, u32 instW)
{
  const UGQR gqr(ppcs->spr[SPR_GQR0 + instI]);
  const EQuantizeType st_type = gqr.st_type;
  const u32 st_scale = gqr.st_scale;

  const double ps0 = ppcs->ps[instRS].PS0AsDouble();
  const double ps1 = ppcs->ps[instRS].PS1AsDouble();

  switch (st_type)
  {
  case QUANTIZE_FLOAT:
  {
    const u64 integral_ps0 = std::bit_cast<u64>(ps0);
    const u32 conv_ps0 = ConvertToSingleFTZ(integral_ps0);

    if (instW != 0)
    {
      WriteUnpaired<u32>(mmu, conv_ps0, addr);
    }
    else
    {
      const u64 integral_ps1 = std::bit_cast<u64>(ps1);
      const u32 conv_ps1 = ConvertToSingleFTZ(integral_ps1);

      WritePair<u32>(mmu, conv_ps0, conv_ps1, addr);
    }
    break;
  }

  case QUANTIZE_U8:
    QuantizeAndStore<u8>(mmu, ps0, ps1, addr, instW, st_scale);
    break;

  case QUANTIZE_U16:
    QuantizeAndStore<u16>(mmu, ps0, ps1, addr, instW, st_scale);
    break;

  case QUANTIZE_S8:
    QuantizeAndStore<s8>(mmu, ps0, ps1, addr, instW, st_scale);
    break;

  case QUANTIZE_S16:
    QuantizeAndStore<s16>(mmu, ps0, ps1, addr, instW, st_scale);
    break;

  case QUANTIZE_INVALID1:
  case QUANTIZE_INVALID2:
  case QUANTIZE_INVALID3:
    ASSERT_MSG(POWERPC, 0, "PS dequantize - unknown type to read");
    break;
  }
}

template <typename T>
std::pair<double, double> LoadAndDequantize(FastMMU& mmu, u32 addr, u32 instW, u32 ld_scale)
{
  using U = std::make_unsigned_t<T>;

  float ps0, ps1;
  if (instW != 0)
  {
    const U value = ReadUnpaired<U>(mmu, addr);
    ps0 = float(T(value)) * m_dequantizeTable[ld_scale];
    ps1 = 1.0f;
  }
  else
  {
    const auto [first, second] = ReadPair<U>(mmu, addr);
    ps0 = float(T(first)) * m_dequantizeTable[ld_scale];
    ps1 = float(T(second)) * m_dequantizeTable[ld_scale];
  }
  // ps0 and ps1 always contain finite and normal numbers. So we can just cast them to double
  return {static_cast<double>(ps0), static_cast<double>(ps1)};
}

static inline void Helper_Dequantize(FastMMU& mmu, PowerPC::PowerPCState* ppcs, u32 addr, u32 instI,
                              u32 instRD, u32 instW)
{
  const UGQR gqr(ppcs->spr[SPR_GQR0 + instI]);
  const EQuantizeType ld_type = gqr.ld_type;
  const u32 ld_scale = gqr.ld_scale;

  double ps0 = 0.0;
  double ps1 = 0.0;

  switch (ld_type)
  {
  case QUANTIZE_FLOAT:
    if (instW != 0)
    {
      const u32 value = ReadUnpaired<u32>(mmu, addr);
      ps0 = std::bit_cast<double>(ConvertToDouble(value));
      ps1 = 1.0;
    }
    else
    {
      const auto [first, second] = ReadPair<u32>(mmu, addr);
      ps0 = std::bit_cast<double>(ConvertToDouble(first));
      ps1 = std::bit_cast<double>(ConvertToDouble(second));
    }
    break;

  case QUANTIZE_U8:
    std::tie(ps0, ps1) = LoadAndDequantize<u8>(mmu, addr, instW, ld_scale);
    break;

  case QUANTIZE_U16:
    std::tie(ps0, ps1) = LoadAndDequantize<u16>(mmu, addr, instW, ld_scale);
    break;

  case QUANTIZE_S8:
    std::tie(ps0, ps1) = LoadAndDequantize<s8>(mmu, addr, instW, ld_scale);
    break;

  case QUANTIZE_S16:
    std::tie(ps0, ps1) = LoadAndDequantize<s16>(mmu, addr, instW, ld_scale);
    break;

  case QUANTIZE_INVALID1:
  case QUANTIZE_INVALID2:
  case QUANTIZE_INVALID3:
    ASSERT_MSG(POWERPC, 0, "PS dequantize - unknown type to read");
    ps0 = 0.0;
    ps1 = 0.0;
    break;
  }

  if ((ppcs->Exceptions & EXCEPTION_DSI) != 0)
  {
    return;
  }

  ppcs->ps[instRD].SetBoth(ps0, ps1);
}

[[gnu::always_inline]] inline void psq_l(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  if (HID2(ppc_state).LSQE == 0)
  {
    GenerateProgramException(ppc_state, ProgramExceptionCause::IllegalInstruction);
    return;
  }

  const u32 EA = inst.RA ? (ppc_state.gpr[inst.RA] + u32(inst.SIMM_12)) : u32(inst.SIMM_12);
  Helper_Dequantize(interpreter.m_mmu, &ppc_state, EA, inst.I, inst.RD, inst.W);
}

[[gnu::always_inline]] inline void psq_lu(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  if (HID2(ppc_state).LSQE == 0)
  {
    GenerateProgramException(ppc_state, ProgramExceptionCause::IllegalInstruction);
    return;
  }

  const u32 EA = ppc_state.gpr[inst.RA] + u32(inst.SIMM_12);
  Helper_Dequantize(interpreter.m_mmu, &ppc_state, EA, inst.I, inst.RD, inst.W);

  if ((ppc_state.Exceptions & EXCEPTION_DSI) != 0)
  {
    return;
  }

  ppc_state.gpr[inst.RA] = EA;
}

[[gnu::always_inline]] inline void psq_st(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  if (HID2(ppc_state).LSQE == 0)
  {
    GenerateProgramException(ppc_state, ProgramExceptionCause::IllegalInstruction);
    return;
  }

  const u32 EA = inst.RA ? (ppc_state.gpr[inst.RA] + u32(inst.SIMM_12)) : u32(inst.SIMM_12);
  Helper_Quantize(interpreter.m_mmu, &ppc_state, EA, inst.I, inst.RS, inst.W);
}

[[gnu::always_inline]] inline void psq_stu(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  if (HID2(ppc_state).LSQE == 0)
  {
    GenerateProgramException(ppc_state, ProgramExceptionCause::IllegalInstruction);
    return;
  }

  const u32 EA = ppc_state.gpr[inst.RA] + u32(inst.SIMM_12);
  Helper_Quantize(interpreter.m_mmu, &ppc_state, EA, inst.I, inst.RS, inst.W);

  if ((ppc_state.Exceptions & EXCEPTION_DSI) != 0)
  {
    return;
  }

  ppc_state.gpr[inst.RA] = EA;
}

[[gnu::always_inline]] inline void psq_lx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const u32 EA =
      inst.RA ? (ppc_state.gpr[inst.RA] + ppc_state.gpr[inst.RB]) : ppc_state.gpr[inst.RB];
  Helper_Dequantize(interpreter.m_mmu, &ppc_state, EA, inst.Ix, inst.RD, inst.Wx);
}

[[gnu::always_inline]] inline void psq_stx(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const u32 EA =
      inst.RA ? (ppc_state.gpr[inst.RA] + ppc_state.gpr[inst.RB]) : ppc_state.gpr[inst.RB];
  Helper_Quantize(interpreter.m_mmu, &ppc_state, EA, inst.Ix, inst.RS, inst.Wx);
}

[[gnu::always_inline]] inline void psq_lux(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const u32 EA = ppc_state.gpr[inst.RA] + ppc_state.gpr[inst.RB];
  Helper_Dequantize(interpreter.m_mmu, &ppc_state, EA, inst.Ix, inst.RD, inst.Wx);

  if ((ppc_state.Exceptions & EXCEPTION_DSI) != 0)
  {
    return;
  }

  ppc_state.gpr[inst.RA] = EA;
}

[[gnu::always_inline]] inline void psq_stux(IC& interpreter, UGeckoInstruction inst)
{
  auto& ppc_state = interpreter.m_ppc_state;
  const u32 EA = ppc_state.gpr[inst.RA] + ppc_state.gpr[inst.RB];
  Helper_Quantize(interpreter.m_mmu, &ppc_state, EA, inst.Ix, inst.RS, inst.Wx);

  if ((ppc_state.Exceptions & EXCEPTION_DSI) != 0)
  {
    return;
  }

  ppc_state.gpr[inst.RA] = EA;
}

#pragma clang diagnostic pop
}  // namespace WiiRecomp::Inline
