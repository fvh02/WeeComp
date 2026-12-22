// WeeComp: Miis auf dem Apple TV erstellen und bearbeiten.
// Die Miis stehen in der Mii-Datenbank der Wii (NAND /shared2/menu/FaceLib/RFL_DB.dat), die Spiele
// wie Mario Kart lesen. Format nach wiibrew.org (Mii data, RFL_DB.dat): 100 Plätze à 0x4A Byte nach
// „RNOD“, Mii-Parade ab 0x1D00 („RNHD“), CRC16 (CCITT, 0x1021, Start 0) über 0x1F1DE Byte am Ende.
// Sicherung der Plätze in NSUserDefaults (tvOS darf den Caches-Ordner leeren).

#import "Miis.h"
#include "MiiBild.h"

#include "DiscIO/DiscExtractor.h"
#include "DiscIO/Filesystem.h"
#include "DiscIO/Volume.h"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <cstring>
#include <ctime>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace
{
constexpr size_t MII_GROESSE = 0x4A;
constexpr size_t PLAETZE = 100;
constexpr size_t DB_GROESSE = 0x1F1E0;
constexpr size_t PARADE = 0x1D00;
constexpr size_t CRC_STELLE = 0x1F1DE;

// Feld in einem Big-Endian-Wort: erst deklariertes Feld = höchste Bits (PowerPC-Bitfelder)
struct Feld
{
  uint8_t offset, wortbits, start, breite;
};

uint32_t WortLesen(const uint8_t* d, Feld f)
{
  uint32_t w = 0;
  for (int i = 0; i < f.wortbits / 8; ++i)
    w = (w << 8) | d[f.offset + i];
  return (w >> (f.wortbits - f.start - f.breite)) & ((1u << f.breite) - 1);
}

void WortSchreiben(uint8_t* d, Feld f, uint32_t v)
{
  uint32_t w = 0;
  const int n = f.wortbits / 8;
  for (int i = 0; i < n; ++i)
    w = (w << 8) | d[f.offset + i];
  const int shift = f.wortbits - f.start - f.breite;
  const uint32_t maske = ((1u << f.breite) - 1) << shift;
  w = (w & ~maske) | ((v << shift) & maske);
  for (int i = n - 1; i >= 0; --i, w >>= 8)
    d[f.offset + i] = uint8_t(w);
}

// Einstellbare Eigenschaften: Abschnitt, Titel, Feld, Wertebereich, Namen der Werte (optional),
// Ziel in MiiWerte (Vorschau), Art des Reglers, Farbtabelle
enum class Art
{
  Wert,     // Regler
  Typ,      // Teil: Bilderauswahl
  Farbe,    // Farbfelder
  Auswahl,  // benannte Werte
};

struct Eigenschaft
{
  const char* abschnitt;
  const char* titel;
  Feld feld;
  int min, max;
  std::vector<const char*> namen;
  int MiiWerte::*ziel = nullptr;
  Art art = Art::Wert;
  MiiFarbtabelle farben = MII_HAAR;
};

const std::vector<Eigenschaft>& Eigenschaften()
{
  using W = MiiWerte;
  static const std::vector<Eigenschaft> e = {
      {"Head", "Face shape", {0x20, 16, 0, 3}, 0, 7, {}, &W::faceline_type, Art::Typ},
      {"Head", "Skin color", {0x20, 16, 3, 3}, 0, 5, {}, &W::faceline_color, Art::Farbe, MII_HAUT},
      {"Head", "Facial feature", {0x20, 16, 6, 4}, 0, 11, {}, &W::faceline_texture, Art::Typ},
      {"Hair", "Hairstyle", {0x22, 16, 0, 7}, 0, 71, {}, &W::hair_type, Art::Typ},
      {"Hair", "Hair color", {0x22, 16, 7, 3}, 0, 7, {}, &W::hair_color, Art::Farbe, MII_HAAR},
      {"Hair", "Parting", {0x22, 16, 10, 1}, 0, 1, {"Normal", "Flipped"}, &W::hair_flip, Art::Auswahl},
      {"Eyebrows", "Eyebrows", {0x24, 32, 0, 5}, 0, 23, {}, &W::eyebrow_type, Art::Typ},
      {"Eyebrows", "Color", {0x24, 32, 16, 3}, 0, 7, {}, &W::eyebrow_color, Art::Farbe, MII_HAAR},
      {"Eyebrows", "Size", {0x24, 32, 19, 4}, 0, 8, {}, &W::eyebrow_scale},
      {"Eyebrows", "Height", {0x24, 32, 23, 5}, 3, 18, {}, &W::eyebrow_y},
      {"Eyebrows", "Spacing", {0x24, 32, 28, 4}, 0, 12, {}, &W::eyebrow_x},
      {"Eyebrows", "Rotation", {0x24, 32, 6, 4}, 0, 11, {}, &W::eyebrow_rotate},
      {"Eyes", "Eyes", {0x28, 32, 0, 6}, 0, 47, {}, &W::eye_type, Art::Typ},
      {"Eyes", "Color", {0x28, 32, 16, 3}, 0, 5, {}, &W::eye_color, Art::Farbe, MII_AUGE},
      {"Eyes", "Size", {0x28, 32, 20, 3}, 0, 7, {}, &W::eye_scale},
      {"Eyes", "Height", {0x28, 32, 11, 5}, 0, 18, {}, &W::eye_y},
      {"Eyes", "Spacing", {0x28, 32, 23, 4}, 0, 12, {}, &W::eye_x},
      {"Eyes", "Rotation", {0x28, 32, 8, 3}, 0, 7, {}, &W::eye_rotate},
      {"Nose", "Nose", {0x2C, 16, 0, 4}, 0, 11, {}, &W::nose_type, Art::Typ},
      {"Nose", "Size", {0x2C, 16, 4, 4}, 0, 8, {}, &W::nose_scale},
      {"Nose", "Height", {0x2C, 16, 8, 5}, 0, 18, {}, &W::nose_y},
      {"Mouth", "Mouth", {0x2E, 16, 0, 5}, 0, 23, {}, &W::mouth_type, Art::Typ},
      {"Mouth", "Color", {0x2E, 16, 5, 2}, 0, 2, {}, &W::mouth_color, Art::Farbe, MII_MUND},
      {"Mouth", "Size", {0x2E, 16, 7, 4}, 0, 8, {}, &W::mouth_scale},
      {"Mouth", "Height", {0x2E, 16, 11, 5}, 0, 18, {}, &W::mouth_y},
      {"Glasses", "Glasses", {0x30, 16, 0, 4}, 0, 8, {}, &W::glass_type, Art::Typ},
      {"Glasses", "Color", {0x30, 16, 4, 3}, 0, 5, {}, &W::glass_color, Art::Farbe, MII_BRILLE},
      {"Glasses", "Size", {0x30, 16, 8, 3}, 0, 7, {}, &W::glass_scale},
      {"Glasses", "Height", {0x30, 16, 11, 5}, 0, 20, {}, &W::glass_y},
      {"Beard", "Mustache", {0x32, 16, 0, 2}, 0, 3, {}, &W::mustache, Art::Typ},
      {"Beard", "Beard", {0x32, 16, 2, 2}, 0, 3, {}, &W::beard_type, Art::Typ},
      {"Beard", "Color", {0x32, 16, 4, 3}, 0, 7, {}, &W::beard_color, Art::Farbe, MII_HAAR},
      {"Beard", "Size", {0x32, 16, 7, 4}, 0, 8, {}, &W::beard_scale},
      {"Beard", "Height", {0x32, 16, 11, 5}, 0, 16, {}, &W::beard_y},
      {"Mole", "Mole", {0x34, 16, 0, 1}, 0, 1, {"Off", "On"}, &W::mole_type, Art::Auswahl},
      {"Mole", "Size", {0x34, 16, 1, 4}, 0, 8, {}, &W::mole_scale},
      {"Mole", "Height", {0x34, 16, 5, 5}, 0, 30, {}, &W::mole_y},
      {"Mole", "Position", {0x34, 16, 10, 5}, 0, 16, {}, &W::mole_x},
      {"Profile", "Gender", {0x00, 16, 1, 1}, 0, 1, {"Male", "Female"}, nullptr, Art::Auswahl},
      {"Profile", "Favorite color", {0x00, 16, 11, 4}, 0, 11, {}, &W::fav_color, Art::Farbe, MII_LIEBLING},
      {"Profile", "Birth month", {0x00, 16, 2, 4}, 0, 12, {}},
      {"Profile", "Birthday", {0x00, 16, 6, 5}, 0, 31, {}},
      {"Profile", "Body height", {0x16, 8, 0, 8}, 0, 127, {}},
      {"Profile", "Weight", {0x17, 8, 0, 8}, 0, 127, {}},
  };
  return e;
}

MiiWerte WerteAus(const uint8_t* d)
{
  MiiWerte w;
  for (const auto& e : Eigenschaften())
    if (e.ziel)
      w.*e.ziel = int(WortLesen(d, e.feld));
  return w;
}

std::string WertText(const Eigenschaft& e, int v)
{
  const int i = v - e.min;
  if (i >= 0 && i < int(e.namen.size()))
    return e.namen[i];
  if (!e.namen.empty())
    return std::to_string(v);  // z. B. Brille 1–8 nach „Keine“
  const std::string t = e.titel;
  if (t == "Birth month" || t == "Birthday")
    return v ? std::to_string(v) : "–";
  if (t == "Size" || t == "Body height" || t == "Weight" || t == "Height" || t == "Spacing" || t == "Rotation" || t == "Position")
    return std::to_string(v);
  return std::to_string(v + 1);  // Typen und Farben ab 1 zählen
}

using MiiDaten = std::array<uint8_t, MII_GROESSE>;

NSString* NameLesen(const uint8_t* d, size_t off)
{
  unichar z[10];
  int n = 0;
  for (; n < 10; ++n)
  {
    z[n] = unichar(d[off + 2 * n] << 8 | d[off + 2 * n + 1]);
    if (!z[n])
      break;
  }
  return [NSString stringWithCharacters:z length:n];
}

void NameSchreiben(uint8_t* d, size_t off, NSString* s)
{
  std::memset(d + off, 0, 20);
  const NSUInteger n = std::min<NSUInteger>(s.length, 10);
  for (NSUInteger i = 0; i < n; ++i)
  {
    const unichar c = [s characterAtIndex:i];
    d[off + 2 * i] = uint8_t(c >> 8);
    d[off + 2 * i + 1] = uint8_t(c);
  }
}

bool Belegt(const MiiDaten& m)
{
  return m[2] || m[3];  // Name nicht leer
}

uint16_t Crc16(const uint8_t* d, size_t n)
{
  uint16_t crc = 0;
  for (size_t i = 0; i < n; ++i)
  {
    crc ^= uint16_t(d[i]) << 8;
    for (int b = 0; b < 8; ++b)
      crc = (crc & 0x8000) ? uint16_t((crc << 1) ^ 0x1021) : uint16_t(crc << 1);
  }
  return crc;
}

NSString* DbPfad()
{
  NSString* caches = NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES).firstObject;
  return [caches stringByAppendingPathComponent:@"Dolphin/Wii/shared2/menu/FaceLib/RFL_DB.dat"];
}

// Alle Plätze: aus der Datei, sonst aus der Sicherung, sonst aus der mitgegebenen Datenbank
std::vector<MiiDaten> Laden()
{
  std::vector<MiiDaten> plaetze(PLAETZE, MiiDaten{});
  NSData* db = [NSData dataWithContentsOfFile:DbPfad()];
  const uint8_t* quelle = nullptr;
  if (db.length >= 4 + PLAETZE * MII_GROESSE && !std::memcmp(db.bytes, "RNOD", 4))
    quelle = static_cast<const uint8_t*>(db.bytes) + 4;
  NSData* sicherung = [NSUserDefaults.standardUserDefaults dataForKey:@"miis"];
  if (!quelle && sicherung.length == PLAETZE * MII_GROESSE)
    quelle = static_cast<const uint8_t*>(sicherung.bytes);
  // Beim Bauen mitgegebene Mii-Datenbank des Nutzers (miis.dat im Bundle), nur solange noch nichts da ist
  NSData* mitgegeben = quelle ? nil : [NSData dataWithContentsOfFile:[NSBundle.mainBundle pathForResource:@"miis" ofType:@"dat"]];
  if (mitgegeben.length >= 4 + PLAETZE * MII_GROESSE && !std::memcmp(mitgegeben.bytes, "RNOD", 4))
    quelle = static_cast<const uint8_t*>(mitgegeben.bytes) + 4;
  if (quelle)
    for (size_t i = 0; i < PLAETZE; ++i)
      std::memcpy(plaetze[i].data(), quelle + i * MII_GROESSE, MII_GROESSE);
  return plaetze;
}

void Speichern(const std::vector<MiiDaten>& plaetze)
{
  NSMutableData* db = [NSMutableData dataWithContentsOfFile:DbPfad()];
  if (db.length != DB_GROESSE || std::memcmp(db.bytes, "RNOD", 4))
  {
    db = [NSMutableData dataWithLength:DB_GROESSE];
    std::memcpy(db.mutableBytes, "RNOD", 4);
    std::memcpy(static_cast<uint8_t*>(db.mutableBytes) + PARADE, "RNHD", 4);
  }
  uint8_t* d = static_cast<uint8_t*>(db.mutableBytes);
  for (size_t i = 0; i < PLAETZE; ++i)
    std::memcpy(d + 4 + i * MII_GROESSE, plaetze[i].data(), MII_GROESSE);
  const uint16_t crc = Crc16(d, CRC_STELLE);
  d[CRC_STELLE] = uint8_t(crc >> 8);
  d[CRC_STELLE + 1] = uint8_t(crc);
  [[NSFileManager defaultManager] createDirectoryAtPath:[DbPfad() stringByDeletingLastPathComponent]
                            withIntermediateDirectories:YES
                                             attributes:nil
                                                  error:nil];
  [db writeToFile:DbPfad() atomically:YES];
  NSMutableData* sicherung = [NSMutableData dataWithCapacity:PLAETZE * MII_GROESSE];
  for (const auto& m : plaetze)
    [sicherung appendBytes:m.data() length:MII_GROESSE];
  [NSUserDefaults.standardUserDefaults setObject:sicherung forKey:@"miis"];
}

MiiDaten NeuesMii()
{
  MiiDaten m{};
  NameSchreiben(m.data(), 0x02, @"Mii");
  NameSchreiben(m.data(), 0x36, @"WeeComp");
  m[0x16] = 64;
  m[0x17] = 64;
  // Mii-ID: Sekunden seit 1.1.2006 / 4, oberstes Bit = normales (nicht besonderes) Mii
  const uint32_t id = 0x80000000u | (uint32_t((time(nullptr) - 1136073600) / 4) & 0x1FFFFFFFu);
  for (int i = 0; i < 4; ++i)
    m[0x18 + i] = uint8_t(id >> (24 - 8 * i));
  // System-ID: feste Kennung für WeeComp (Prüfsumme + 3 Byte)
  const uint8_t sys[4] = {0x57, 0x45, 0x45, 0x43};
  std::memcpy(m.data() + 0x1C, sys, 4);
  // Startwerte wie das Standard-Mii der Wii
  const MiiWerte standard;
  for (const auto& e : Eigenschaften())
  {
    int v = e.ziel ? standard.*e.ziel : e.min;
    if (std::string(e.titel) == "Body height")
      v = 64;
    if (std::string(e.titel) == "Weight")
      v = 64;
    WortSchreiben(m.data(), e.feld, uint32_t(v));
  }
  return m;
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Mii-Ressource des Spiels (Teileformen und -texturen) und Bilder

namespace
{
const MiiRessource* Ressource()
{
  // Nur im Hintergrund aufrufen: öffnet beim ersten Mal das Spielabbild
  static std::unique_ptr<MiiRessource> res;
  static dispatch_once_t einmal;
  dispatch_once(&einmal, ^{
    NSString* pfad = SpielPfad();
    if (!pfad)
      return;
    auto volume = DiscIO::CreateVolume(std::string(pfad.UTF8String));
    if (!volume)
      return;
    const DiscIO::Partition partition = volume->GetGamePartition();
    const DiscIO::FileSystem* fs = volume->GetFileSystem(partition);
    if (!fs)
      return;
    std::function<std::unique_ptr<DiscIO::FileInfo>(const DiscIO::FileInfo&)> suchen =
        [&](const DiscIO::FileInfo& ordner) -> std::unique_ptr<DiscIO::FileInfo> {
      for (const DiscIO::FileInfo& f : ordner)
      {
        if (f.IsDirectory())
        {
          if (auto r = suchen(f))
            return r;
        }
        else if (f.NameCaseInsensitiveEquals("RFLRes01.arc"))
        {
          return f.clone();
        }
      }
      return nullptr;
    };
    auto datei = suchen(fs->GetRoot());
    if (!datei || datei->GetSize() > (16u << 20))
      return;
    std::vector<uint8_t> daten(datei->GetSize());
    if (DiscIO::ReadFile(*volume, partition, datei.get(), daten.data(), daten.size()) != daten.size())
      return;
    auto r = std::make_unique<MiiRessource>(std::move(daten));
    if (r->Gueltig())
      res = std::move(r);
  });
  return res.get();
}

UIImage* KopfBild(const MiiWerte& w, int groesse, float zoom = 1.0f, float mitte = 32.0f)
{
  const MiiRessource* res = Ressource();
  if (!res)
    return nil;
  std::vector<uint8_t> px = MiiKopfZeichnen(*res, w, groesse, zoom, mitte);
  NSData* daten = [NSData dataWithBytes:px.data() length:px.size()];
  CGDataProviderRef quelle = CGDataProviderCreateWithCFData((__bridge CFDataRef)daten);
  CGColorSpaceRef farbraum = CGColorSpaceCreateDeviceRGB();
  CGImageRef bild = CGImageCreate(groesse, groesse, 8, 32, size_t(groesse) * 4, farbraum,
                                  CGBitmapInfo(kCGImageAlphaPremultipliedLast), quelle, nullptr,
                                  false, kCGRenderingIntentDefault);
  UIImage* ui = [UIImage imageWithCGImage:bild];
  CGImageRelease(bild);
  CGColorSpaceRelease(farbraum);
  CGDataProviderRelease(quelle);
  return ui;
}

// Ausschnitt der Teile-Bilder je Abschnitt
std::pair<float, float> Ausschnitt(const std::string& abschnitt, const std::string& titel)
{
  if (abschnitt == "Eyebrows" || abschnitt == "Eyes" || abschnitt == "Glasses")
    return {2.6f, 30.0f};
  if (abschnitt == "Nose")
    return {2.6f, 24.0f};
  if (abschnitt == "Mouth" || titel == "Mustache")
    return {2.2f, 20.0f};
  if (titel == "Beard")
    return {1.6f, 16.0f};
  return {1.0f, 32.0f};
}

const std::vector<std::string>& Abschnitte()
{
  static const std::vector<std::string> a = [] {
    std::vector<std::string> r;
    for (const auto& e : Eigenschaften())
      if (r.empty() || r.back() != e.abschnitt)
        r.push_back(e.abschnitt);
    return r;
  }();
  return a;
}

UIColor* FarbeVon(MiiFarbtabelle t, int i)
{
  uint8_t rgb[3];
  MiiFarbe(t, i, rgb);
  return [UIColor colorWithRed:rgb[0] / 255.0 green:rgb[1] / 255.0 blue:rgb[2] / 255.0 alpha:1];
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Bilderauswahl für Teile (Frisur, Augen, …)

@interface MiiTeilZelle : UICollectionViewCell
@property(nonatomic, readonly) UIImageView* bild;
@property(nonatomic) NSInteger wert;
@end

@implementation MiiTeilZelle
- (instancetype)initWithFrame:(CGRect)frame
{
  self = [super initWithFrame:frame];
  _bild = [[UIImageView alloc] initWithFrame:self.contentView.bounds];
  _bild.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
#if TARGET_OS_TV
  _bild.adjustsImageWhenAncestorFocused = YES;
#endif
  _bild.backgroundColor = [UIColor colorWithWhite:0.25 alpha:1];
  [self.contentView addSubview:_bild];
  return self;
}

- (void)prepareForReuse
{
  [super prepareForReuse];
  _bild.image = nil;
}
@end

@interface MiiTeileController : UICollectionViewController
- (instancetype)initMitEigenschaft:(size_t)index werte:(MiiWerte)werte fertig:(void (^)(int))fertig;
@end

@implementation MiiTeileController
{
  size_t _index;
  MiiWerte _werte;
  void (^_fertig)(int);
  NSCache<NSNumber*, UIImage*>* _bilder;
  dispatch_queue_t _schlange;
}

- (instancetype)initMitEigenschaft:(size_t)index werte:(MiiWerte)werte fertig:(void (^)(int))fertig
{
  UICollectionViewFlowLayout* l = [UICollectionViewFlowLayout new];
  l.itemSize = CGSizeMake(220, 220);
  l.minimumInteritemSpacing = 40;
  l.minimumLineSpacing = 50;
  l.sectionInset = UIEdgeInsetsMake(40, 80, 60, 80);
  self = [super initWithCollectionViewLayout:l];
  _index = index;
  _werte = werte;
  _fertig = fertig;
  _bilder = [NSCache new];
  _schlange = dispatch_queue_create("mii.teile", DISPATCH_QUEUE_CONCURRENT);
  self.title = @(Eigenschaften()[index].titel);
  [self.collectionView registerClass:MiiTeilZelle.class forCellWithReuseIdentifier:@"t"];
  self.collectionView.remembersLastFocusedIndexPath = NO;
  return self;
}

- (int)aktuell
{
  return _werte.*(Eigenschaften()[_index].ziel);
}

- (NSInteger)collectionView:(UICollectionView*)cv numberOfItemsInSection:(NSInteger)section
{
  const auto& e = Eigenschaften()[_index];
  return e.max - e.min + 1;
}

- (UICollectionViewCell*)collectionView:(UICollectionView*)cv cellForItemAtIndexPath:(NSIndexPath*)ip
{
  MiiTeilZelle* z = [cv dequeueReusableCellWithReuseIdentifier:@"t" forIndexPath:ip];
  const auto& e = Eigenschaften()[_index];
  const int v = e.min + int(ip.item);
  z.wert = v;
  UIImage* fertig = [_bilder objectForKey:@(v)];
  z.bild.image = fertig;
  if (!fertig)
  {
    MiiWerte w = _werte;
    w.*e.ziel = v;
    const auto ausschnitt = Ausschnitt(e.abschnitt, e.titel);
    const float zoom = ausschnitt.first, mitte = ausschnitt.second;
    __weak MiiTeilZelle* schwach = z;
    NSCache* cache = _bilder;
    dispatch_async(_schlange, ^{
      UIImage* b = KopfBild(w, 220, zoom, mitte);
      if (!b)
        return;
      dispatch_async(dispatch_get_main_queue(), ^{
        [cache setObject:b forKey:@(v)];
        if (schwach.wert == v)
          schwach.bild.image = b;
      });
    });
  }
  return z;
}

- (NSIndexPath*)indexPathForPreferredFocusedViewInCollectionView:(UICollectionView*)cv
{
  return [NSIndexPath indexPathForItem:[self aktuell] - Eigenschaften()[_index].min inSection:0];
}

- (void)viewDidAppear:(BOOL)animated
{
  [super viewDidAppear:animated];
  [self.collectionView scrollToItemAtIndexPath:[self indexPathForPreferredFocusedViewInCollectionView:self.collectionView]
                              atScrollPosition:UICollectionViewScrollPositionCenteredVertically
                                      animated:NO];
}

- (void)collectionView:(UICollectionView*)cv didSelectItemAtIndexPath:(NSIndexPath*)ip
{
  _fertig(Eigenschaften()[_index].min + int(ip.item));
  [self.navigationController popViewControllerAnimated:YES];
}
@end

// ---------------------------------------------------------------------------------------------
// Reglerzeile: links/rechts ändert den Wert sofort

@interface MiiReglerZelle : UITableViewCell
@property(nonatomic, copy) void (^schritt)(int);
- (void)zeigeEigenschaft:(const Eigenschaft&)e wert:(int)wert;
@end

@implementation MiiReglerZelle
{
  UIView* _anzeige;
}

- (instancetype)init
{
  self = [super initWithStyle:UITableViewCellStyleValue1 reuseIdentifier:nil];
  _anzeige = [UIView new];
  [self.contentView addSubview:_anzeige];
  return self;
}

- (void)zeigeEigenschaft:(const Eigenschaft&)e wert:(int)wert
{
  self.textLabel.text = @(e.titel);
  self.detailTextLabel.text = nil;
  self.accessoryType = UITableViewCellAccessoryNone;
  for (UIView* v in _anzeige.subviews)
    [v removeFromSuperview];
  const int anzahl = e.max - e.min + 1;
  switch (e.art)
  {
  case Art::Farbe:
  {
    _anzeige.frame = CGRectMake(0, 0, anzahl * 46, 40);
    for (int i = 0; i < anzahl; ++i)
    {
      const bool gewaehlt = e.min + i == wert;
      const CGFloat d = gewaehlt ? 40 : 28;
      UIView* f = [[UIView alloc] initWithFrame:CGRectMake(i * 46 + (40 - d) / 2, (40 - d) / 2, d, d)];
      f.backgroundColor = FarbeVon(e.farben, e.min + i);
      f.layer.cornerRadius = d / 2;
      f.layer.borderWidth = gewaehlt ? 4 : 1;
      f.layer.borderColor = (gewaehlt ? UIColor.systemBlueColor : UIColor.grayColor).CGColor;
      [_anzeige addSubview:f];
    }
    break;
  }
  case Art::Wert:
  {
    _anzeige.frame = CGRectMake(0, 0, 360, 40);
    UIView* bahn = [[UIView alloc] initWithFrame:CGRectMake(0, 16, 300, 8)];
    bahn.backgroundColor = [UIColor colorWithWhite:0.5 alpha:0.5];
    bahn.layer.cornerRadius = 4;
    [_anzeige addSubview:bahn];
    const CGFloat anteil = anzahl > 1 ? CGFloat(wert - e.min) / (anzahl - 1) : 0;
    UIView* knopf = [[UIView alloc] initWithFrame:CGRectMake(anteil * 272, 6, 28, 28)];
    knopf.backgroundColor = UIColor.systemBlueColor;
    knopf.layer.cornerRadius = 14;
    [_anzeige addSubview:knopf];
    UILabel* zahl = [[UILabel alloc] initWithFrame:CGRectMake(310, 0, 50, 40)];
    zahl.text = @(WertText(e, wert).c_str());
    zahl.textAlignment = NSTextAlignmentRight;
    zahl.textColor = UIColor.grayColor;
    [_anzeige addSubview:zahl];
    break;
  }
  case Art::Typ:
    _anzeige.frame = CGRectZero;
    self.detailTextLabel.text = [NSString stringWithFormat:@"%d / %d", wert - e.min + 1, anzahl];
    self.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    break;
  case Art::Auswahl:
    _anzeige.frame = CGRectZero;
    self.detailTextLabel.text = @(WertText(e, wert).c_str());
    break;
  }
  [self setNeedsLayout];
}

- (void)layoutSubviews
{
  [super layoutSubviews];
  CGRect f = _anzeige.frame;
  f.origin = CGPointMake(self.contentView.bounds.size.width - f.size.width - 30,
                         (self.contentView.bounds.size.height - f.size.height) / 2);
  _anzeige.frame = f;
}

- (BOOL)links:(NSSet<UIPress*>*)presses richtung:(int*)r
{
  for (UIPress* p in presses)
    if (p.type == UIPressTypeLeftArrow || p.type == UIPressTypeRightArrow)
    {
      *r = p.type == UIPressTypeLeftArrow ? -1 : 1;
      return YES;
    }
  return NO;
}

- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event
{
  int r;
  if (self.schritt && [self links:presses richtung:&r])
    self.schritt(r);
  else
    [super pressesBegan:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event
{
  int r;
  if (!(self.schritt && [self links:presses richtung:&r]))
    [super pressesEnded:presses withEvent:event];
}
@end

// ---------------------------------------------------------------------------------------------
// Ein Mii bearbeiten: Vorschau links, Abschnitte oben, Regler rechts

@interface MiiEditorController : UIViewController <UITableViewDataSource, UITableViewDelegate, UIGestureRecognizerDelegate>
- (instancetype)initMitPlatz:(size_t)platz;
@end

@implementation MiiEditorController
{
  size_t _platz;
  std::vector<MiiDaten> _plaetze;
  size_t _abschnitt;
  std::vector<size_t> _zeilen;  // Index in Eigenschaften(); SIZE_MAX-0/1/2 = Name, Ersteller, Löschen
  UISegmentedControl* _leiste;
  UIImageView* _vorschau;
  UILabel* _name;
  UITableView* _tabelle;
  dispatch_queue_t _zeichner;
  std::atomic<int> _stand;
  CGFloat _wisch;
}

static constexpr size_t ZEILE_NAME = SIZE_MAX, ZEILE_ERSTELLER = SIZE_MAX - 1, ZEILE_LOESCHEN = SIZE_MAX - 2;

- (instancetype)initMitPlatz:(size_t)platz
{
  self = [super init];
  _platz = platz;
  _plaetze = Laden();
  _zeichner = dispatch_queue_create("mii.vorschau", DISPATCH_QUEUE_SERIAL);
  _stand = 0;
  return self;
}

- (void)viewDidLoad
{
  [super viewDidLoad];
  NSMutableArray* namen = [NSMutableArray array];
  for (const auto& a : Abschnitte())
    [namen addObject:@(a.c_str())];
  _leiste = [[UISegmentedControl alloc] initWithItems:namen];
  _leiste.selectedSegmentIndex = 0;
  [_leiste addTarget:self action:@selector(abschnittGewechselt) forControlEvents:UIControlEventValueChanged];
  _vorschau = [UIImageView new];
  _vorschau.contentMode = UIViewContentModeScaleAspectFit;
  _name = [UILabel new];
  _name.textAlignment = NSTextAlignmentCenter;
  _name.font = [UIFont preferredFontForTextStyle:UIFontTextStyleTitle2];
  _tabelle = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStyleGrouped];
  _tabelle.dataSource = self;
  _tabelle.delegate = self;
  _tabelle.remembersLastFocusedIndexPath = YES;
  for (UIView* v in @[_leiste, _vorschau, _name, _tabelle])
    [self.view addSubview:v];

  // Wischen auf der Siri Remote: links/rechts verstellt die fokussierte Zeile
  UIPanGestureRecognizer* wisch = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(gewischt:)];
  wisch.allowedTouchTypes = @[@(UITouchTypeIndirect)];
  wisch.cancelsTouchesInView = NO;
  wisch.delegate = self;
  [self.view addGestureRecognizer:wisch];

  [self abschnittGewechselt];
}

- (void)viewDidLayoutSubviews
{
  [super viewDidLayoutSubviews];
  const CGRect r = UIEdgeInsetsInsetRect(self.view.bounds, self.view.safeAreaInsets);
  _leiste.frame = CGRectMake(r.origin.x, r.origin.y, r.size.width, 70);
  const CGFloat oben = r.origin.y + 110, hoehe = CGRectGetMaxY(r) - oben;
  const CGFloat seite = std::min(hoehe - 80, r.size.width * 0.42);
  _vorschau.frame = CGRectMake(r.origin.x, oben, seite, seite);
  _name.frame = CGRectMake(r.origin.x, oben + seite + 10, seite, 60);
  _tabelle.frame = CGRectMake(r.origin.x + seite + 60, oben, r.size.width - seite - 60, hoehe);
}

- (void)viewWillAppear:(BOOL)animated
{
  [super viewWillAppear:animated];
  self.navigationController.navigationBarHidden = YES;
}

- (void)viewWillDisappear:(BOOL)animated
{
  [super viewWillDisappear:animated];
  if (self.isMovingFromParentViewController)
    self.navigationController.navigationBarHidden = NO;
}

- (MiiDaten&)mii
{
  return _plaetze[_platz];
}

- (void)abschnittGewechselt
{
  _abschnitt = size_t(std::max<NSInteger>(0, _leiste.selectedSegmentIndex));
  _zeilen.clear();
  const bool profil = Abschnitte()[_abschnitt] == "Profile";
  if (profil)
    _zeilen = {ZEILE_NAME, ZEILE_ERSTELLER};
  for (size_t i = 0; i < Eigenschaften().size(); ++i)
    if (Abschnitte()[_abschnitt] == Eigenschaften()[i].abschnitt)
      _zeilen.push_back(i);
  if (profil)
    _zeilen.push_back(ZEILE_LOESCHEN);
  [_tabelle reloadData];
  [self neuZeichnen];
}

- (void)neuZeichnen
{
  _name.text = NameLesen([self mii].data(), 0x02);
  const MiiWerte w = WerteAus([self mii].data());
  const int stand = ++_stand;
  __weak MiiEditorController* schwach = self;
  const int groesse = int(_vorschau.bounds.size.width * 1.0) ?: 600;
  std::atomic<int>* aktuell = &_stand;
  dispatch_async(_zeichner, ^{
    MiiEditorController* stark = schwach;
    if (!stark || aktuell->load() != stand)
      return;  // schon überholt
    UIImage* b = KopfBild(w, std::min(groesse, 640));
    dispatch_async(dispatch_get_main_queue(), ^{
      MiiEditorController* s = schwach;
      if (s && b && s->_stand.load() == stand)
        s->_vorschau.image = b;
    });
  });
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
  return NSInteger(_zeilen.size());
}

- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)ip
{
  const size_t z = _zeilen[ip.row];
  if (z == ZEILE_NAME || z == ZEILE_ERSTELLER || z == ZEILE_LOESCHEN)
  {
    UITableViewCell* c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleValue1 reuseIdentifier:nil];
    if (z == ZEILE_LOESCHEN)
    {
      c.textLabel.text = @"Delete Mii";
      c.textLabel.textColor = UIColor.systemRedColor;
    }
    else
    {
      c.textLabel.text = z == ZEILE_NAME ? @"Name" : @"Created by";
      c.detailTextLabel.text = NameLesen([self mii].data(), z == ZEILE_NAME ? 0x02 : 0x36);
    }
    return c;
  }
  MiiReglerZelle* c = [MiiReglerZelle new];
  const auto& e = Eigenschaften()[z];
  [c zeigeEigenschaft:e wert:int(WortLesen([self mii].data(), e.feld))];
  __weak MiiEditorController* schwach = self;
  c.schritt = ^(int r) { [schwach schritt:r zeile:z]; };
  return c;
}

- (void)schritt:(int)r zeile:(size_t)z
{
  const auto& e = Eigenschaften()[z];
  int v = int(WortLesen([self mii].data(), e.feld)) + r;
  if (e.art == Art::Wert)
    v = std::clamp(v, e.min, e.max);
  else
    v = v > e.max ? e.min : v < e.min ? e.max : v;  // Teile und Farben im Kreis
  [self setzeWert:v index:z];
}

- (void)setzeWert:(int)wert index:(size_t)index
{
  WortSchreiben([self mii].data(), Eigenschaften()[index].feld, uint32_t(wert));
  Speichern(_plaetze);
  for (MiiReglerZelle* c in _tabelle.visibleCells)
  {
    NSIndexPath* ip = [_tabelle indexPathForCell:c];
    if (ip && _zeilen[ip.row] == index && [c isKindOfClass:MiiReglerZelle.class])
      [c zeigeEigenschaft:Eigenschaften()[index] wert:wert];
  }
  [self neuZeichnen];
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer*)a shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)b
{
  return YES;
}

- (void)gewischt:(UIPanGestureRecognizer*)g
{
  if (g.state == UIGestureRecognizerStateBegan)
    _wisch = 0;
  const CGFloat dx = [g translationInView:self.view].x;
  id fokus = [UIFocusSystem focusSystemForEnvironment:self].focusedItem;
  if (![fokus isKindOfClass:MiiReglerZelle.class])
    return;
  MiiReglerZelle* zelle = fokus;
  while (dx - _wisch > 140)
    _wisch += 140, zelle.schritt(1);
  while (_wisch - dx > 140)
    _wisch -= 140, zelle.schritt(-1);
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)ip
{
  __weak MiiEditorController* schwach = self;
  const size_t z = _zeilen[ip.row];
  if (z == ZEILE_NAME || z == ZEILE_ERSTELLER)
  {
    const size_t off = z == ZEILE_NAME ? 0x02 : 0x36;
    UIAlertController* a = [UIAlertController alertControllerWithTitle:z == ZEILE_NAME ? @"Name" : @"Created by"
                                                                message:nil
                                                         preferredStyle:UIAlertControllerStyleAlert];
    NSString* alt = NameLesen([self mii].data(), off);
    [a addTextFieldWithConfigurationHandler:^(UITextField* t) { t.text = alt; }];
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [a addAction:[UIAlertAction actionWithTitle:@"Save"
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction*) {
                                          NSString* neu = [a.textFields.firstObject.text
                                              stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
                                          if (neu.length || off == 0x36)
                                            [schwach setzeName:neu offset:off];
                                        }]];
    [self presentViewController:a animated:YES completion:nil];
    return;
  }
  if (z == ZEILE_LOESCHEN)
  {
    UIAlertController* a = [UIAlertController alertControllerWithTitle:@"Delete Mii?"
                                                                message:nil
                                                         preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [a addAction:[UIAlertAction actionWithTitle:@"Delete Mii"
                                          style:UIAlertActionStyleDestructive
                                        handler:^(UIAlertAction*) { [schwach loeschen]; }]];
    [self presentViewController:a animated:YES completion:nil];
    return;
  }
  const auto& e = Eigenschaften()[z];
  if (e.art == Art::Typ)
  {
    MiiTeileController* t = [[MiiTeileController alloc] initMitEigenschaft:z
                                                                     werte:WerteAus([self mii].data())
                                                                    fertig:^(int neu) {
                                                                      [schwach setzeWert:neu index:z];
                                                                    }];
    [self.navigationController pushViewController:t animated:YES];
  }
  else if (e.art != Art::Wert)
  {
    [self schritt:1 zeile:z];
  }
}

- (void)setzeName:(NSString*)name offset:(size_t)off
{
  NameSchreiben([self mii].data(), off, name);
  Speichern(_plaetze);
  [_tabelle reloadData];
  _name.text = NameLesen([self mii].data(), 0x02);
}

- (void)loeschen
{
  [self mii] = MiiDaten{};
  Speichern(_plaetze);
  [self.navigationController popViewControllerAnimated:YES];
}
@end

// ---------------------------------------------------------------------------------------------
// Liste aller Miis

@interface MiiListeController : UITableViewController
@end

@implementation MiiListeController
{
  std::vector<MiiDaten> _plaetze;
  std::vector<size_t> _belegt;
}

- (instancetype)init
{
  self = [super initWithStyle:UITableViewStyleGrouped];
  self.title = @"Miis";
  return self;
}

- (void)viewWillAppear:(BOOL)animated
{
  [super viewWillAppear:animated];
  _plaetze = Laden();
  _belegt.clear();
  for (size_t i = 0; i < PLAETZE; ++i)
    if (Belegt(_plaetze[i]))
      _belegt.push_back(i);
  [self.tableView reloadData];
}

- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView
{
  return 2;
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
  return section == 0 ? 1 : NSInteger(_belegt.size());
}

- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)ip
{
  UITableViewCell* c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleValue1 reuseIdentifier:nil];
  if (ip.section == 0)
  {
    c.textLabel.text = @"New Mii";
    c.textLabel.enabled = _belegt.size() < PLAETZE;
    return c;
  }
  const auto& m = _plaetze[_belegt[ip.row]];
  c.textLabel.text = NameLesen(m.data(), 0x02);
  c.detailTextLabel.text = NameLesen(m.data(), 0x36);
  c.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
  return c;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)ip
{
  size_t platz;
  if (ip.section == 0)
  {
    if (_belegt.size() >= PLAETZE)
      return;
    platz = 0;
    while (Belegt(_plaetze[platz]))
      ++platz;
    _plaetze[platz] = NeuesMii();
    Speichern(_plaetze);
  }
  else
  {
    platz = _belegt[ip.row];
  }
  [self.navigationController pushViewController:[[MiiEditorController alloc] initMitPlatz:platz] animated:YES];
}
@end

UIViewController* MiiListeErstellen(void)
{
  return [MiiListeController new];
}

void MiisWiederherstellen(void)
{
  // Caches geleert, Sicherung vorhanden: Datenbank neu schreiben, bevor das Spiel sie liest
  if (![[NSFileManager defaultManager] fileExistsAtPath:DbPfad()] &&
      ([NSUserDefaults.standardUserDefaults dataForKey:@"miis"] ||
       [NSBundle.mainBundle pathForResource:@"miis" ofType:@"dat"]))
    Speichern(Laden());
}
