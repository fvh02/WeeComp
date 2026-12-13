// Prüft MiiBild.cpp auf dem Server: kopf_test <RFLRes01.arc> <aus.rgba> [feld=wert ...] → 256×256 RGBA
#include "../../tvos/app/MiiBild.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
int main(int argc, char** argv)
{
  std::ifstream f(argv[1], std::ios::binary);
  MiiRessource res(std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}));
  assert(res.Gueltig());
  MiiWerte w;
  float zoom = 1, mitte = 32;
  for (int i = 3; i < argc; ++i)
  {
    std::string a = argv[i];
    auto k = a.substr(0, a.find('=')); int v = std::stoi(a.substr(a.find('=') + 1));
#define F(x) if (k == #x) w.x = v;
    F(hair_type) F(hair_color) F(faceline_color) F(faceline_type) F(glass_type) F(glass_color) F(beard_type)
    F(beard_color) F(mustache) F(eye_type) F(eye_color) F(mouth_type) F(mouth_color) F(nose_type) F(mole_type)
    F(fav_color) F(faceline_texture) F(hair_flip)
    if (k == "zoom") zoom = std::stof(a.substr(a.find('=') + 1));
    if (k == "mitte") mitte = std::stof(a.substr(a.find('=') + 1));
  }
  auto px = MiiKopfZeichnen(res, w, 256, zoom, mitte);
  assert(px.size() == 256 * 256 * 4);
  // Kein Inhalt außerhalb der Ränder abgeschnitten: Ecke durchsichtig, Mitte deckend
  if (zoom == 1)
    assert(px[3] == 0 && px[(128 * 256 + 128) * 4 + 3] == 255);
  std::ofstream(argv[2], std::ios::binary).write((const char*)px.data(), px.size());
}
