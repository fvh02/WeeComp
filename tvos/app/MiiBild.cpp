// WeeComp: Mii-Kopf zeichnen – siehe MiiBild.h und werkzeuge/mii/{gesicht,kopf}.py
#include "MiiBild.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>

namespace
{
enum Archiv
{
  BEARD, EYE, EYEBROW, FACELINE, FACETEX, FOREHEAD, GLASS, GLASSTEX, HAIR,
  MASK, MOLE, MOUTH, MUSTACHE, NOSE, NLINE, NLINETEX, CAP, CAPTEX
};

using Farbe = std::array<float, 3>;
using Datei = std::pair<const uint8_t*, size_t>;

uint8_t B(Datei f, size_t i) { return i < f.second ? f.first[i] : 0; }
uint16_t U16(Datei f, size_t i) { return uint16_t(B(f, i) << 8 | B(f, i + 1)); }
uint32_t U32(Datei f, size_t i) { return uint32_t(U16(f, i)) << 16 | U16(f, i + 2); }
float F32(Datei f, size_t i)
{
  const uint32_t v = U32(f, i);
  float r;
  std::memcpy(&r, &v, 4);
  return std::isfinite(r) ? r : 0.0f;
}

constexpr float TEX_SCALE_X = 0.88961464f, TEX_SCALE_Y = 0.9276675f;
constexpr int EYE_ROT_OFFSET[48] = {29, 28, 28, 28, 29, 28, 28, 28, 29, 28, 28, 28, 28, 29, 29, 28,
                                    28, 28, 29, 29, 28, 29, 28, 29, 29, 28, 29, 28, 28, 29, 28, 28,
                                    28, 29, 29, 29, 28, 28, 29, 29, 29, 28, 28, 29, 29, 29, 29, 29};
constexpr int EYEBROW_ROT_OFFSET[24] = {26, 26, 27, 25, 26, 25, 26, 25, 28, 25, 26, 24,
                                        27, 27, 26, 26, 25, 25, 26, 26, 27, 26, 25, 27};
constexpr int MOLE_COLOR[3] = {18, 15, 15};
constexpr int EYE_COLOR1[6][3] = {{0, 0, 0},     {124, 128, 128}, {112, 80, 64},
                                  {112, 110, 64}, {88, 104, 184}, {72, 128, 104}};
constexpr int HAIR_COLOR[8][3] = {{30, 26, 24},   {56, 32, 21},   {85, 38, 23},  {112, 64, 36},
                                  {114, 114, 120}, {73, 54, 26}, {122, 89, 40}, {193, 159, 100}};
constexpr int MOUTH_COLOR0[3][3] = {{190, 78, 38}, {216, 48, 40}, {207, 68, 71}};
constexpr int MOUTH_COLOR1[3][3] = {{113, 42, 4}, {120, 21, 16}, {126, 37, 40}};
constexpr int FACELINE_COLOR[6][3] = {{240, 216, 196}, {255, 188, 128}, {216, 136, 80},
                                      {255, 176, 144}, {152, 80, 48},   {82, 46, 28}};
constexpr int GLASS_COLOR[6][3] = {{16, 16, 16},  {96, 56, 16}, {152, 24, 16},
                                   {32, 48, 96}, {144, 88, 0},  {96, 88, 80}};
constexpr int FAV_COLOR[12][3] = {{184, 64, 48}, {240, 120, 40}, {248, 216, 32}, {128, 200, 40},
                                  {0, 116, 40},  {32, 72, 152},  {64, 160, 216}, {232, 96, 120},
                                  {112, 44, 168}, {72, 56, 24},  {224, 224, 224}, {24, 24, 20}};

template <size_t N>
Farbe Tabelle(const int (&t)[N][3], int i)
{
  const auto& c = t[std::clamp(i, 0, int(N) - 1)];
  return {c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f};
}

// ---------------------------------------------------------------------------------------------
// Texturen (GX-Formate)

struct Textur
{
  int w = 0, h = 0, wrap_s = 0, wrap_t = 0;
  std::vector<std::array<float, 4>> px;  // r, g, b, a (nicht vormultipliziert)
};

Textur TexturLesen(Datei f)
{
  Textur t;
  if (f.second < 0x20)
    return t;
  const int fmt = B(f, 0);
  const int w = U16(f, 2), h = U16(f, 4);
  int bw, bh;
  switch (fmt)
  {
  case 0: bw = 8, bh = 8; break;  // I4
  case 1: bw = 8, bh = 4; break;  // I8
  case 2: bw = 8, bh = 4; break;  // IA4
  case 3: bw = 4, bh = 4; break;  // IA8
  case 5: bw = 4, bh = 4; break;  // RGB5A3
  default: return t;
  }
  if (w <= 0 || h <= 0 || w > 1024 || h > 1024)
    return t;
  t.w = w, t.h = h, t.wrap_s = B(f, 6), t.wrap_t = B(f, 7);
  t.px.assign(size_t(w) * h, {0, 0, 0, 0});
  const size_t bild = U32(f, 0x1C);
  size_t pos = 0;
  for (int by = 0; by < h; by += bh)
    for (int bx = 0; bx < w; bx += bw)
      for (int y = by; y < by + bh; ++y)
        for (int x = bx; x < bx + bw; ++x)
        {
          std::array<float, 4> p;
          if (fmt == 0)
          {
            const int b = B(f, bild + pos / 2);
            const float v = ((pos % 2 == 0) ? (b >> 4) : (b & 15)) / 15.0f;
            p = {v, v, v, v};
            pos += 1;
          }
          else if (fmt == 1)
          {
            const float v = B(f, bild + pos) / 255.0f;
            p = {v, v, v, v};
            pos += 1;
          }
          else if (fmt == 2)
          {
            const int b = B(f, bild + pos);
            const float i = (b & 15) / 15.0f;
            p = {i, i, i, (b >> 4) / 15.0f};
            pos += 1;
          }
          else if (fmt == 3)
          {
            const float i = B(f, bild + pos + 1) / 255.0f;
            p = {i, i, i, B(f, bild + pos) / 255.0f};
            pos += 2;
          }
          else
          {
            const int v = U16(f, bild + pos);
            pos += 2;
            if (v & 0x8000)
              p = {((v >> 10) & 31) / 31.0f, ((v >> 5) & 31) / 31.0f, (v & 31) / 31.0f, 1.0f};
            else
              p = {((v >> 8) & 15) / 15.0f, ((v >> 4) & 15) / 15.0f, (v & 15) / 15.0f,
                   ((v >> 12) & 7) / 7.0f};
          }
          if (x < w && y < h)
            t.px[size_t(y) * w + x] = p;
        }
  return t;
}

float Wickeln(float v, int modus)
{
  if (modus == 1)
    return v - std::floor(v);
  if (modus == 2)
  {
    v = v - 2.0f * std::floor(v / 2.0f);
    return v > 1.0f ? 2.0f - v : v;
  }
  return v;
}

int WickelnPx(int v, int n, int modus)
{
  if (modus == 1)
    return ((v % n) + n) % n;
  if (modus == 2)
  {
    v = ((v % (2 * n)) + 2 * n) % (2 * n);
    return v >= n ? 2 * n - 1 - v : v;
  }
  return std::clamp(v, 0, n - 1);
}

// Bilinear wie die GX-Filterung; über vormultiplizierte Werte, damit durchsichtige Ränder nicht dunkeln
std::array<float, 4> Probe(const Textur& t, float s, float u)
{
  if (!t.w)
    return {0, 0, 0, 0};
  s = Wickeln(s, t.wrap_s), u = Wickeln(u, t.wrap_t);
  const float fx = s * t.w - 0.5f, fy = u * t.h - 0.5f;
  const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
  const float ax = fx - x0, ay = fy - y0;
  float r[4] = {0, 0, 0, 0};
  for (int k = 0; k < 4; ++k)
  {
    const int x = WickelnPx(x0 + (k & 1), t.w, t.wrap_s), y = WickelnPx(y0 + (k >> 1), t.h, t.wrap_t);
    const float g = ((k & 1) ? ax : 1 - ax) * ((k >> 1) ? ay : 1 - ay);
    const auto& p = t.px[size_t(y) * t.w + x];
    for (int c = 0; c < 3; ++c)
      r[c] += p[c] * p[3] * g;
    r[3] += p[3] * g;
  }
  if (r[3] <= 0)
    return {0, 0, 0, 0};
  return {r[0] / r[3], r[1] / r[3], r[2] / r[3], r[3]};
}

// ---------------------------------------------------------------------------------------------
// Gesichtsmaske (RFLiSetFaceParts + RFLiCapture)

Textur MaskeZeichnen(const MiiRessource& res, const MiiWerte& i)
{
  constexpr int N = 256;
  std::vector<std::array<float, 4>> bild(N * N, {0, 0, 0, 0});  // vormultipliziert
  const Textur t_eye = TexturLesen(res.Datei(EYE, i.eye_type));
  const Textur t_brow = TexturLesen(res.Datei(EYEBROW, i.eyebrow_type));
  const Textur t_mouth = TexturLesen(res.Datei(MOUTH, i.mouth_type));
  const Textur t_must = TexturLesen(res.Datei(MUSTACHE, i.mustache));
  const Textur t_mole = TexturLesen(res.Datei(MOLE, i.mole_type));

  const float u = N / 64.0f;
  auto dim = [](int s) { return 1.0f + 0.4f * s; };
  auto ang = [](int r) { return (360.0f / 32.0f) * (((r % 32) + 32) % 32); };
  const float eye_x = TEX_SCALE_X * i.eye_x;
  const float eye_y = 18.451525f + 1.16f * TEX_SCALE_Y * i.eye_y;
  const float eye_w = 342 / 64.0f * dim(i.eye_scale), eye_h = 288 / 64.0f * dim(i.eye_scale);
  const float eye_a = ang(i.eye_rotate + EYE_ROT_OFFSET[std::clamp(i.eye_type, 0, 47)]);
  const float br_x = TEX_SCALE_X * i.eyebrow_x;
  const float br_y = 16.549807f + 1.16f * TEX_SCALE_Y * i.eyebrow_y;
  const float br_w = 324 / 64.0f * dim(i.eyebrow_scale), br_h = 288 / 64.0f * dim(i.eyebrow_scale);
  const float br_a = ang(i.eyebrow_rotate + EYEBROW_ROT_OFFSET[std::clamp(i.eyebrow_type, 0, 23)]);
  const float mo_y = 29.25885f + 1.16f * TEX_SCALE_Y * i.mouth_y;
  const float mo_w = 396 / 64.0f * dim(i.mouth_scale), mo_h = 288 / 64.0f * dim(i.mouth_scale);
  const float mu_y = 31.763554f + 1.16f * TEX_SCALE_Y * i.beard_y;
  const float mu_w = 288 / 64.0f * dim(i.beard_scale), mu_h = 576 / 64.0f * dim(i.beard_scale);
  const float ml_x = 17.766165f + 2.0f * TEX_SCALE_X * i.mole_x;
  const float ml_y = 17.95986f + 1.16f * TEX_SCALE_Y * i.mole_y;
  const float ml_w = dim(i.mole_scale);

  enum Teil { MUST, MUND, BRAUE, AUGE, MAL };
  struct Stueck
  {
    Teil teil;
    float x, y, w, h, winkel;
    char ursprung;
  };
  // Reihenfolge wie RFLiCapture; spätere Teile liegen unter früheren
  const Stueck stuecke[] = {
      {MUST, 32 * u, mu_y * u, mu_w * u, mu_h * u, 0, 'R'},
      {MUST, 32 * u, mu_y * u, mu_w * u, mu_h * u, 0, 'L'},
      {MUND, 32 * u, mo_y * u, mo_w * u, mo_h * u, 0, 'C'},
      {BRAUE, u * (32 - br_x), br_y * u, br_w * u, br_h * u, br_a, 'R'},
      {BRAUE, u * (32 + br_x), br_y * u, br_w * u, br_h * u, 360 - br_a, 'L'},
      {AUGE, u * (32 - eye_x), eye_y * u, eye_w * u, eye_h * u, eye_a, 'R'},
      {AUGE, u * (32 + eye_x), eye_y * u, eye_w * u, eye_h * u, 360 - eye_a, 'L'},
      {MAL, ml_x * u, ml_y * u, ml_w * u, ml_w * u, 0, 'C'},
  };

  const Farbe braue = Tabelle(HAIR_COLOR, i.eyebrow_color), bart = Tabelle(HAIR_COLOR, i.beard_color);
  const Farbe mal = {MOLE_COLOR[0] / 255.0f, MOLE_COLOR[1] / 255.0f, MOLE_COLOR[2] / 255.0f};
  const Farbe auge0 = i.eye_type == 9 ? Farbe{1.0f, 130 / 255.0f, 0} :
                      i.eye_type == 20 ? Farbe{0, 1.0f, 1.0f} : Farbe{0, 0, 0};
  const Farbe auge1 = Tabelle(EYE_COLOR1, i.eye_color);
  const Farbe mund0 = Tabelle(MOUTH_COLOR0, i.mouth_color), mund1 = Tabelle(MOUTH_COLOR1, i.mouth_color);

  for (const Stueck& s : stuecke)
  {
    if (s.teil == MAL && !i.mole_type)
      continue;
    const Textur& tex = s.teil == MUST ? t_must : s.teil == MUND ? t_mouth : s.teil == BRAUE ? t_brow :
                        s.teil == AUGE ? t_eye : t_mole;
    if (!tex.w || s.w <= 0 || s.h <= 0)
      continue;
    const float base = s.ursprung == 'C' ? -0.5f : s.ursprung == 'R' ? -1.0f : 0.0f;
    const float rad = s.winkel * float(M_PI) / 180.0f, cs = std::cos(rad), sn = std::sin(rad);
    float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f;
    for (auto [lx, ly] : {std::pair{base, -0.5f}, {base + 1, -0.5f}, {base + 1, 0.5f}, {base, 0.5f}})
    {
      const float px = lx * s.w, py = ly * s.h;
      const float ex = (cs * px - sn * py) * TEX_SCALE_X + s.x, ey = (sn * px + cs * py) * TEX_SCALE_Y + s.y;
      xmin = std::min(xmin, ex), xmax = std::max(xmax, ex), ymin = std::min(ymin, ey), ymax = std::max(ymax, ey);
    }
    const int x0 = std::max(0, int(xmin)), x1 = std::min(N - 1, int(xmax) + 1);
    const int y0 = std::max(0, int(ymin)), y1 = std::min(N - 1, int(ymax) + 1);
    for (int py = y0; py <= y1; ++py)
      for (int qx = x0; qx <= x1; ++qx)
      {
        const float ux = ((qx + 0.5f) - s.x) / TEX_SCALE_X, uy = ((py + 0.5f) - s.y) / TEX_SCALE_Y;
        const float lx = (cs * ux + sn * uy) / s.w, ly = (-sn * ux + cs * uy) / s.h;
        if (!(base <= lx && lx <= base + 1 && -0.5f <= ly && ly <= 0.5f))
          continue;
        float ss = lx - base;
        if (s.ursprung == 'L')
          ss = 1 - ss;
        const int tx = std::min(tex.w - 1, int(ss * tex.w)), ty = std::min(tex.h - 1, int((ly + 0.5f) * tex.h));
        const auto& p = tex.px[size_t(ty) * tex.w + tx];
        const float a = p[3];
        if (a <= 0)
          continue;
        Farbe rgb;
        for (int k = 0; k < 3; ++k)
        {
          switch (s.teil)
          {
          case AUGE: rgb[k] = std::min(1.0f, p[0] * auge0[k] + p[2] * auge1[k] + p[1]); break;
          case MUND: rgb[k] = std::min(1.0f, p[0] * mund0[k] + p[1] * mund1[k] + p[2]); break;
          case BRAUE: rgb[k] = braue[k]; break;
          case MUST: rgb[k] = bart[k]; break;
          case MAL: rgb[k] = mal[k]; break;
          }
        }
        auto& d = bild[size_t(py) * N + qx];
        const float frei = 1 - d[3];  // unter das Vorhandene legen
        for (int k = 0; k < 3; ++k)
          d[k] += rgb[k] * a * frei;
        d[3] += a * frei;
      }
  }
  Textur t;
  t.w = t.h = N;
  t.px.resize(bild.size());
  for (size_t k = 0; k < bild.size(); ++k)
  {
    const auto& p = bild[k];
    const float a = p[3];
    t.px[k] = a > 0 ? std::array<float, 4>{std::min(1.0f, p[0] / a), std::min(1.0f, p[1] / a),
                                          std::min(1.0f, p[2] / a), a} :
                      std::array<float, 4>{0, 0, 0, 0};
  }
  return t;
}

// ---------------------------------------------------------------------------------------------
// Formen

struct Vec
{
  float x, y, z;
};

struct Form
{
  std::vector<Vec> pos, nrm;
  std::vector<std::pair<float, float>> txc;
  struct Ecke
  {
    int p, n, t;
  };
  std::vector<std::array<Ecke, 3>> dreiecke;
  Vec anker[3] = {};
};

struct Transform
{
  float s;
  Vec t;
};

Form FormLesen(Datei d, bool mit_txc, const Transform* tr = nullptr, bool spiegeln = false)
{
  Form f;
  size_t p = 4;
  if (d.second >= 4 && !std::memcmp(d.first, "face", 4))
  {
    for (auto& a : f.anker)
      a = {F32(d, p), F32(d, p + 4), F32(d, p + 8)}, p += 12;
  }
  const int n = U16(d, p);
  if (!n || p >= d.second)
    return f;
  p += 2;
  for (int k = 0; k < n; ++k, p += 6)
  {
    int x = int16_t(U16(d, p)), y = int16_t(U16(d, p + 2)), z = int16_t(U16(d, p + 4));
    if (tr)
    {
      const int si = int(256 * tr->s), txi = int(256 * tr->t.x), tyi = int(256 * tr->t.y),
                tzi = int(256 * tr->t.z);
      x = txi + (((spiegeln ? -x : x) * si) >> 8);
      y = tyi + ((y * si) >> 8);
      z = tzi + ((z * si) >> 8);
    }
    else if (spiegeln)
    {
      x = -x;
    }
    f.pos.push_back({x / 256.0f, y / 256.0f, z / 256.0f});
  }
  const int m = U16(d, p);
  p += 2;
  for (int k = 0; k < m; ++k, p += 6)
  {
    const int x = int16_t(U16(d, p)), y = int16_t(U16(d, p + 2)), z = int16_t(U16(d, p + 4));
    f.nrm.push_back({(spiegeln ? -x : x) / 16384.0f, y / 16384.0f, z / 16384.0f});
  }
  if (mit_txc)
  {
    const int t = U16(d, p);
    p += 2;
    for (int k = 0; k < t; ++k, p += 4)
      f.txc.push_back({int16_t(U16(d, p)) / 8192.0f, int16_t(U16(d, p + 2)) / 8192.0f});
  }
  const int prims = B(d, p++);
  for (int q = 0; q < prims && p < d.second; ++q)
  {
    const int anzahl = B(d, p), art = B(d, p + 1);
    p += 2;
    std::vector<Form::Ecke> v;
    for (int k = 0; k < anzahl; ++k)
    {
      if (mit_txc)
        v.push_back({B(d, p), B(d, p + 1), B(d, p + 2)}), p += 3;
      else
        v.push_back({B(d, p), B(d, p + 1), -1}), p += 2;
    }
    const int nv = int(v.size());
    if (art == 0x90)
      for (int i = 0; i + 2 < nv; i += 3)
        f.dreiecke.push_back({v[i], v[i + 1], v[i + 2]});
    else if (art == 0x98)
      for (int i = 0; i + 2 < nv; ++i)
        f.dreiecke.push_back(i % 2 == 0 ? std::array{v[i], v[i + 1], v[i + 2]} :
                                          std::array{v[i + 1], v[i], v[i + 2]});
    else if (art == 0xA0)
      for (int i = 1; i + 1 < nv; ++i)
        f.dreiecke.push_back({v[0], v[i], v[i + 1]});
    else if (art == 0x80)
      for (int i = 0; i + 3 < nv; i += 4)
      {
        f.dreiecke.push_back({v[i], v[i + 1], v[i + 2]});
        f.dreiecke.push_back({v[i], v[i + 2], v[i + 3]});
      }
  }
  return f;
}

// ---------------------------------------------------------------------------------------------
// Rasterer

struct Attr
{
  float nx, ny, nz, s, t;
};

using Schatten = std::function<std::array<float, 4>(const Attr&)>;  // rgb, alpha

struct Leinwand
{
  int n;
  float mitte_y, massstab;
  std::vector<std::array<float, 4>> farbe;  // vormultipliziert
  std::vector<float> z;

  Leinwand(int groesse, float my, float ms)
      : n(groesse), mitte_y(my), massstab(ms), farbe(size_t(groesse) * groesse, {0, 0, 0, 0}),
        z(size_t(groesse) * groesse, -1e9f)
  {
  }

  Vec Proj(Vec p) const { return {n / 2.0f + p.x * massstab, n / 2.0f - (p.y - mitte_y) * massstab, p.z}; }

  void Dreieck(const Vec (&e)[3], const Attr (&at)[3], const Schatten& schatten, bool durchsichtig)
  {
    const Vec &a = e[0], &b = e[1], &c = e[2];
    const int x0 = std::max(0, int(std::min({a.x, b.x, c.x}))), x1 = std::min(n - 1, int(std::max({a.x, b.x, c.x})) + 1);
    const int y0 = std::max(0, int(std::min({a.y, b.y, c.y}))), y1 = std::min(n - 1, int(std::max({a.y, b.y, c.y})) + 1);
    const float flaeche = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(flaeche) < 1e-9f)
      return;
    for (int py = y0; py <= y1; ++py)
      for (int px = x0; px <= x1; ++px)
      {
        const float qx = px + 0.5f, qy = py + 0.5f;
        const float w0 = ((b.x - qx) * (c.y - qy) - (b.y - qy) * (c.x - qx)) / flaeche;
        const float w1 = ((c.x - qx) * (a.y - qy) - (c.y - qy) * (a.x - qx)) / flaeche;
        const float w2 = 1 - w0 - w1;
        if (w0 < 0 || w1 < 0 || w2 < 0)
          continue;
        const float tiefe = w0 * a.z + w1 * b.z + w2 * c.z;
        const size_t i = size_t(py) * n + px;
        if (tiefe < z[i] - (durchsichtig ? 0.05f : 0.0f))
          continue;
        const Attr m = {w0 * at[0].nx + w1 * at[1].nx + w2 * at[2].nx, w0 * at[0].ny + w1 * at[1].ny + w2 * at[2].ny,
                        w0 * at[0].nz + w1 * at[1].nz + w2 * at[2].nz, w0 * at[0].s + w1 * at[1].s + w2 * at[2].s,
                        w0 * at[0].t + w1 * at[1].t + w2 * at[2].t};
        const auto q = schatten(m);
        const float alpha = q[3];
        if (alpha <= 0)
          continue;
        auto& d = farbe[i];
        for (int k = 0; k < 3; ++k)
          d[k] = std::clamp(q[k], 0.0f, 1.0f) * alpha + d[k] * (1 - alpha);
        d[3] = alpha + d[3] * (1 - alpha);
        if (!durchsichtig)
          z[i] = tiefe;
      }
  }
};

float Licht(const Attr& a)
{
  const float l[3] = {0.25f, 0.45f, 0.86f};
  float lang = std::sqrt(a.nx * a.nx + a.ny * a.ny + a.nz * a.nz);
  if (lang == 0)
    lang = 1;
  const float d = std::max(0.0f, (a.nx * l[0] + a.ny * l[1] + a.nz * l[2]) / lang);
  return 0.45f + 0.6f * d;
}
}  // namespace

// ---------------------------------------------------------------------------------------------

MiiRessource::MiiRessource(std::vector<uint8_t> daten) : d_(std::move(daten))
{
  const ::Datei f{d_.data(), d_.size()};
  if (U32(f, 0) == 0x55AA382D)
  {
    // U8-Archiv: erste Datei ist RFL_Res.dat
    start_ = U32(f, 0x30);
    groesse_ = U32(f, 0x34);
  }
  else
  {
    start_ = 0;
    groesse_ = d_.size();
  }
  if (start_ > d_.size() || groesse_ > d_.size() - start_)
    groesse_ = 0;
}

std::pair<const uint8_t*, size_t> MiiRessource::Datei(int archiv, int index) const
{
  const ::Datei f{d_.data() + start_, groesse_};
  const size_t a = U32(f, size_t(archiv + 1) * 4);
  const int anzahl = U16(f, a);
  if (index < 0 || index >= anzahl)
    return {nullptr, 0};
  const size_t start = a + 8 + size_t(anzahl) * 4;
  const size_t von = start + U32(f, a + 4 + size_t(index) * 4), bis = start + U32(f, a + 8 + size_t(index) * 4);
  if (bis < von || bis > groesse_)
    return {nullptr, 0};
  return {f.first + von, bis - von};
}

void MiiFarbe(MiiFarbtabelle tabelle, int index, uint8_t rgb[3])
{
  Farbe f;
  switch (tabelle)
  {
  case MII_HAUT: f = Tabelle(FACELINE_COLOR, index); break;
  case MII_HAAR: f = Tabelle(HAIR_COLOR, index); break;
  case MII_AUGE: f = Tabelle(EYE_COLOR1, index); break;
  case MII_MUND: f = Tabelle(MOUTH_COLOR0, index); break;
  case MII_BRILLE: f = Tabelle(GLASS_COLOR, index); break;
  case MII_LIEBLING: f = Tabelle(FAV_COLOR, index); break;
  }
  for (int k = 0; k < 3; ++k)
    rgb[k] = uint8_t(f[k] * 255 + 0.5f);
}

std::vector<uint8_t> MiiKopfZeichnen(const MiiRessource& res, const MiiWerte& i, int groesse, float zoom,
                                     float mitte_y)
{
  constexpr int UEBER = 2;  // Überabtastung gegen Treppenkanten
  const Form face = FormLesen(res.Datei(FACELINE, i.faceline_type), true);
  const Vec nose_tr = face.anker[0], beard_tr = face.anker[1], hair_tr = face.anker[2];
  const Transform haar_t{1.0f, hair_tr}, bart_t{1.0f, beard_tr};
  const float nase_s = 0.4f + 0.175f * i.nose_scale;
  const Transform nase_t{nase_s, {nose_tr.x, nose_tr.y - 1.5f * (i.nose_y - 8), nose_tr.z}};

  enum Teil { BART, NASE, STIRN, HAAR, KAPPE, GESICHT, MASKE, NASENLINIE, BRILLE };
  std::vector<std::pair<Teil, Form>> teile;
  teile.push_back({BART, FormLesen(res.Datei(BEARD, i.beard_type), false, &bart_t)});
  teile.push_back({NASE, FormLesen(res.Datei(NOSE, i.nose_type), false, &nase_t)});
  teile.push_back({STIRN, FormLesen(res.Datei(FOREHEAD, i.hair_type), false, &haar_t, i.hair_flip)});
  teile.push_back({HAAR, FormLesen(res.Datei(HAIR, i.hair_type), false, &haar_t, i.hair_flip)});
  teile.push_back({KAPPE, FormLesen(res.Datei(CAP, i.hair_type), true, &haar_t, i.hair_flip)});
  teile.push_back({GESICHT, face});
  teile.push_back({MASKE, FormLesen(res.Datei(MASK, i.faceline_type), true)});
  teile.push_back({NASENLINIE, FormLesen(res.Datei(NLINE, i.nose_type), true, &nase_t)});
  if (i.glass_type)
  {
    const Transform glas_t{0.15f * i.glass_scale + 0.4f,
                           {nose_tr.x, 5.0f + nose_tr.y - 1.5f * (i.glass_y - 11), 2.0f + nose_tr.z}};
    teile.push_back({BRILLE, FormLesen(res.Datei(GLASS, 0), true, &glas_t)});
  }

  const Textur maske = MaskeZeichnen(res, i);
  const Textur facetex = TexturLesen(res.Datei(FACETEX, i.faceline_texture));
  const Textur captex = TexturLesen(res.Datei(CAPTEX, i.hair_type));
  const Textur nlinetex = TexturLesen(res.Datei(NLINETEX, i.nose_type));
  const Textur glastex = TexturLesen(res.Datei(GLASSTEX, i.glass_type));
  const Farbe haut = Tabelle(FACELINE_COLOR, i.faceline_color), haar = Tabelle(HAIR_COLOR, i.hair_color),
              bart = Tabelle(HAIR_COLOR, i.beard_color), fav = Tabelle(FAV_COLOR, i.fav_color),
              glas = Tabelle(GLASS_COLOR, i.glass_color);

  // Fester Bildausschnitt über alle Frisuren (y −18…82), damit die Vorschau beim Blättern nicht springt
  const int n = groesse * UEBER;
  Leinwand lw(n, mitte_y, 0.92f * n / 100.0f * zoom);

  auto opak = [](Farbe f) {
    return [f](const Attr& a) {
      const float l = Licht(a);
      return std::array<float, 4>{f[0] * l, f[1] * l, f[2] * l, 1.0f};
    };
  };
  for (const auto& [teil, form] : teile)
  {
    Schatten sch;
    switch (teil)
    {
    case BART: sch = opak(bart); break;
    case NASE:
    case STIRN: sch = opak(haut); break;
    case HAAR: sch = opak(haar); break;
    case KAPPE:
      sch = [&](const Attr& a) {
        const auto p = Probe(captex, a.s, a.t);
        const float l = Licht(a);
        return std::array<float, 4>{std::min(1.0f, fav[0] * (1 + p[0])) * l, std::min(1.0f, fav[1] * (1 + p[1])) * l,
                                    std::min(1.0f, fav[2] * (1 + p[2])) * l, 1.0f};
      };
      break;
    case GESICHT:
      sch = [&](const Attr& a) {
        const auto p = Probe(facetex, a.s, a.t);
        const float tc[3] = {p[0], p[3], p[2]}, ta = p[1];  // Swap-Tabelle R,A,B,G
        const float l = Licht(a);
        std::array<float, 4> r;
        for (int k = 0; k < 3; ++k)
          r[k] = (haut[k] * (1 - ta) + tc[k] * ta) * l;
        r[3] = 1.0f;
        return r;
      };
      break;
    case MASKE: sch = [&](const Attr& a) { return Probe(maske, a.s, a.t); }; break;
    case NASENLINIE:
      sch = [&](const Attr& a) { return std::array<float, 4>{0, 0, 0, Probe(nlinetex, a.s, a.t)[3]}; };
      break;
    case BRILLE:
      sch = [&](const Attr& a) {
        const auto p = Probe(glastex, a.s, a.t);
        return std::array<float, 4>{glas[0] * p[0], glas[1] * p[1], glas[2] * p[2], p[3]};
      };
      break;
    }
    const bool durchsichtig = teil == MASKE || teil == NASENLINIE || teil == BRILLE;
    for (const auto& tri : form.dreiecke)
    {
      Vec e[3];
      Attr at[3];
      bool ok = true;
      for (int k = 0; k < 3 && ok; ++k)
      {
        const auto& c = tri[k];
        if (c.p >= int(form.pos.size()))
        {
          ok = false;
          break;
        }
        const Vec nn = c.n < int(form.nrm.size()) ? form.nrm[c.n] : Vec{0, 0, 1};
        const auto tt = c.t >= 0 && c.t < int(form.txc.size()) ? form.txc[c.t] : std::pair{0.0f, 0.0f};
        e[k] = lw.Proj(form.pos[c.p]);
        at[k] = {nn.x, nn.y, nn.z, tt.first, tt.second};
      }
      if (ok)
        lw.Dreieck(e, at, sch, durchsichtig);
    }
  }

  // Herunterrechnen auf die Zielgröße
  std::vector<uint8_t> aus(size_t(groesse) * groesse * 4);
  for (int y = 0; y < groesse; ++y)
    for (int x = 0; x < groesse; ++x)
    {
      float s[4] = {0, 0, 0, 0};
      for (int dy = 0; dy < UEBER; ++dy)
        for (int dx = 0; dx < UEBER; ++dx)
        {
          const auto& p = lw.farbe[size_t(y * UEBER + dy) * n + x * UEBER + dx];
          for (int k = 0; k < 4; ++k)
            s[k] += p[k];
        }
      for (int k = 0; k < 4; ++k)
        aus[(size_t(y) * groesse + x) * 4 + k] = uint8_t(std::clamp(s[k] / (UEBER * UEBER), 0.0f, 1.0f) * 255 + 0.5f);
    }
  return aus;
}
