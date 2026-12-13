// WeeComp: Mii-Kopf aus der Mii-Ressource eines Spiels zeichnen (Vorschau im Mii-Editor).
// Software-Rasterer nach RVLFaceLib (RFLiInitCharModelRes, RFLiSetFaceParts, RFLDrawOpa/XluCore);
// Prototyp in werkzeuge/mii/kopf.py.
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Rohwerte wie in RFLCharData
struct MiiWerte
{
  int faceline_type = 0, faceline_color = 0, faceline_texture = 0;
  int hair_type = 33, hair_color = 1, hair_flip = 0;
  int eyebrow_type = 6, eyebrow_color = 1, eyebrow_scale = 4, eyebrow_rotate = 6, eyebrow_x = 2,
      eyebrow_y = 10;
  int eye_type = 2, eye_color = 0, eye_scale = 4, eye_rotate = 4, eye_x = 2, eye_y = 12;
  int nose_type = 1, nose_scale = 4, nose_y = 9;
  int mouth_type = 23, mouth_color = 0, mouth_scale = 4, mouth_y = 13;
  int glass_type = 0, glass_color = 0, glass_scale = 4, glass_y = 10;
  int mustache = 0, beard_type = 0, beard_color = 0, beard_scale = 4, beard_y = 10;
  int mole_type = 0, mole_scale = 4, mole_x = 2, mole_y = 20;
  int fav_color = 0;
};

// RFLRes01.arc (U8-Archiv) oder RFL_Res.dat
class MiiRessource
{
public:
  explicit MiiRessource(std::vector<uint8_t> daten);
  bool Gueltig() const { return groesse_ > 0x60; }
  std::pair<const uint8_t*, size_t> Datei(int archiv, int index) const;

private:
  std::vector<uint8_t> d_;
  size_t start_ = 0, groesse_ = 0;
};

// Kopf als RGBA, vormultipliziertes Alpha, groesse × groesse (durchsichtiger Hintergrund).
// zoom/mitte_y: Ausschnitt (1, 32 = ganzer Kopf mit jeder Frisur)
std::vector<uint8_t> MiiKopfZeichnen(const MiiRessource& res, const MiiWerte& w, int groesse,
                                     float zoom = 1.0f, float mitte_y = 32.0f);

enum MiiFarbtabelle
{
  MII_HAUT,
  MII_HAAR,
  MII_AUGE,
  MII_MUND,
  MII_BRILLE,
  MII_LIEBLING,
};
// Anzeigefarbe eines Farbwerts (für Farbregler im Editor)
void MiiFarbe(MiiFarbtabelle tabelle, int index, uint8_t rgb[3]);
