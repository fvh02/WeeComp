// WiiRecomp: THPVideoDecode (Nintendo-SDK, THP-Videos) nativ statt über den übersetzten PowerPC-Code.
// Ablauf wie THPDec.c (SDK 2004, Decomp projectPiki/pikmin2). Die IDCT ist Befehl für Befehl aus dem
// Paired-Single-Assembler übertragen und rechnet mit Dolphins Interpreter-Funktionen, damit jedes Pixel
// gleich herauskommt. Ausgabe direkt in die Kacheln (GX I8, 8×4) statt über den Locked Cache.
#include "Core/WiiRecomp/THP.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "Common/CommonTypes.h"
#include "Common/Swap.h"
#include "Core/Core.h"
#include "Core/CoreTiming.h"
#include "Core/HLE/HLE.h"
#include "Core/HW/SystemTimers.h"
#include "Core/HW/Memmap.h"
#include "Core/PowerPC/Interpreter/Interpreter_FPUtils.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"

namespace WiiRecomp::THP
{
namespace
{
constexpr u8 kNatural[64 + 16] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33,
    40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54,
    47, 55, 62, 63,
    // Überlauf bei kaputten Daten wie libjpeg auf das letzte Feld
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63};

constexpr double kAAN[8] = {1.0,         1.387039845, 1.306562965, 1.175875602,
                            1.0,         0.785694958, 0.541196100, 0.275899379};

struct Huff
{
  s32 maxCode[18];
  s32 valPtr[17];
  const u8* vij;
  u16 fast[1 << 9];  // Länge << 8 | Wert, 0 = langer Code
};

struct Bits
{
  const u8* base;
  const u8* end;
  u64 pos;  // Bitposition ab base

  u32 Peek32() const
  {
    const u8* p = base + (pos >> 3);
    u64 w = 0;
    for (int i = 0; i < 5; ++i)
      w = w << 8 | (p + i < end ? p[i] : 0);
    return u32(w >> (8 - (pos & 7)));
  }
  u32 Get(u32 n)
  {
    const u32 v = n ? Peek32() >> (32 - n) : 0;
    pos += n;
    return v;
  }
};

struct Comp
{
  u8 q, dc, ac;
  s16 pred;
};

struct State
{
  Bits bits;
  u16 w, h;
  Comp comp[3];
  float quant[4][64];
  Huff huff[4];
  u32 valid_huff;
  bool rst;
  u16 nmcu, currmcu;
};

void BuildHuff(Huff& t, const u8* counts, const u8* vij)
{
  u16 codes[256];
  u8 sizes[257];
  int p = 0;
  for (int l = 1; l <= 16; ++l)
    for (int i = 0; i < counts[l - 1] && p < 256; ++i)
      sizes[p++] = u8(l);
  sizes[p] = 0;
  u16 code = 0;
  u8 si = sizes[0];
  p = 0;
  while (sizes[p])
  {
    while (sizes[p] == si)
      codes[p++] = code++;
    code <<= 1;
    ++si;
  }
  p = 0;
  for (int l = 1; l <= 16; ++l)
  {
    if (counts[l - 1])
    {
      t.valPtr[l] = p - codes[p];
      p += counts[l - 1];
      t.maxCode[l] = codes[p - 1];
    }
    else
    {
      t.maxCode[l] = -1;
      t.valPtr[l] = -1;
    }
  }
  t.maxCode[17] = 0xfffff;
  t.vij = vij;
  std::memset(t.fast, 0, sizeof(t.fast));
  for (u32 j = 0; j < (1u << 9); ++j)
  {
    for (int l = 1; l <= 9; ++l)
    {
      const s32 c = s32(j >> (9 - l));
      if (c <= t.maxCode[l])
      {
        t.fast[j] = u16(l << 8 | vij[c + t.valPtr[l]]);
        break;
      }
    }
  }
}

u32 Decode(Bits& b, const Huff& t)
{
  const u32 peek = b.Peek32();
  if (const u16 f = t.fast[peek >> 23])
  {
    b.pos += f >> 8;
    return f & 0xFF;
  }
  for (int l = 10; l <= 16; ++l)
  {
    const s32 code = s32(peek >> (32 - l));
    if (code <= t.maxCode[l])
    {
      b.pos += u32(l);
      return t.vij[code + t.valPtr[l]];
    }
  }
  b.pos += 16;  // ungültiger Code (nur bei kaputten Daten)
  return 0;
}

s32 Extend(u32 v, u32 n)
{
  return (n && v < (1u << (n - 1))) ? s32(v) + s32((0xFFFFFFFFu << n) + 1) : s32(v);
}

void DecodeBlock(State& s, Comp& c, s16* block)
{
  std::memset(block, 0, 64 * sizeof(s16));
  const u32 t = Decode(s.bits, s.huff[c.dc << 1]);
  const s32 diff = s16(Extend(s.bits.Get(t), t));
  c.pred = s16(c.pred + diff);
  block[0] = c.pred;
  const Huff& ac = s.huff[(c.ac << 1) + 1];
  for (int k = 1; k < 64; ++k)
  {
    const u32 sym = Decode(s.bits, ac);
    const u32 size = sym & 15, run = sym >> 4;
    if (size == 0)
    {
      if (run != 15)
        break;
      k += 15;
      continue;
    }
    k += run;
    block[kNatural[k]] = s16(Extend(s.bits.Get(size), size));
  }
}

// ---- IDCT (Paired Single wie im Interpreter)
struct PS
{
  double v[2];
};

#define PPC_ ppc
#define FS(x) double(ForceSingle(PPC_.fpscr, (x)))
#define PS_ADD(a, b) PS{FS(NI_add(PPC_, (a).v[0], (b).v[0]).value), FS(NI_add(PPC_, (a).v[1], (b).v[1]).value)}
#define PS_SUB(a, b) PS{FS(NI_sub(PPC_, (a).v[0], (b).v[0]).value), FS(NI_sub(PPC_, (a).v[1], (b).v[1]).value)}
#define PS_MUL(a, c)                                                                               \
  PS{FS(NI_mul(PPC_, (a).v[0], Force25Bit((c).v[0])).value),                                       \
     FS(NI_mul(PPC_, (a).v[1], Force25Bit((c).v[1])).value)}
#define PS_MADD(a, c, b)                                                                           \
  PS{FS(NI_madd<true>(PPC_, (a).v[0], (c).v[0], (b).v[0]).value),                                  \
     FS(NI_madd<true>(PPC_, (a).v[1], (c).v[1], (b).v[1]).value)}
#define PS_MSUB(a, c, b)                                                                           \
  PS{FS(NI_msub<true>(PPC_, (a).v[0], (c).v[0], (b).v[0]).value),                                  \
     FS(NI_msub<true>(PPC_, (a).v[1], (c).v[1], (b).v[1]).value)}
#define PS_NMSUB(a, c, b) Neg(PS_MSUB(a, c, b))

inline PS Neg(PS x)
{
  for (double& d : x.v)
    d = std::isnan(d) ? d : -d;
  return x;
}
inline PS LD16(const u8* p)
{
  s16 a, b;
  std::memcpy(&a, p, 2);
  std::memcpy(&b, p + 2, 2);
  return PS{double(float(a)), double(float(b))};
}
inline PS LDF(const u8* p)
{
  float a, b;
  std::memcpy(&a, p, 4);
  std::memcpy(&b, p + 4, 4);
  return PS{double(a), double(b)};
}
inline void STF(u8* p, PS x)
{
  const float a = float(x.v[0]), b = float(x.v[1]);
  std::memcpy(p, &a, 4);
  std::memcpy(p + 4, &b, 4);
}
// psq_st mit GQR6 = 0x3D04: u8, Skala 2^-3, abschneiden wie ScaleAndClamp
inline u8 Q8(double d)
{
  return u8(std::clamp(float(d) * 0.125f, 0.0f, 255.0f));
}
inline void ST8(u8* p, PS x)
{
  p[0] = Q8(x.v[0]);
  p[1] = Q8(x.v[1]);
}
inline u32 LW(const u8* p)
{
  u32 v;
  std::memcpy(&v, p, 4);
  return v;
}
inline u32 LH(const u8* p)
{
  u16 v;
  std::memcpy(&v, p, 2);
  return v;
}
inline PS K(float f)
{
  return PS{double(f), double(f)};
}

#define IDCT_VARS                                                                                  \
  PS tmp0{}, tmp1{}, tmp2{}, tmp3{}, tmp4{}, tmp5{}, tmp6{}, tmp7{}, tmp8{}, tmp9{};               \
  PS tmp10{}, tmp11{}, tmp12{}, tmp13{}, tmp20{}, tmp21{}, tmp22{}, tmp23{};                       \
  const PS cc4 = K(1.414213562F), cc2 = K(1.847759065F), cc2c6s = K(1.082392200F);                 \
  const PS cc2c6a = K(-2.613125930F), bias = K(1024.0F);                                           \
  alignas(8) float wsbuf[66];                                                                      \
  u8* const WS0 = reinterpret_cast<u8*>(wsbuf + 2);                                                \
  u8* ws = WS0 - 8;                                                                                \
  u32 itmp0 = 0, itmp1 = 0, itmp2 = 0, itmp3 = 0, off0 = 0, off1 = 0, ctr = 0;                      \
  s32 cr = 0;                                                                                      \
  u8 *out0 = nullptr, *out1 = nullptr;

void IdctNoYPos(PowerPC::PowerPCState& ppc, const u8* in, const u8* q, u32 xPos, u8* obase, u32 wid)
{
  IDCT_VARS
  itmp2 = 8;
  ctr = itmp2;
  _loopHead0:;
  tmp10 = LD16(in+0);
  tmp11 = LDF(q+0);
  itmp0 = LW(in+12);
  itmp3 = LW(in+8);
  tmp10 = PS_MUL(tmp10, tmp11);
  itmp1 = LW(in+4);
  itmp2 = LH(in+2);
  itmp0 = itmp0 | itmp3;
  _loopHead1:;
  cr = s32(itmp0) - 0;
  if (cr != 0) goto _regularIDCT;
  tmp0 = PS{tmp10.v[0], tmp10.v[0]};
  cr = s32(itmp1) - 0;
  STF(ws+8, tmp0);
  if (cr != 0) goto _halfIDCT;
  STF(ws+16, tmp0);
  cr = s32(itmp2) - 0;
  STF(ws+24, tmp0);
  if (cr != 0) goto _quarterIDCT;
  q = q + 32;
  ws += 32;
  STF(ws+0, tmp0);
  in = in + 16;
  if (--ctr != 0) goto _loopHead0;
  goto _loopEnd;
  _quarterIDCT:;
  in = in + 16;
  tmp2 = PS_MSUB(tmp10, cc2, tmp10);
  q = q + 32;
  tmp9 = PS{tmp10.v[0], tmp10.v[0]};
  itmp1 = LW(in+4);
  tmp1 = PS_SUB(cc2, cc2c6s);
  tmp3 = PS_MSUB(tmp10, cc4, tmp2);
  itmp2 = LH(in+2);
  tmp5 = PS{tmp10.v[1], tmp2.v[1]};
  tmp11 = LDF(q+0);
  tmp4 = PS_NMSUB(tmp10, tmp1, tmp3);
  tmp7 = PS_ADD(tmp9, tmp5);
  tmp10 = LD16(in+0);
  tmp6 = PS{tmp3.v[1], tmp4.v[1]};
  tmp5 = PS_SUB(tmp9, tmp5);
  itmp0 = LW(in+12);
  tmp8 = PS_ADD(tmp9, tmp6);
  itmp3 = LW(in+8);
  tmp6 = PS_SUB(tmp9, tmp6);
  ws += 8;
  STF(ws+0, tmp7);
  tmp6 = PS{tmp6.v[1], tmp6.v[0]};
  ws += 8;
  STF(ws+0, tmp8);
  tmp5 = PS{tmp5.v[1], tmp5.v[0]};
  itmp0 = itmp0 | itmp3;
  ws += 8;
  STF(ws+0, tmp6);
  tmp10 = PS_MUL(tmp10, tmp11);
  ws += 8;
  STF(ws+0, tmp5);
  if (--ctr != 0) goto _loopHead1;
  goto _loopEnd;
  _halfIDCT:;
  tmp1 = LD16(in+4);
  tmp9 = LDF(q+8);
  in = in + 16;
  tmp1 = PS_MUL(tmp1, tmp9);
  q = q + 32;
  tmp3 = PS_SUB(tmp10, tmp1);
  tmp2 = PS_ADD(tmp10, tmp1);
  itmp0 = LW(in+12);
  tmp4 = PS_MADD(tmp1, cc4, tmp3);
  tmp5 = PS_NMSUB(tmp1, cc4, tmp2);
  tmp8 = PS_MUL(tmp3, cc2);
  tmp4 = PS{tmp2.v[0], tmp4.v[0]};
  itmp3 = LW(in+8);
  tmp6 = PS_NMSUB(tmp1, cc2c6a, tmp8);
  tmp5 = PS{tmp5.v[0], tmp3.v[0]};
  itmp1 = LW(in+4);
  tmp6 = PS_SUB(tmp6, tmp2);
  tmp7 = PS_NMSUB(tmp10, cc2c6s, tmp8);
  itmp2 = LH(in+2);
  tmp2 = PS{tmp2.v[1], tmp6.v[1]};
  tmp8 = PS_MSUB(tmp3, cc4, tmp6);
  tmp10 = LD16(in+0);
  tmp9 = PS_ADD(tmp4, tmp2);
  tmp7 = PS_SUB(tmp7, tmp8);
  tmp11 = LDF(q+0);
  tmp3 = PS{tmp8.v[1], tmp7.v[1]};
  tmp4 = PS_SUB(tmp4, tmp2);
  ws += 8;
  STF(ws+0, tmp9);
  tmp0 = PS_ADD(tmp5, tmp3);
  tmp1 = PS_SUB(tmp5, tmp3);
  itmp0 = itmp0 | itmp3;
  ws += 8;
  STF(ws+0, tmp0);
  tmp1 = PS{tmp1.v[1], tmp1.v[0]};
  tmp4 = PS{tmp4.v[1], tmp4.v[0]};
  ws += 8;
  STF(ws+0, tmp1);
  tmp10 = PS_MUL(tmp10, tmp11);
  ws += 8;
  STF(ws+0, tmp4);
  if (--ctr != 0) goto _loopHead1;
  goto _loopEnd;
  _regularIDCT:;
  tmp9 = LD16(in+4);
  tmp5 = LDF(q+8);
  tmp9 = PS_MUL(tmp9, tmp5);
  tmp2 = LD16(in+8);
  tmp6 = LDF(q+16);
  tmp0 = PS{tmp10.v[0], tmp9.v[1]};
  tmp3 = LD16(in+12);
  tmp1 = PS{tmp9.v[0], tmp10.v[1]};
  tmp7 = LDF(q+24);
  in = in + 16;
  tmp4 = PS_MADD(tmp2, tmp6, tmp0);
  tmp5 = PS_NMSUB(tmp2, tmp6, tmp0);
  tmp6 = PS_MADD(tmp3, tmp7, tmp1);
  tmp7 = PS_NMSUB(tmp3, tmp7, tmp1);
  q = q + 32;
  tmp0 = PS_ADD(tmp4, tmp6);
  tmp3 = PS_SUB(tmp4, tmp6);
  tmp2 = PS_MSUB(tmp7, cc4, tmp6);
  itmp0 = LW(in+12);
  tmp8 = PS_SUB(tmp7, tmp5);
  tmp1 = PS_ADD(tmp5, tmp2);
  tmp2 = PS_SUB(tmp5, tmp2);
  tmp8 = PS_MUL(tmp8, cc2);
  itmp3 = LW(in+8);
  tmp1 = PS{tmp0.v[0], tmp1.v[0]};
  tmp6 = PS_NMSUB(tmp5, cc2c6a, tmp8);
  tmp4 = PS_MSUB(tmp7, cc2c6s, tmp8);
  itmp1 = LW(in+4);
  tmp6 = PS_SUB(tmp6, tmp0);
  tmp2 = PS{tmp2.v[0], tmp3.v[0]};
  itmp2 = LH(in+2);
  tmp5 = PS_MADD(tmp3, cc4, tmp6);
  tmp7 = PS{tmp0.v[1], tmp6.v[1]};
  tmp10 = LD16(in+0);
  tmp4 = PS_SUB(tmp4, tmp5);
  tmp3 = PS_ADD(tmp1, tmp7);
  tmp11 = LDF(q+0);
  tmp4 = PS{tmp5.v[1], tmp4.v[1]};
  tmp0 = PS_SUB(tmp1, tmp7);
  tmp10 = PS_MUL(tmp10, tmp11);
  tmp5 = PS_ADD(tmp2, tmp4);
  tmp6 = PS_SUB(tmp2, tmp4);
  tmp5 = PS{tmp5.v[1], tmp5.v[0]};
  ws += 8;
  STF(ws+0, tmp3);
  tmp0 = PS{tmp0.v[1], tmp0.v[0]};
  ws += 8;
  STF(ws+0, tmp6);
  ws += 8;
  STF(ws+0, tmp5);
  itmp0 = itmp0 | itmp3;
  ws += 8;
  STF(ws+0, tmp0);
  if (--ctr != 0) goto _loopHead1;
  _loopEnd:;
  // ---- Spaltenteil
  ws = WS0;
  tmp10 = LDF(ws+0);
  xPos = xPos << 2;
  tmp11 = LDF(ws+128);
  off1 = wid << 2;
  tmp12 = LDF(ws+64);
  off0 = xPos;
  tmp6 = PS_ADD(tmp10, tmp11);
  tmp13 = LDF(ws+192);
  tmp8 = PS_SUB(tmp10, tmp11);
  off1 = off0 + off1;
  tmp6 = PS_ADD(tmp6, bias);
  itmp0 = 3;
  tmp7 = PS_ADD(tmp12, tmp13);
  out0 = obase + off0;
  tmp9 = PS_SUB(tmp12, tmp13);
  tmp0 = PS_ADD(tmp6, tmp7);
  out1 = obase + off1;
  tmp8 = PS_ADD(tmp8, bias);
  ctr = itmp0;
  _loopHead10:;
  tmp4 = LDF(ws+32);
  tmp9 = PS_MSUB(tmp9, cc4, tmp7);
  tmp5 = LDF(ws+96);
  tmp3 = PS_SUB(tmp6, tmp7);
  tmp1 = PS_ADD(tmp8, tmp9);
  tmp6 = LDF(ws+160);
  tmp2 = PS_SUB(tmp8, tmp9);
  tmp7 = LDF(ws+224);
  tmp8 = PS_ADD(tmp6, tmp5);
  tmp6 = PS_SUB(tmp6, tmp5);
  ws = ws + 8;
  tmp9 = PS_ADD(tmp4, tmp7);
  tmp4 = PS_SUB(tmp4, tmp7);
  tmp10 = LDF(ws+0);
  tmp7 = PS_ADD(tmp9, tmp8);
  tmp5 = PS_SUB(tmp9, tmp8);
  tmp8 = PS_ADD(tmp6, tmp4);
  tmp11 = LDF(ws+128);
  tmp9 = PS_ADD(tmp0, tmp7);
  tmp8 = PS_MUL(tmp8, cc2);
  tmp12 = LDF(ws+64);
  tmp23 = PS_SUB(tmp0, tmp7);
  tmp6 = PS_MADD(tmp6, cc2c6a, tmp8);
  tmp13 = LDF(ws+192);
  tmp6 = PS_SUB(tmp6, tmp7);
  off0 = off0 + 2;
  ST8(out0+0, tmp9);
  tmp4 = PS_MSUB(tmp4, cc2c6s, tmp8);
  tmp9 = PS_ADD(tmp1, tmp6);
  tmp5 = PS_MSUB(tmp5, cc4, tmp6);
  tmp22 = PS_SUB(tmp1, tmp6);
  ST8(out0+8, tmp9);
  tmp8 = PS_ADD(tmp2, tmp5);
  tmp4 = PS_ADD(tmp4, tmp5);
  ST8(out0+16, tmp8);
  off1 = off1 + 2;
  tmp9 = PS_SUB(tmp3, tmp4);
  tmp20 = PS_ADD(tmp3, tmp4);
  ST8(out0+24, tmp9);
  tmp21 = PS_SUB(tmp2, tmp5);
  tmp6 = PS_ADD(tmp10, tmp11);
  ST8(out1+0, tmp20);
  tmp8 = PS_SUB(tmp10, tmp11);
  tmp6 = PS_ADD(tmp6, bias);
  ST8(out1+8, tmp21);
  tmp7 = PS_ADD(tmp12, tmp13);
  tmp9 = PS_SUB(tmp12, tmp13);
  ST8(out1+16, tmp22);
  out0 = obase + off0;
  tmp0 = PS_ADD(tmp6, tmp7);
  ST8(out1+24, tmp23);
  tmp8 = PS_ADD(tmp8, bias);
  out1 = obase + off1;
  if (--ctr != 0) goto _loopHead10;
  tmp4 = LDF(ws+32);
  tmp9 = PS_MSUB(tmp9, cc4, tmp7);
  tmp5 = LDF(ws+96);
  tmp3 = PS_SUB(tmp6, tmp7);
  tmp1 = PS_ADD(tmp8, tmp9);
  tmp6 = LDF(ws+160);
  tmp2 = PS_SUB(tmp8, tmp9);
  tmp7 = LDF(ws+224);
  tmp8 = PS_ADD(tmp6, tmp5);
  tmp6 = PS_SUB(tmp6, tmp5);
  tmp9 = PS_ADD(tmp4, tmp7);
  tmp4 = PS_SUB(tmp4, tmp7);
  tmp7 = PS_ADD(tmp9, tmp8);
  tmp5 = PS_SUB(tmp9, tmp8);
  tmp8 = PS_ADD(tmp6, tmp4);
  tmp9 = PS_ADD(tmp0, tmp7);
  tmp8 = PS_MUL(tmp8, cc2);
  tmp23 = PS_SUB(tmp0, tmp7);
  tmp6 = PS_MADD(tmp6, cc2c6a, tmp8);
  ST8(out0+0, tmp9);
  tmp6 = PS_SUB(tmp6, tmp7);
  tmp4 = PS_MSUB(tmp4, cc2c6s, tmp8);
  ST8(out1+24, tmp23);
  tmp9 = PS_ADD(tmp1, tmp6);
  tmp5 = PS_MSUB(tmp5, cc4, tmp6);
  tmp22 = PS_SUB(tmp1, tmp6);
  ST8(out0+8, tmp9);
  tmp8 = PS_ADD(tmp2, tmp5);
  tmp4 = PS_ADD(tmp4, tmp5);
  ST8(out1+16, tmp22);
  ST8(out0+16, tmp8);
  tmp9 = PS_SUB(tmp3, tmp4);
  tmp20 = PS_ADD(tmp3, tmp4);
  ST8(out0+24, tmp9);
  tmp21 = PS_SUB(tmp2, tmp5);
  ST8(out1+0, tmp20);
  ST8(out1+8, tmp21);
  

}

void IdctY8(PowerPC::PowerPCState& ppc, const u8* in, const u8* q, u32 xPos, u8* obase, u32 wid)
{
  IDCT_VARS
  itmp2 = 8;
  ctr = itmp2;
  _loopHead0:;
  tmp10 = LD16(in+0);
  tmp11 = LDF(q+0);
  itmp0 = LW(in+12);
  itmp3 = LW(in+8);
  tmp10 = PS_MUL(tmp10, tmp11);
  itmp1 = LW(in+4);
  itmp2 = LH(in+2);
  itmp0 = itmp0 | itmp3;
  _loopHead1:;
  cr = s32(itmp0) - 0;
  if (cr != 0) goto _regularIDCT;
  tmp0 = PS{tmp10.v[0], tmp10.v[0]};
  cr = s32(itmp1) - 0;
  STF(ws+8, tmp0);
  if (cr != 0) goto _halfIDCT;
  STF(ws+16, tmp0);
  cr = s32(itmp2) - 0;
  STF(ws+24, tmp0);
  if (cr != 0) goto _quarterIDCT;
  q = q + 32;
  ws += 32;
  STF(ws+0, tmp0);
  in = in + 16;
  if (--ctr != 0) goto _loopHead0;
  goto _loopEnd;
  _quarterIDCT:;
  tmp2 = PS_MSUB(tmp10, cc2, tmp10);
  in = in + 16;
  tmp9 = PS{tmp10.v[0], tmp10.v[0]};
  q = q + 32;
  tmp1 = PS_SUB(cc2, cc2c6s);
  itmp1 = LW(in+4);
  tmp3 = PS_MSUB(tmp10, cc4, tmp2);
  itmp2 = LH(in+2);
  tmp5 = PS{tmp10.v[1], tmp2.v[1]};
  tmp11 = LDF(q+0);
  tmp4 = PS_NMSUB(tmp10, tmp1, tmp3);
  tmp7 = PS_ADD(tmp9, tmp5);
  tmp10 = LD16(in+0);
  tmp6 = PS{tmp3.v[1], tmp4.v[1]};
  tmp5 = PS_SUB(tmp9, tmp5);
  itmp0 = LW(in+12);
  tmp8 = PS_ADD(tmp9, tmp6);
  itmp3 = LW(in+8);
  tmp6 = PS_SUB(tmp9, tmp6);
  ws += 8;
  STF(ws+0, tmp7);
  tmp6 = PS{tmp6.v[1], tmp6.v[0]};
  ws += 8;
  STF(ws+0, tmp8);
  tmp5 = PS{tmp5.v[1], tmp5.v[0]};
  itmp0 = itmp0 | itmp3;
  ws += 8;
  STF(ws+0, tmp6);
  tmp10 = PS_MUL(tmp10, tmp11);
  ws += 8;
  STF(ws+0, tmp5);
  if (--ctr != 0) goto _loopHead1;
  goto _loopEnd;
  _halfIDCT:;
  tmp1 = LD16(in+4);
  tmp9 = LDF(q+8);
  in = in + 16;
  tmp1 = PS_MUL(tmp1, tmp9);
  q = q + 32;
  tmp3 = PS_SUB(tmp10, tmp1);
  tmp2 = PS_ADD(tmp10, tmp1);
  itmp0 = LW(in+12);
  tmp4 = PS_MADD(tmp1, cc4, tmp3);
  tmp5 = PS_NMSUB(tmp1, cc4, tmp2);
  tmp8 = PS_MUL(tmp3, cc2);
  tmp4 = PS{tmp2.v[0], tmp4.v[0]};
  itmp3 = LW(in+8);
  tmp6 = PS_NMSUB(tmp1, cc2c6a, tmp8);
  tmp5 = PS{tmp5.v[0], tmp3.v[0]};
  itmp1 = LW(in+4);
  tmp6 = PS_SUB(tmp6, tmp2);
  tmp7 = PS_NMSUB(tmp10, cc2c6s, tmp8);
  itmp2 = LH(in+2);
  tmp2 = PS{tmp2.v[1], tmp6.v[1]};
  tmp8 = PS_MSUB(tmp3, cc4, tmp6);
  tmp10 = LD16(in+0);
  tmp9 = PS_ADD(tmp4, tmp2);
  tmp7 = PS_SUB(tmp7, tmp8);
  tmp11 = LDF(q+0);
  tmp3 = PS{tmp8.v[1], tmp7.v[1]};
  tmp4 = PS_SUB(tmp4, tmp2);
  ws += 8;
  STF(ws+0, tmp9);
  tmp0 = PS_ADD(tmp5, tmp3);
  tmp1 = PS_SUB(tmp5, tmp3);
  itmp0 = itmp0 | itmp3;
  ws += 8;
  STF(ws+0, tmp0);
  tmp1 = PS{tmp1.v[1], tmp1.v[0]};
  tmp4 = PS{tmp4.v[1], tmp4.v[0]};
  ws += 8;
  STF(ws+0, tmp1);
  tmp10 = PS_MUL(tmp10, tmp11);
  ws += 8;
  STF(ws+0, tmp4);
  if (--ctr != 0) goto _loopHead1;
  goto _loopEnd;
  _regularIDCT:;
  tmp9 = LD16(in+4);
  tmp5 = LDF(q+8);
  tmp9 = PS_MUL(tmp9, tmp5);
  tmp2 = LD16(in+8);
  tmp6 = LDF(q+16);
  tmp0 = PS{tmp10.v[0], tmp9.v[1]};
  tmp3 = LD16(in+12);
  tmp1 = PS{tmp9.v[0], tmp10.v[1]};
  tmp7 = LDF(q+24);
  in = in + 16;
  tmp4 = PS_MADD(tmp2, tmp6, tmp0);
  tmp5 = PS_NMSUB(tmp2, tmp6, tmp0);
  tmp6 = PS_MADD(tmp3, tmp7, tmp1);
  tmp7 = PS_NMSUB(tmp3, tmp7, tmp1);
  q = q + 32;
  tmp0 = PS_ADD(tmp4, tmp6);
  tmp3 = PS_SUB(tmp4, tmp6);
  tmp2 = PS_MSUB(tmp7, cc4, tmp6);
  itmp0 = LW(in+12);
  tmp8 = PS_SUB(tmp7, tmp5);
  tmp1 = PS_ADD(tmp5, tmp2);
  tmp2 = PS_SUB(tmp5, tmp2);
  tmp8 = PS_MUL(tmp8, cc2);
  itmp3 = LW(in+8);
  tmp1 = PS{tmp0.v[0], tmp1.v[0]};
  tmp6 = PS_NMSUB(tmp5, cc2c6a, tmp8);
  tmp4 = PS_MSUB(tmp7, cc2c6s, tmp8);
  itmp1 = LW(in+4);
  tmp6 = PS_SUB(tmp6, tmp0);
  tmp2 = PS{tmp2.v[0], tmp3.v[0]};
  itmp2 = LH(in+2);
  tmp5 = PS_MADD(tmp3, cc4, tmp6);
  tmp7 = PS{tmp0.v[1], tmp6.v[1]};
  tmp10 = LD16(in+0);
  tmp4 = PS_SUB(tmp4, tmp5);
  tmp3 = PS_ADD(tmp1, tmp7);
  tmp11 = LDF(q+0);
  tmp4 = PS{tmp5.v[1], tmp4.v[1]};
  tmp0 = PS_SUB(tmp1, tmp7);
  tmp10 = PS_MUL(tmp10, tmp11);
  tmp5 = PS_ADD(tmp2, tmp4);
  tmp6 = PS_SUB(tmp2, tmp4);
  tmp5 = PS{tmp5.v[1], tmp5.v[0]};
  ws += 8;
  STF(ws+0, tmp3);
  tmp0 = PS{tmp0.v[1], tmp0.v[0]};
  ws += 8;
  STF(ws+0, tmp6);
  ws += 8;
  STF(ws+0, tmp5);
  itmp0 = itmp0 | itmp3;
  ws += 8;
  STF(ws+0, tmp0);
  if (--ctr != 0) goto _loopHead1;
  _loopEnd:;
  // ---- Spaltenteil
  ws = WS0;
  tmp10 = LDF(ws+0);
  off0 = wid << 3;
  tmp11 = LDF(ws+128);
  xPos = xPos << 2;
  tmp12 = LDF(ws+64);
  off1 = wid << 2;
  tmp6 = PS_ADD(tmp10, tmp11);
  off0 = off0 + xPos;
  tmp13 = LDF(ws+192);
  tmp8 = PS_SUB(tmp10, tmp11);
  off1 = off0 + off1;
  tmp6 = PS_ADD(tmp6, bias);
  itmp0 = 3;
  tmp7 = PS_ADD(tmp12, tmp13);
  out0 = obase + off0;
  tmp9 = PS_SUB(tmp12, tmp13);
  tmp0 = PS_ADD(tmp6, tmp7);
  out1 = obase + off1;
  tmp8 = PS_ADD(tmp8, bias);
  ctr = itmp0;
  _loopHead10:;
  tmp4 = LDF(ws+32);
  tmp9 = PS_MSUB(tmp9, cc4, tmp7);
  tmp5 = LDF(ws+96);
  tmp3 = PS_SUB(tmp6, tmp7);
  tmp1 = PS_ADD(tmp8, tmp9);
  tmp6 = LDF(ws+160);
  tmp2 = PS_SUB(tmp8, tmp9);
  tmp7 = LDF(ws+224);
  tmp8 = PS_ADD(tmp6, tmp5);
  tmp6 = PS_SUB(tmp6, tmp5);
  ws = ws + 8;
  tmp9 = PS_ADD(tmp4, tmp7);
  tmp4 = PS_SUB(tmp4, tmp7);
  tmp10 = LDF(ws+0);
  tmp7 = PS_ADD(tmp9, tmp8);
  tmp5 = PS_SUB(tmp9, tmp8);
  tmp8 = PS_ADD(tmp6, tmp4);
  tmp11 = LDF(ws+128);
  tmp9 = PS_ADD(tmp0, tmp7);
  tmp8 = PS_MUL(tmp8, cc2);
  tmp12 = LDF(ws+64);
  tmp23 = PS_SUB(tmp0, tmp7);
  tmp6 = PS_MADD(tmp6, cc2c6a, tmp8);
  tmp13 = LDF(ws+192);
  tmp6 = PS_SUB(tmp6, tmp7);
  off0 = off0 + 2;
  ST8(out0+0, tmp9);
  tmp4 = PS_MSUB(tmp4, cc2c6s, tmp8);
  tmp9 = PS_ADD(tmp1, tmp6);
  tmp5 = PS_MSUB(tmp5, cc4, tmp6);
  tmp22 = PS_SUB(tmp1, tmp6);
  ST8(out0+8, tmp9);
  tmp8 = PS_ADD(tmp2, tmp5);
  tmp4 = PS_ADD(tmp4, tmp5);
  ST8(out0+16, tmp8);
  off1 = off1 + 2;
  tmp9 = PS_SUB(tmp3, tmp4);
  tmp20 = PS_ADD(tmp3, tmp4);
  ST8(out0+24, tmp9);
  tmp21 = PS_SUB(tmp2, tmp5);
  tmp6 = PS_ADD(tmp10, tmp11);
  ST8(out1+0, tmp20);
  tmp8 = PS_SUB(tmp10, tmp11);
  tmp6 = PS_ADD(tmp6, bias);
  ST8(out1+8, tmp21);
  tmp7 = PS_ADD(tmp12, tmp13);
  tmp9 = PS_SUB(tmp12, tmp13);
  ST8(out1+16, tmp22);
  out0 = obase + off0;
  tmp0 = PS_ADD(tmp6, tmp7);
  ST8(out1+24, tmp23);
  tmp8 = PS_ADD(tmp8, bias);
  out1 = obase + off1;
  if (--ctr != 0) goto _loopHead10;
  tmp4 = LDF(ws+32);
  tmp9 = PS_MSUB(tmp9, cc4, tmp7);
  tmp5 = LDF(ws+96);
  tmp3 = PS_SUB(tmp6, tmp7);
  tmp1 = PS_ADD(tmp8, tmp9);
  tmp6 = LDF(ws+160);
  tmp2 = PS_SUB(tmp8, tmp9);
  tmp7 = LDF(ws+224);
  tmp8 = PS_ADD(tmp6, tmp5);
  tmp6 = PS_SUB(tmp6, tmp5);
  tmp9 = PS_ADD(tmp4, tmp7);
  tmp4 = PS_SUB(tmp4, tmp7);
  tmp7 = PS_ADD(tmp9, tmp8);
  tmp5 = PS_SUB(tmp9, tmp8);
  tmp8 = PS_ADD(tmp6, tmp4);
  tmp9 = PS_ADD(tmp0, tmp7);
  tmp8 = PS_MUL(tmp8, cc2);
  tmp23 = PS_SUB(tmp0, tmp7);
  tmp6 = PS_MADD(tmp6, cc2c6a, tmp8);
  ST8(out0+0, tmp9);
  tmp6 = PS_SUB(tmp6, tmp7);
  tmp4 = PS_MSUB(tmp4, cc2c6s, tmp8);
  ST8(out1+24, tmp23);
  tmp9 = PS_ADD(tmp1, tmp6);
  tmp5 = PS_MSUB(tmp5, cc4, tmp6);
  tmp22 = PS_SUB(tmp1, tmp6);
  ST8(out0+8, tmp9);
  tmp8 = PS_ADD(tmp2, tmp5);
  tmp4 = PS_ADD(tmp4, tmp5);
  ST8(out0+16, tmp8);
  tmp9 = PS_SUB(tmp3, tmp4);
  ST8(out1+16, tmp22);
  tmp20 = PS_ADD(tmp3, tmp4);
  ST8(out0+24, tmp9);
  tmp21 = PS_SUB(tmp2, tmp5);
  ST8(out1+0, tmp20);
  ST8(out1+8, tmp21);
  

}

u8 ReadQuant(State& s, const u8*& f)
{
  u16 length = u16(f[0] << 8 | f[1]);
  f += 2;
  length -= 2;
  for (;;)
  {
    const u8 id = *f++ & 3;
    float qt[64];
    for (int i = 0; i < 64; ++i)
      qt[kNatural[i]] = float(*f++);
    for (int r = 0, i = 0; r < 8; ++r)
      for (int c = 0; c < 8; ++c, ++i)
        s.quant[id][i] = float(double(qt[i]) * kAAN[r] * kAAN[c]);
    length -= 65;
    if (length == 0 || length > 0x8000)
      break;
  }
  return 0;
}

u8 ReadHuffman(State& s, const u8*& f)
{
  u16 length = u16(f[0] << 8 | f[1]);
  f += 2;
  length -= 2;
  for (;;)
  {
    const u8 i = *f++;
    const u8 index = u8(((i & 15) << 1) + (i >> 4)) & 3;
    const u8* counts = f;
    u16 n = 0;
    for (int k = 0; k < 16; ++k)
      n += *f++;
    BuildHuff(s.huff[index], counts, f);
    f += n;
    s.valid_huff |= 1u << index;
    length -= 17 + n;
    if (length == 0 || length > 0x8000)
      break;
  }
  return 0;
}

u8 ReadFrame(State& s, const u8*& f)
{
  f += 2;
  if (*f++ != 8)
    return 10;
  s.h = u16(f[0] << 8 | f[1]);
  s.w = u16(f[2] << 8 | f[3]);
  f += 4;
  if (*f++ != 3)
    return 12;
  for (int i = 0; i < 3; ++i)
  {
    ++f;
    const u8 samp = *f++;
    if ((i == 0 && samp != 0x22) || (i > 0 && samp != 0x11))
      return 19;
    s.comp[i].q = *f++ & 3;
  }
  return 0;
}

u8 ReadScan(State& s, const u8*& f)
{
  f += 2;
  if (*f++ != 3)
    return 12;
  for (int i = 0; i < 3; ++i)
  {
    ++f;
    const u8 t = *f++;
    s.comp[i].dc = (t >> 4) & 1;
    s.comp[i].ac = t & 1;
    if (!(s.valid_huff & (1u << (t >> 4))) || !(s.valid_huff & (1u << ((t & 15) + 1))))
      return 15;
    s.comp[i].pred = 0;
  }
  f += 3;
  return 0;
}

// Liefert den Rückgabewert von THPVideoDecode
// copies: im Prüfmodus in diese Puffer statt in den Spielspeicher
s32 DecodeFrame(PowerPC::PowerPCState& ppc, Memory::MemoryManager& memory, u32 file, u32 ty, u32 tu,
                u32 tv, std::vector<u8>* copies = nullptr, size_t* groesse = nullptr)
{
  if (!file)
    return 25;
  if (!ty || !tu || !tv)
    return 27;
  const std::span<u8> in = memory.GetSpanForAddress(file);
  if (in.empty())
    return 3;
  const u8* f = in.data();
  const u8* const end = in.data() + in.size();
  static State s;
  s.valid_huff = 0;
  s.rst = false;
  for (bool done = false; !done;)
  {
    if (f + 4 > end || *f++ != 0xFF)
      return 3;
    while (*f == 0xFF)
      ++f;
    const u8 m = *f++;
    u8 st = 0;
    if (m == 0xC4)
      st = ReadHuffman(s, f);
    else if (m == 0xC0)
      st = ReadFrame(s, f);
    else if (m == 0xDD)
    {
      s.rst = true;
      s.nmcu = s.currmcu = u16(f[2] << 8 | f[3]);
      f += 4;
    }
    else if (m == 0xDB)
      st = ReadQuant(s, f);
    else if (m == 0xDA)
    {
      st = ReadScan(s, f);
      done = true;
    }
    else if (m == 0xD8)
    {
    }
    else if ((m >= 0xE0 && m <= 0xEF) || m == 0xFE)
      f += f[0] << 8 | f[1];
    else
      return 11;
    if (st)
      return st;
  }

  const u32 w = s.w, h = s.h, mcus = (w + 15) / 16, rows = (h + 15) / 16;
  const size_t ny = size_t(w) * rows * 16, nc = size_t(w / 2) * rows * 8;
  if (groesse)
    groesse[0] = ny, groesse[1] = nc, groesse[2] = nc;
  if (copies)
    copies[0].assign(ny, 0), copies[1].assign(nc, 0), copies[2].assign(nc, 0);
  u8* const oy = copies ? copies[0].data() : memory.GetPointerForRange(ty, ny);
  u8* const ou = copies ? copies[1].data() : memory.GetPointerForRange(tu, nc);
  u8* const ov = copies ? copies[2].data() : memory.GetPointerForRange(tv, nc);
  if (!oy || !ou || !ov)
    return 27;

  s.bits = Bits{in.data(), end, u64(f - in.data()) * 8};
  alignas(8) s16 blk[6][64];
  for (u32 row = 0; row < rows; ++row)
  {
    u8* const by = oy + size_t(row) * 16 * w;
    u8* const bu = ou + size_t(row) * 8 * (w / 2);
    u8* const bv = ov + size_t(row) * 8 * (w / 2);
    for (u32 cl = 0; cl < mcus; ++cl)
    {
      for (int i = 0; i < 4; ++i)
        DecodeBlock(s, s.comp[0], blk[i]);
      DecodeBlock(s, s.comp[1], blk[4]);
      DecodeBlock(s, s.comp[2], blk[5]);
      const u8* const b = reinterpret_cast<const u8*>(blk);
      const u8* const qy = reinterpret_cast<const u8*>(s.quant[s.comp[0].q]);
      const u32 x = cl * 16;
      IdctNoYPos(ppc, b + 0 * 128, qy, x, by, w);
      IdctNoYPos(ppc, b + 1 * 128, qy, x + 8, by, w);
      IdctY8(ppc, b + 2 * 128, qy, x, by, w);
      IdctY8(ppc, b + 3 * 128, qy, x + 8, by, w);
      IdctNoYPos(ppc, b + 4 * 128, reinterpret_cast<const u8*>(s.quant[s.comp[1].q]), x / 2, bu, w / 2);
      IdctNoYPos(ppc, b + 5 * 128, reinterpret_cast<const u8*>(s.quant[s.comp[2].q]), x / 2, bv, w / 2);
      if (s.rst && --s.currmcu == 0)
      {
        s.currmcu = s.nmcu;
        s.bits.pos = (s.bits.pos + 7) & ~u64(7);
        s.comp[0].pred = s.comp[1].pred = s.comp[2].pred = 0;
      }
    }
  }
  return 0;
}

int s_mode = -1;  // 0 aus, 1 ersetzen, 2 prüfen, 3 Standbild

// Standbild: die ersten Bilder eines Videos dekodieren, bis eins nicht mehr dunkel ist, dann dieses
// in alle Ausgabepuffer des Videos kopieren statt weiter zu dekodieren
struct Stand
{
  u32 groesse = 0;  // Breite << 16 | Höhe
  bool fest = false;
  u32 bilder = 0;
  u64 zuletzt = 0;
  std::vector<u8> v[3];
  std::vector<u32> puffer;     // gesehene Y-Puffer des Videos
  std::vector<u32> geschrieben;  // Y-Puffer, die das Standbild schon haben
};
std::vector<Stand> s_staende;

// Bildgröße aus dem Kopf (SOF0), ohne zu dekodieren
u32 Groesse(std::span<const u8> in)
{
  for (size_t i = 0; i + 9 < in.size() && i < 4096; ++i)
    if (in[i] == 0xFF && in[i + 1] == 0xC0)
      return u32(in[i + 7] << 8 | in[i + 8]) << 16 | u32(in[i + 5] << 8 | in[i + 6]);
  return 0;
}

bool Enthaelt(const std::vector<u32>& v, u32 x)
{
  return std::find(v.begin(), v.end(), x) != v.end();
}

s32 Standbild(Core::System& system, PowerPC::PowerPCState& ppc, Memory::MemoryManager& memory, u32 file, u32 ty,
              u32 tu, u32 tv)
{
  // je Bildgröße ein Video (im Hauptmenü laufen zwei abwechselnd)
  const u32 groesse = Groesse(memory.GetSpanForAddress(file));
  const u64 jetzt = system.GetCoreTiming().GetTicks();
  const u64 halbe_sek = system.GetSystemTimers().GetTicksPerSecond() / 2;
  auto it = std::find_if(s_staende.begin(), s_staende.end(), [&](const Stand& x) { return x.groesse == groesse; });
  if (it == s_staende.end())
  {
    s_staende.push_back(Stand{groesse});
    it = s_staende.end() - 1;
  }
  Stand& st = *it;
  // neues Video gleicher Größe: Pause beim Abspielen
  if (jetzt - st.zuletzt > halbe_sek)
    st = Stand{groesse};
  st.zuletzt = jetzt;
  if (!Enthaelt(st.puffer, ty))
    st.puffer.push_back(ty);
  const u32 ziele[3] = {ty, tu, tv};
  if (st.fest)
  {
    if (!Enthaelt(st.geschrieben, ty))
    {
      for (int i = 0; i < 3; ++i)
        if (u8* p = memory.GetPointerForRange(ziele[i], st.v[i].size()))
          std::memcpy(p, st.v[i].data(), st.v[i].size());
      st.geschrieben.push_back(ty);
    }
    return 0;
  }
  size_t n[3] = {};
  const s32 r = DecodeFrame(ppc, memory, file, ty, tu, tv, nullptr, n);
  if (r != 0)
    return r;
  const u8* y = memory.GetPointerForRange(ty, n[0]);
  u64 summe = 0;
  for (size_t i = 0; i < n[0]; i += 61)
    summe += y[i];
  if (++st.bilder >= 60 || summe / std::max<size_t>(1, n[0] / 61) > 40)
  {
    for (int i = 0; i < 3; ++i)
    {
      const u8* p = memory.GetPointerForRange(ziele[i], n[i]);
      st.v[i].assign(p, p + n[i]);
    }
    st.fest = true;
    st.geschrieben.push_back(ty);
    std::fprintf(stderr, "THP-Standbild %ux%u nach %u Bildern\n", groesse >> 16, groesse & 0xFFFF, st.bilder);
  }
  return 0;
}

// Prüfmodus: eigenes Ergebnis merken und beim nächsten Aufruf mit dem des Spiels vergleichen
struct Pending
{
  u32 t[3] = {};
  std::vector<u8> v[3];
} s_pending;
u64 s_frames = 0, s_bad_frames = 0, s_bad_px = 0, s_maxdiff = 0;

void Compare(Memory::MemoryManager& memory)
{
  if (!s_pending.t[0])
    return;
  u64 bad = 0, maxd = 0;
  auto cmp = [&](u32 addr, const std::vector<u8>& mine) {
    const u8* p = memory.GetPointerForRange(addr, mine.size());
    for (size_t i = 0; p && i < mine.size(); ++i)
      if (p[i] != mine[i])
      {
        ++bad;
        maxd = std::max<u64>(maxd, u64(std::abs(int(p[i]) - int(mine[i]))));
      }
  };
  for (int i = 0; i < 3; ++i)
    cmp(s_pending.t[i], s_pending.v[i]);
  static int dumps = 0;
  if (bad > 1000 && dumps < 3 && std::getenv("WIIRECOMP_THP_DUMP"))
  {
    const std::string base = std::string(std::getenv("WIIRECOMP_THP_DUMP")) + std::to_string(dumps++);
    const auto& y = s_pending.v[0];
    if (FILE* f = std::fopen((base + "-nativ.bin").c_str(), "wb"))
      std::fwrite(y.data(), 1, y.size(), f), std::fclose(f);
    if (FILE* f = std::fopen((base + "-spiel.bin").c_str(), "wb"))
      std::fwrite(memory.GetPointerForRange(s_pending.t[0], y.size()), 1, y.size(), f), std::fclose(f);
    std::fprintf(stderr, "THP-Abzug %s: %zu Bytes, %llu abweichend\n", base.c_str(), y.size(),
                 (unsigned long long)bad);
  }
  ++s_frames;
  if (bad)
    ++s_bad_frames, s_bad_px += bad, s_maxdiff = std::max(s_maxdiff, maxd);
  if (s_frames % 60 == 0 || (bad && s_bad_frames <= 5))
    std::fprintf(stderr, "THP-Prüfung: %llu Bilder, %llu abweichend, %llu Werte, max. Abstand %llu\n",
                 (unsigned long long)s_frames, (unsigned long long)s_bad_frames,
                 (unsigned long long)s_bad_px, (unsigned long long)s_maxdiff);
}
}  // namespace

void HLE_VideoDecode(const Core::CPUThreadGuard& guard)
{
  auto& system = guard.GetSystem();
  auto& ppc = system.GetPPCState();
  auto& memory = system.GetMemory();
  const u32 file = ppc.gpr[3], ty = ppc.gpr[4], tu = ppc.gpr[5], tv = ppc.gpr[6];
  if (s_mode == 2)
  {
    Compare(memory);
    // in eigene Puffer dekodieren, danach läuft das Original in die Puffer des Spiels
    const u32 save_fpscr = ppc.fpscr.Hex;
    if (DecodeFrame(ppc, memory, file, ty, tu, tv, s_pending.v) == 0)
      s_pending.t[0] = ty, s_pending.t[1] = tu, s_pending.t[2] = tv;
    else
      s_pending.t[0] = 0;
    ppc.fpscr.Hex = save_fpscr;
    return;  // Start-Haken: Original läuft weiter
  }
  static const bool log = std::getenv("WIIRECOMP_THP_LOG") != nullptr;
  if (log)
  {
    const u8* f = memory.GetPointerForRange(file, 1);
    const u32 g = Groesse(memory.GetSpanForAddress(file));
    std::fprintf(stderr, "THP-Aufruf datei %08x y %08x u %08x v %08x lr %08x kopf %02x%02x%02x%02x %ux%u\n", file, ty,
                 tu, tv, LR(ppc), f[0], f[1], f[2], f[3], g >> 16, g & 0xFFFF);
  }
  ppc.gpr[3] = u32(s_mode == 3 ? Standbild(system, ppc, memory, file, ty, tu, tv) :
                                  DecodeFrame(ppc, memory, file, ty, tu, tv));
  ppc.npc = LR(ppc);
}

void HLE_VideoDecodeCheck(const Core::CPUThreadGuard& guard)
{
  HLE_VideoDecode(guard);
}

void Patch(Core::System& system)
{
  if (s_mode < 0)
  {
    const char* env = std::getenv("WIIRECOMP_THP");
    s_mode = !env                             ? 1 :
             env[0] == '0'                    ? 0 :
             std::strcmp(env, "pruef") == 0   ? 2 :
             std::strcmp(env, "stand") == 0   ? 3 :
                                                1;
  }
  if (s_mode == 0)
    return;
  auto& memory = system.GetMemory();
  const std::span<u8> ram = memory.GetSpanForAddress(0x80000000);
  if (ram.size() < 0x10000)
    return;
  const u32 n = u32(ram.size() / 4);
  auto word = [&](u32 i) { return Common::swap32(ram.data() + 4 * i); };
  auto start_of = [&](u32 i) -> u32 {
    // Funktionsanfang: stwu r1,-x(r1)
    for (u32 k = 0; k < 2048 && i > 0; ++k, --i)
      if ((word(i) & 0xFFFF0000u) == 0x94210000u && (word(i) & 0x8000u))
        return i;
    return 0;
  };
  // __THPDecompressYUV: setzt GQR6 = 0x3D043D04 (li r3,0x3D04; oris r3,r3,0x3D04)
  for (u32 i = 0; i + 1 < n; ++i)
  {
    if (word(i) != 0x38603D04u || word(i + 1) != 0x64633D04u)
      continue;
    const u32 yuv = start_of(i);
    if (!yuv)
      continue;
    // einziger Aufrufer davon ist THPVideoDecode
    u32 caller = 0, calls = 0;
    for (u32 k = 0; k < n; ++k)
    {
      const u32 wd = word(k);
      if ((wd & 0xFC000003u) != 0x48000001u)
        continue;
      const s32 off = s32(wd << 6) >> 6 & ~3;
      if (u32(s32(k * 4) + off) == yuv * 4)
        caller = k, ++calls;
    }
    if (calls != 1)
      continue;
    const u32 fn = start_of(caller);
    if (!fn)
      continue;
    const u32 addr = 0x80000000u + fn * 4;
    HLE::Patch(system, addr, s_mode == 2 ? "THPVideoDecodeCheck" : "THPVideoDecode");
    std::fprintf(stderr, "WiiRecomp: THPVideoDecode bei %08x %s\n", addr,
                 s_mode == 2 ? "(Prüfung)" : s_mode == 3 ? "(Standbild)" : "nativ");
    return;
  }
}
}  // namespace WiiRecomp::THP
