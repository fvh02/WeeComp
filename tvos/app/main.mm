// WeeComp tvOS-App: startet Dolphin mit vorübersetztem Code und dem Spiel aus dem Bundle.
#import <QuartzCore/QuartzCore.h>
#import <GameController/GameController.h>
#import <UIKit/UIKit.h>
#if !TARGET_OS_TV
#import <CoreMotion/CoreMotion.h>
#endif
#include <mach/mach.h>
#include <pthread.h>
#include <map>
#include <mach-o/dyld.h>
#include <os/log.h>
#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <atomic>
#include <fmt/format.h>
#include <unordered_map>
#include <vector>

#include <memory>
#include <string>
#include <thread>

#include "Common/MsgHandler.h"
#include "Common/WindowSystemInfo.h"
#include "Core/Boot/Boot.h"
#include "Core/BootManager.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Core.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"
#include "Core/State.h"
#include "Core/CoreTiming.h"
#include "Core/HW/SystemTimers.h"
#include <chrono>
#include "UICommon/UICommon.h"

#include <fstream>
#include <sys/stat.h>

#include "Core/HW/SI/SI_Device.h"
#include "Core/IOS/USB/Bluetooth/BTEmu.h"
#include "Core/IOS/USB/Bluetooth/WiimoteDevice.h"
#include "Core/WiiUtils.h"
#include "Core/WiiRecomp/tvos/GCController.h"
#include "Common/FileUtil.h"
#include "VideoCommon/GXPipelineTypes.h"
#include <set>
#include "VideoCommon/VideoConfig.h"
#include "Core/WiiRecomp/tvos/WiimoteNetz.h"
#import "Miis.h"
#include "Core/WiiRecomp/WiiRecomp.h"
#include "VideoCommon/WiiRecompZaehler.h"
#include "VideoCommon/FramebufferManager.h"
#include "VideoCommon/PerformanceMetrics.h"
#include "VideoCommon/Present.h"
#include "VideoCommon/Statistics.h"
#include "Core/ConfigManager.h"
#include <os/proc.h>

// Beim ersten Start: GameCube-Controller an Port 1 auf das GameController-Gerät legen
// ---------------------------------------------------------------------------------------------
// Einstellungen (NSUserDefaults, Vorgaben aus Info.plist)
enum Steuerung : NSInteger
{
  STEUERUNG_GC = 0,
  STEUERUNG_NUNCHUK = 1,
  STEUERUNG_SEITLICH = 2,
  STEUERUNG_ECHT = 3,
  STEUERUNG_DOLPHINBAR = 4,  // nur iPhone/iPad: DolphinBar per USB im Modus 1 (Maus + Tastatur), eine Wiimote
};
#if TARGET_OS_TV
constexpr NSInteger STEUERUNGEN = 4;
#else
constexpr NSInteger STEUERUNGEN = 5;
#endif
static NSString* const BRUECKE_VORGABE = @"wiibruecke.local";

struct Einstellungen
{
  NSInteger steuerung, aufloesung, seiten;  // aufloesung: 1..3, seiten: 0 auto, 1 16:9, 2 4:3
  bool fps, aot;
  NSInteger leistung;  // 0 aus, 1 kurz, 2 ausführlich
  NSString* bruecke;  // Rechnername der Wiimote-Brücke
  NSInteger eingabe;  // 0 Controller, 1 Touch (nur iPhone/iPad, für die GameCube-Steuerung)
  NSInteger lenkung;  // Touch: 0 Stick, 1 Neigen (Gyro)

  static Einstellungen Laden()
  {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    NSString* plist = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"WRSteuerung"];
    const NSInteger vorgabe = [plist isEqualToString:@"wiimote"] ? STEUERUNG_NUNCHUK :
                              [plist isEqualToString:@"seitlich"] ? STEUERUNG_SEITLICH :
                              [plist isEqualToString:@"echt"] ? STEUERUNG_ECHT :
                              [plist isEqualToString:@"dolphinbar"] && STEUERUNGEN > STEUERUNG_DOLPHINBAR ? STEUERUNG_DOLPHINBAR :
                                                                                                           STEUERUNG_GC;
    [d registerDefaults:@{@"steuerung": @(vorgabe), @"aufloesung": @1, @"seiten": @0, @"fps": @NO, @"aot": @YES, @"leistung": @NO,
                          @"bruecke": BRUECKE_VORGABE,
                          @"eingabe": @(TARGET_OS_TV ? 0 : UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone),
                          @"lenkung": @1}];
    return {[d integerForKey:@"steuerung"], [d integerForKey:@"aufloesung"], [d integerForKey:@"seiten"],
            (bool)[d boolForKey:@"fps"], (bool)[d boolForKey:@"aot"], [d integerForKey:@"leistung"],
            [d stringForKey:@"bruecke"], [d integerForKey:@"eingabe"], [d integerForKey:@"lenkung"]};
  }
  void Speichern() const
  {
    NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
    [d setInteger:steuerung forKey:@"steuerung"];
    [d setInteger:aufloesung forKey:@"aufloesung"];
    [d setInteger:seiten forKey:@"seiten"];
    [d setBool:fps forKey:@"fps"];
    [d setBool:aot forKey:@"aot"];
    [d setInteger:leistung forKey:@"leistung"];
    [d setObject:bruecke forKey:@"bruecke"];
    [d setInteger:eingabe forKey:@"eingabe"];
    [d setInteger:lenkung forKey:@"lenkung"];
  }
};

// Dolphin-Meldungen (z. B. ASSERT „Ignore and continue?“): Ohne eigenen Handler gilt auf tvOS „Nein“ und
// Dolphin beendet die App. Wie ein Klick auf „Ja“ in Dolphin auf dem PC: protokollieren und weitermachen.
static std::atomic<unsigned> g_dolphin_warnungen{0};
static bool DolphinMeldung(const char* titel, const char* text, bool, Common::MsgType)
{
  ++g_dolphin_warnungen;
  os_log_error(OS_LOG_DEFAULT, "WeeComp: %{public}s: %{public}s", titel, text);
  return true;
}

// Belegungstabellen je Steuerung: Anzeigename, ini-Schlüssel (mit ';' getrennt), Vorgabe-Ausdruck.
// Eigene Belegungen liegen in NSUserDefaults „belegung<steuerung>“ (erster ini-Schlüssel → Ausdruck).
struct Taste
{
  const char *name, *schluessel, *vorgabe;
};
static const Taste TASTEN_GC[] = {
    {"A", "Buttons/A", "`Button A`"}, {"B", "Buttons/B", "`Button B`"},
    {"X", "Buttons/X", "`Button X`"}, {"Y", "Buttons/Y", "`Button Y`"},
    {"Z", "Buttons/Z", "`Shoulder R`"}, {"Start", "Buttons/Start", "`Menu`"},
    {"L", "Triggers/L;Triggers/L-Analog", "`Trigger L`"}, {"R", "Triggers/R;Triggers/R-Analog", "`Trigger R`"},
    {"Stick ↑", "Main Stick/Up", "`Left Y+`"}, {"Stick ↓", "Main Stick/Down", "`Left Y-`"},
    {"Stick ←", "Main Stick/Left", "`Left X-`"}, {"Stick →", "Main Stick/Right", "`Left X+`"},
    {"C-Stick ↑", "C-Stick/Up", "`Right Y+`"}, {"C-Stick ↓", "C-Stick/Down", "`Right Y-`"},
    {"C-Stick ←", "C-Stick/Left", "`Right X-`"}, {"C-Stick →", "C-Stick/Right", "`Right X+`"},
    {"D-Pad ↑", "D-Pad/Up", "`Pad Up`"}, {"D-Pad ↓", "D-Pad/Down", "`Pad Down`"},
    {"D-Pad ←", "D-Pad/Left", "`Pad Left`"}, {"D-Pad →", "D-Pad/Right", "`Pad Right`"},
};
static const Taste TASTEN_NUNCHUK[] = {
    {"A", "Buttons/A", "`Button A`"}, {"B", "Buttons/B", "`Trigger R`"},
    {"1", "Buttons/1", "`Button X`"}, {"2", "Buttons/2", "`Button Y`"},
    {"−", "Buttons/-", "`Options`"}, {"+", "Buttons/+", "`Menu`"}, {"Home", "Buttons/Home", "`Stick L`"},
    {"D-Pad ↑", "D-Pad/Up", "`Pad Up`"}, {"D-Pad ↓", "D-Pad/Down", "`Pad Down`"},
    {"D-Pad ←", "D-Pad/Left", "`Pad Left`"}, {"D-Pad →", "D-Pad/Right", "`Pad Right`"},
    {"Pointer ↑", "IR/Up", "`Right Y+`"}, {"Pointer ↓", "IR/Down", "`Right Y-`"},
    {"Pointer ←", "IR/Left", "`Right X-`"}, {"Pointer →", "IR/Right", "`Right X+`"},
    {"Shake Wii Remote", "Shake/X;Shake/Y;Shake/Z", "`Button B`"},
    {"C", "Nunchuk/Buttons/C", "`Shoulder L`"}, {"Z", "Nunchuk/Buttons/Z", "`Trigger L`"},
    {"Nunchuk ↑", "Nunchuk/Stick/Up", "`Left Y+`"}, {"Nunchuk ↓", "Nunchuk/Stick/Down", "`Left Y-`"},
    {"Nunchuk ←", "Nunchuk/Stick/Left", "`Left X-`"}, {"Nunchuk →", "Nunchuk/Stick/Right", "`Left X+`"},
    {"Shake Nunchuk", "Nunchuk/Shake/X;Nunchuk/Shake/Y;Nunchuk/Shake/Z", "`Shoulder R`"},
};
// Wiimote quer (z. B. Jump'n'Runs): 2 = springen, 1 = rennen, Steuerkreuz = linker Stick oder Pad
static const Taste TASTEN_SEITLICH[] = {
    {"2", "Buttons/2", "`Button A`"}, {"1", "Buttons/1", "`Button X`"},
    {"A", "Buttons/A", "`Button B`"}, {"B", "Buttons/B", "`Trigger R`"},
    {"−", "Buttons/-", "`Options`"}, {"+", "Buttons/+", "`Menu`"}, {"Home", "Buttons/Home", "`Stick L`"},
    {"D-Pad ↑", "D-Pad/Up", "`Pad Up` | `Left Y+`"}, {"D-Pad ↓", "D-Pad/Down", "`Pad Down` | `Left Y-`"},
    {"D-Pad ←", "D-Pad/Left", "`Pad Left` | `Left X-`"}, {"D-Pad →", "D-Pad/Right", "`Pad Right` | `Left X+`"},
    {"Pointer ↑", "IR/Up", "`Right Y+`"}, {"Pointer ↓", "IR/Down", "`Right Y-`"},
    {"Pointer ←", "IR/Left", "`Right X-`"}, {"Pointer →", "IR/Right", "`Right X+`"},
    {"Shake", "Shake/X;Shake/Y;Shake/Z", "`Button Y`"},
    {"Tilt ←", "Tilt/Left", "`Shoulder L`"}, {"Tilt →", "Tilt/Right", "`Shoulder R`"},
};
// DolphinBar (Modus 1): A/B als Mausklick, Steuerkreuz als Pfeiltasten; der Rest wird angelernt, weil die
// Belegung der DolphinBar nicht dokumentiert ist. Der Zeiger kommt fest aus der Mausbewegung (SchreibeBelegung).
static const Taste TASTEN_DOLPHINBAR[] = {
    {"A", "Buttons/A", "`Click Left`"}, {"B", "Buttons/B", "`Click Right`"},
    {"1", "Buttons/1", ""}, {"2", "Buttons/2", ""},
    {"−", "Buttons/-", ""}, {"+", "Buttons/+", ""}, {"Home", "Buttons/Home", ""},
    {"D-Pad ↑", "D-Pad/Up", "`Key 0x52`"}, {"D-Pad ↓", "D-Pad/Down", "`Key 0x51`"},
    {"D-Pad ←", "D-Pad/Left", "`Key 0x50`"}, {"D-Pad →", "D-Pad/Right", "`Key 0x4F`"},
    {"Shake", "Shake/X;Shake/Y;Shake/Z", ""},
};
static std::span<const Taste> Tasten(NSInteger steuerung)
{
  switch (steuerung)
  {
  case STEUERUNG_GC: return TASTEN_GC;
  case STEUERUNG_NUNCHUK: return TASTEN_NUNCHUK;
  case STEUERUNG_SEITLICH: return TASTEN_SEITLICH;
  case STEUERUNG_DOLPHINBAR: return TASTEN_DOLPHINBAR;
  }
  return {};
}

// Controller-Eingänge (Namen aus runtime/tvos/GCController.mm) und ihre Anzeige
static const char* const EINGAENGE[][2] = {
    {"", "None"},
    {"Button A", "A"}, {"Button B", "B"}, {"Button X", "X"}, {"Button Y", "Y"},
    {"Shoulder L", "L1"}, {"Shoulder R", "R1"}, {"Trigger L", "L2"}, {"Trigger R", "R2"},
    {"Stick L", "L3"}, {"Stick R", "R3"}, {"Menu", "Menu"}, {"Options", "Options"},
    {"Pad Up", "D-Pad ↑"}, {"Pad Down", "D-Pad ↓"}, {"Pad Left", "D-Pad ←"}, {"Pad Right", "D-Pad →"},
    {"Left Y+", "Left stick ↑"}, {"Left Y-", "Left stick ↓"}, {"Left X-", "Left stick ←"}, {"Left X+", "Left stick →"},
    {"Right Y+", "Right stick ↑"}, {"Right Y-", "Right stick ↓"}, {"Right X-", "Right stick ←"}, {"Right X+", "Right stick →"},
};
static NSString* AusdruckFuer(int eingang)
{
  return eingang ? [NSString stringWithFormat:@"`%s`", EINGAENGE[eingang][0]] : @"";
}
// „Key 0x28“ → „Return“, „Click Left“ → „Left click“ (Eingänge des DolphinBar-Geräts aus GCController.mm)
static NSString* DolphinBarAnzeige(NSString* n)
{
  if ([n hasPrefix:@"Click "])
    return [[n substringFromIndex:6] stringByAppendingString:@" click"];
  unsigned k = 0;
  if (![n hasPrefix:@"Key 0x"] || sscanf(n.UTF8String + 6, "%x", &k) != 1)
    return n;
  if (k >= 0x04 && k <= 0x1D)
    return [NSString stringWithFormat:@"Key %c", 'A' + (k - 0x04)];
  if (k >= 0x1E && k <= 0x27)
    return [NSString stringWithFormat:@"Key %c", k == 0x27 ? '0' : '1' + (k - 0x1E)];
  if (k >= 0x3A && k <= 0x45)
    return [NSString stringWithFormat:@"F%u", k - 0x39];
  NSDictionary* namen = @{@0x28: @"Return", @0x29: @"Escape", @0x2A: @"Backspace", @0x2B: @"Tab", @0x2C: @"Space",
                          @0x4F: @"Arrow →", @0x50: @"Arrow ←", @0x51: @"Arrow ↓", @0x52: @"Arrow ↑",
                          @0x4A: @"Home", @0x4B: @"Page Up", @0x4D: @"End", @0x4E: @"Page Down", @0x4C: @"Delete",
                          @0xE0: @"Control", @0xE1: @"Shift", @0xE2: @"Option", @0xE3: @"Command",
                          @0xE4: @"Right Control", @0xE5: @"Right Shift", @0xE6: @"Right Option", @0xE7: @"Right Command",
                          @0x2D: @"-", @0x2E: @"=", @0x7F: @"Mute", @0x80: @"Volume Up", @0x81: @"Volume Down"};
  return namen[@(k)] ?: n;
}
// „`Pad Up` | `Left Y+`“ → „Steuerkreuz ↑ / Linker Stick ↑“
static NSString* AusdruckAnzeige(NSString* ausdruck)
{
  NSMutableArray* teile = [NSMutableArray array];
  for (NSString* t in [ausdruck componentsSeparatedByString:@"|"])
  {
    NSString* n = [t stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@" `"]];
    if (!n.length)
      continue;
    NSString* anzeige = DolphinBarAnzeige(n);
    for (auto& e : EINGAENGE)
      if (n.UTF8String == std::string_view(e[0]))
        anzeige = @(e[1]);
    [teile addObject:anzeige];
  }
  return teile.count ? [teile componentsJoinedByString:@" / "] : @(EINGAENGE[0][1]);
}
static NSString* BelegungsSchluessel(NSInteger steuerung)
{
  return [NSString stringWithFormat:@"belegung%ld", (long)steuerung];
}
static NSString* Belegung(NSInteger steuerung, const Taste& t)
{
  NSDictionary* eigen = [NSUserDefaults.standardUserDefaults dictionaryForKey:BelegungsSchluessel(steuerung)];
  NSString* e = eigen[@(t.schluessel)];
  return [e isKindOfClass:NSString.class] ? e : @(t.vorgabe);
}

// Controller-Belegung bei jedem Start passend zur Einstellung schreiben
static void SchreibeBelegung(const std::string& user_dir, NSInteger steuerung, bool touch)
{
  const std::string cfg = user_dir + "/Config";
  mkdir(user_dir.c_str(), 0755);
  mkdir(cfg.c_str(), 0755);
  auto tasten = [&](std::ofstream& f, NSInteger s) {
    for (const Taste& t : Tasten(s))
    {
      const std::string ausdruck = Belegung(s, t).UTF8String;
      for (NSString* k in [@(t.schluessel) componentsSeparatedByString:@";"])
        f << k.UTF8String << " = " << ausdruck << "\n";
    }
  };
  {
    // Spieler n = n-ter verbundener Controller
    std::ofstream f(cfg + "/GCPadNew.ini");
    for (int i = 1; i <= 4; ++i)
    {
      if (i == 1 && touch)
      {
        // Touch-Steuerung: feste Belegung (Bildschirm-Tasten in TouchSteuerung)
        f << "[GCPad1]\nDevice = GCController/0/Touch\n"
          << "Buttons/A = `Touch A`\nButtons/B = `Touch B`\nButtons/X = `Touch X`\nButtons/Y = `Touch Y`\n"
          << "Buttons/Z = `Touch Z`\nButtons/Start = `Touch Start`\n"
          << "Triggers/L = `Touch L`\nTriggers/L-Analog = `Touch L`\nTriggers/R = `Touch R`\nTriggers/R-Analog = `Touch R`\n"
          << "Main Stick/Up = `Touch Stick Y+`\nMain Stick/Down = `Touch Stick Y-`\n"
          << "Main Stick/Left = `Touch Stick X-`\nMain Stick/Right = `Touch Stick X+`\n"
          << "D-Pad/Up = `Touch Up`\nD-Pad/Down = `Touch Down`\nD-Pad/Left = `Touch Left`\nD-Pad/Right = `Touch Right`\n";
        continue;
      }
      // mit Touch-Steuerung ist der erste Controller Spieler 2
      f << "[GCPad" << i << "]\nDevice = GCController/" << i - 1 - (touch ? 1 : 0) << "/Gamepad\n";
      tasten(f, STEUERUNG_GC);
    }
  }
  // Vier Wiimotes vorbereitet; verbunden sind nur so viele, wie Controller da sind (WiimotesAbgleichen)
  std::ofstream f(cfg + "/WiimoteNew.ini");
  for (int i = 1; i <= 4; ++i)
  {
    f << "[Wiimote" << i << "]\n";
    if (steuerung == STEUERUNG_NUNCHUK || steuerung == STEUERUNG_SEITLICH)
    {
      f << "Source = 1\nDevice = GCController/" << i - 1 << "/Gamepad\n"
        << (steuerung == STEUERUNG_NUNCHUK ? "Extension = Nunchuk\n" : "Options/Sideways Wiimote = True\nExtension = None\n");
      tasten(f, steuerung);
    }
    else if (steuerung == STEUERUNG_DOLPHINBAR)
    {
      // DolphinBar: nur Wiimote 1; Zeiger = aufsummierte Mausbewegung
      if (i == 1)
      {
        f << "Source = 1\nDevice = GCController/0/DolphinBar\nExtension = None\n"
          << "IR/Up = `Cursor Y+`\nIR/Down = `Cursor Y-`\nIR/Left = `Cursor X-`\nIR/Right = `Cursor X+`\n";
        tasten(f, steuerung);
      }
      else
        f << "Source = 0\n";
    }
    else
      // Echte Wiimotes über die Brücke: alle vier Plätze auf „Real“
      f << "Source = " << (steuerung == STEUERUNG_ECHT ? 2 : 0) << "\n";
  }
  f << "[BalanceBoard]\nSource = 0\n";
}

// Tasten-Icons aus Sys/Touch/<name>.png (Narehop-Pixel-Icons aus tvos/app/touch, siehe THIRD_PARTY.md); scharf vergrößert
static UIImage* TastenBild(NSString* name, CGFloat hoehe)
{
  static NSMutableDictionary<NSString*, UIImage*>* zwischen = [NSMutableDictionary dictionary];
  NSString* schluessel = [NSString stringWithFormat:@"%@@%.0f", name, hoehe];
  if (UIImage* b = zwischen[schluessel])
    return b;
  NSString* pfad = [NSBundle.mainBundle.resourcePath
      stringByAppendingPathComponent:[NSString stringWithFormat:@"Sys/Touch/%@.png", name]];
  UIImage* roh = [UIImage imageWithContentsOfFile:pfad];
  if (!roh)
    return nil;
  const CGSize g = CGSizeMake(roh.size.width * hoehe / roh.size.height, hoehe);
  UIImage* b = [[[UIGraphicsImageRenderer alloc] initWithSize:g] imageWithActions:^(UIGraphicsImageRendererContext* k) {
    CGContextSetInterpolationQuality(k.CGContext, kCGInterpolationNone);
    [roh drawInRect:CGRectMake(0, 0, g.width, g.height)];
  }];
  zwischen[schluessel] = b;
  return b;
}
// Controller-Eingang → Icon (PlayStation-Bezeichnungen; Xbox/Switch-Controller liegen gleich)
static NSString* EingangsBild(NSString* ausdruck)
{
  NSDictionary* bilder = @{@"`Button A`": @"cross", @"`Button B`": @"circle", @"`Button X`": @"square",
                           @"`Button Y`": @"triangle", @"`Shoulder L`": @"l1", @"`Shoulder R`": @"r1",
                           @"`Trigger L`": @"l2", @"`Trigger R`": @"r2", @"`Menu`": @"options", @"`Options`": @"share",
                           @"`Pad Up`": @"up", @"`Pad Down`": @"down", @"`Pad Left`": @"left", @"`Pad Right`": @"right"};
  return bilder[ausdruck];
}

// Auswahlliste mit Häkchen; Auswählen meldet den Index und geht zurück
@interface AuswahlController : UITableViewController
@end
@implementation AuswahlController
{
  NSArray<NSString*>* _werte;
  NSInteger _gewaehlt;
  void (^_fertig)(NSInteger);
}
- (instancetype)initMitTitel:(NSString*)titel werte:(NSArray<NSString*>*)werte gewaehlt:(NSInteger)gewaehlt
                      fertig:(void (^)(NSInteger))fertig
{
  self = [super initWithStyle:UITableViewStyleGrouped];
  self.title = titel;
  _werte = werte;
  _gewaehlt = gewaehlt;
  _fertig = fertig;
  return self;
}
- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
  return _werte.count;
}
- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)ip
{
  UITableViewCell* c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
  c.textLabel.text = _werte[ip.row];
  c.accessoryType = ip.row == _gewaehlt ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
  return c;
}
- (NSIndexPath*)indexPathForPreferredFocusedViewInTableView:(UITableView*)tableView
{
  return [NSIndexPath indexPathForRow:std::max<NSInteger>(_gewaehlt, 0) inSection:0];
}
- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)ip
{
  _fertig(ip.row);
  [self.navigationController popViewControllerAnimated:YES];
}
@end

// Tastenbelegung der gewählten Steuerung
@interface TastenController : UITableViewController
@end
@implementation TastenController
{
  NSInteger _steuerung;
}
- (instancetype)initMitSteuerung:(NSInteger)steuerung
{
  self = [super initWithStyle:UITableViewStyleGrouped];
  self.title = @"Button mapping";
  _steuerung = steuerung;
  return self;
}
- (void)viewWillAppear:(BOOL)animated
{
  [super viewWillAppear:animated];
  [self.tableView reloadData];
}
- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView
{
  return 2;
}
- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
  return section ? 1 : Tasten(_steuerung).size();
}
- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)ip
{
  UITableViewCell* c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleValue1 reuseIdentifier:nil];
  if (ip.section)
    c.textLabel.text = @"Reset";
  else
  {
    const Taste& t = Tasten(_steuerung)[ip.row];
    c.textLabel.text = @(t.name);
    NSString* ausdruck = Belegung(_steuerung, t);
    UIImage* bild = EingangsBild(ausdruck) ? TastenBild(EingangsBild(ausdruck), 30) : nil;
    if (bild)
      c.accessoryView = [[UIImageView alloc] initWithImage:bild];
    else
      c.detailTextLabel.text = AusdruckAnzeige(ausdruck);
  }
  return c;
}
- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)ip
{
  NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
  NSString* schluessel = BelegungsSchluessel(_steuerung);
  if (ip.section)
  {
    [d removeObjectForKey:schluessel];
    [tableView reloadData];
    return;
  }
  const Taste t = Tasten(_steuerung)[ip.row];
#if !TARGET_OS_TV
  if (_steuerung == STEUERUNG_DOLPHINBAR)
  {
    [self anlernen:t];
    return;
  }
#endif
  NSString* jetzt = Belegung(_steuerung, t);
  NSMutableArray* werte = [NSMutableArray array];
  NSInteger gewaehlt = -1;
  for (int i = 0; i < int(std::size(EINGAENGE)); ++i)
  {
    [werte addObject:@(EINGAENGE[i][1])];
    if ([AusdruckFuer(i) isEqualToString:jetzt])
      gewaehlt = i;
  }
  AuswahlController* a = [[AuswahlController alloc] initMitTitel:@(t.name) werte:werte gewaehlt:gewaehlt
                                                          fertig:^(NSInteger i) {
    NSMutableDictionary* eigen = [[d dictionaryForKey:schluessel] mutableCopy] ?: [NSMutableDictionary dictionary];
    eigen[@(t.schluessel)] = AusdruckFuer(int(i));
    [d setObject:eigen forKey:schluessel];
  }];
  [self.navigationController pushViewController:a animated:YES];
}

#if !TARGET_OS_TV
// DolphinBar: nächsten Tastendruck oder Mausklick als Belegung merken
static void AnlernenBeenden()
{
  GCKeyboard.coalescedKeyboard.keyboardInput.keyChangedHandler = nil;
  GCMouseInput* m = GCMouse.current.mouseInput;
  m.leftButton.pressedChangedHandler = nil;
  m.rightButton.pressedChangedHandler = nil;
  m.middleButton.pressedChangedHandler = nil;
}
- (void)anlernen:(const Taste&)t
{
  NSUserDefaults* d = NSUserDefaults.standardUserDefaults;
  NSString* schluessel = BelegungsSchluessel(_steuerung);
  NSString* name = @(t.schluessel);
  UITableView* tabelle = self.tableView;
  UIAlertController* a = [UIAlertController alertControllerWithTitle:@(t.name)
                                                             message:@"Press the button on the Wii Remote"
                                                      preferredStyle:UIAlertControllerStyleAlert];
  __weak UIAlertController* schwach = a;
  void (^merken)(NSString*) = ^(NSString* ausdruck) {
    dispatch_async(dispatch_get_main_queue(), ^{
      AnlernenBeenden();
      NSMutableDictionary* eigen = [[d dictionaryForKey:schluessel] mutableCopy] ?: [NSMutableDictionary dictionary];
      eigen[name] = ausdruck;
      [d setObject:eigen forKey:schluessel];
      [tabelle reloadData];
      [schwach dismissViewControllerAnimated:YES completion:nil];
    });
  };
  GCKeyboard.coalescedKeyboard.keyboardInput.keyChangedHandler =
      ^(GCKeyboardInput*, GCControllerButtonInput*, GCKeyCode k, BOOL gedrueckt) {
        if (gedrueckt)
          merken([NSString stringWithFormat:@"`Key 0x%02X`", unsigned(k)]);
      };
  GCMouseInput* m = GCMouse.current.mouseInput;
  GCControllerButtonValueChangedHandler (^klick)(NSString*) = ^(NSString* knopf) {
    return ^(GCControllerButtonInput*, float, BOOL gedrueckt) {
      if (gedrueckt)
        merken([NSString stringWithFormat:@"`Click %@`", knopf]);
    };
  };
  m.leftButton.pressedChangedHandler = klick(@"Left");
  m.rightButton.pressedChangedHandler = klick(@"Right");
  m.middleButton.pressedChangedHandler = klick(@"Middle");
  [a addAction:[UIAlertAction actionWithTitle:@"Clear" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*) {
    AnlernenBeenden();
    NSMutableDictionary* eigen = [[d dictionaryForKey:schluessel] mutableCopy] ?: [NSMutableDictionary dictionary];
    eigen[name] = @"";
    [d setObject:eigen forKey:schluessel];
    [tabelle reloadData];
  }]];
  [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:^(UIAlertAction*) {
    AnlernenBeenden();
  }]];
  [self presentViewController:a animated:YES completion:nil];
}
#endif
@end

static NSString* SpielName()
{
  NSString* n = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleDisplayName"];
  return n ?: @"WeeComp";
}

// ---------------------------------------------------------------------------------------------
// Einstellungen: Liste mit Wechselwerten, Auswählen schaltet zum nächsten Wert
@interface EinstellungenController : UITableViewController
@property(copy, nonatomic) void (^fertig)(void);
@end

NSString* SpielPfad(void)
{
  NSString* docs =
      NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
  NSString* spiel = nil;
  for (NSString* ext in @[@"rvz", @"iso", @"wbfs", @"wia", @"gcz", @"ciso"])
  {
    NSString* p = [docs stringByAppendingPathComponent:[@"spiel." stringByAppendingString:ext]];
    if ([[NSFileManager defaultManager] fileExistsAtPath:p])
      spiel = p;
    if (!spiel)
      spiel = [[NSBundle mainBundle] pathForResource:@"spiel" ofType:ext];
    if (spiel)
      break;
  }
  return spiel;
}

@implementation EinstellungenController
{
  Einstellungen _e;
}

- (instancetype)init
{
  self = [super initWithStyle:UITableViewStyleGrouped];
  _e = Einstellungen::Laden();
  self.title = SpielName();
#if !TARGET_OS_TV
  // iPhone/iPad: keine Menü-Taste wie auf der Siri Remote
  self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"Play"
                                                                            style:UIBarButtonItemStyleDone
                                                                           target:self
                                                                           action:@selector(spielen)];
#endif
  return self;
}

- (void)spielen
{
  _e.Speichern();
  [self dismissViewControllerAnimated:YES completion:self.fertig];
}

- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView
{
  return 5;
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
  return (NSInteger[]){1, TARGET_OS_TV ? 2 : 4, 4, 2, 1}[section];
}

- (NSString*)tableView:(UITableView*)tableView titleForHeaderInSection:(NSInteger)section
{
  return @[@"", @"Controls", @"Video", @"System", @"Miis"][section];
}

- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)ip
{
  UITableViewCell* c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleValue1 reuseIdentifier:nil];
  NSString *titel = @"", *wert = nil;
  switch (ip.section * 10 + ip.row)
  {
  case 0:
    titel = @"Start game";
    c.textLabel.font = [UIFont systemFontOfSize:38 weight:UIFontWeightSemibold];
    break;
  case 10:
    titel = @"Controller";
    wert = @[@"GameCube Controller", @"Wii Remote + Nunchuk", @"Wii Remote sideways", @"Real Wii Remote (experimental)", @"DolphinBar (USB)"][_e.steuerung];
    break;
  case 11:
    if (_e.steuerung == STEUERUNG_ECHT)
    {
      titel = @"Wii Remote bridge";
      wert = _e.bruecke;
    }
    else
    {
      titel = @"Button mapping";
      c.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    }
    break;
  case 12:
    titel = @"Input";
    wert = _e.eingabe ? @"Touch" : @"Controller";
    c.imageView.image = TastenBild(_e.eingabe ? @"tap" : @"ps", 30);
    break;
  case 13:
    titel = @"Steering";
    wert = _e.lenkung ? @"Tilt" : @"Stick";
    break;
  case 20:
    titel = @"Resolution";
    wert = @[@"Original", @"2×", @"3×"][_e.aufloesung - 1];
    break;
  case 21:
    titel = @"Aspect ratio";
    wert = @[@"Auto", @"16:9", @"4:3"][_e.seiten];
    break;
  case 22:
    titel = @"Show frame rate";
    wert = _e.fps ? @"On" : @"Off";
    break;
  case 23:
    titel = @"Show performance";
    wert = @[@"Off", @"Short", @"Detailed"][std::clamp<NSInteger>(_e.leistung, 0, 2)];
    break;
  case 40:
    titel = @"Edit Miis";
    c.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    break;
  case 30:
    titel = @"Use precompiled code";
    wert = _e.aot ? @"On" : @"Off";
    break;
  case 31:
    titel = @"Seed";
    wert = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"WRSeed"] ?: @"–";
    c.selectionStyle = UITableViewCellSelectionStyleNone;
    break;
  }
  c.textLabel.text = titel;
  c.detailTextLabel.text = wert;
  return c;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)ip
{
  switch (ip.section * 10 + ip.row)
  {
  case 0:
    _e.Speichern();
    [self dismissViewControllerAnimated:YES completion:self.fertig];
    return;
  case 10:
    _e.steuerung = (_e.steuerung + 1) % STEUERUNGEN;
    _e.Speichern();
    [tableView reloadSections:[NSIndexSet indexSetWithIndex:1] withRowAnimation:UITableViewRowAnimationNone];
    return;
  case 11:
  {
    if (_e.steuerung != STEUERUNG_ECHT)
    {
      [self.navigationController pushViewController:[[TastenController alloc] initMitSteuerung:_e.steuerung] animated:YES];
      return;
    }
    UIAlertController* a = [UIAlertController alertControllerWithTitle:@"Wii Remote bridge"
                                                                message:nil
                                                         preferredStyle:UIAlertControllerStyleAlert];
    [a addTextFieldWithConfigurationHandler:^(UITextField* t) {
      t.text = self->_e.bruecke;
      t.keyboardType = UIKeyboardTypeURL;
      t.autocapitalizationType = UITextAutocapitalizationTypeNone;
      t.autocorrectionType = UITextAutocorrectionTypeNo;
    }];
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [a addAction:[UIAlertAction actionWithTitle:@"Save" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
      NSString* neu = [a.textFields.firstObject.text
          stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
      self->_e.bruecke = neu.length ? neu : BRUECKE_VORGABE;
      self->_e.Speichern();
      [tableView reloadRowsAtIndexPaths:@[ip] withRowAnimation:UITableViewRowAnimationNone];
    }]];
    [self presentViewController:a animated:YES completion:nil];
    return;
  }
  case 40:
    [self.navigationController pushViewController:MiiListeErstellen() animated:YES];
    return;
  case 12: _e.eingabe = !_e.eingabe; break;
  case 13: _e.lenkung = !_e.lenkung; break;
  case 20: _e.aufloesung = _e.aufloesung % 3 + 1; break;
  case 21: _e.seiten = (_e.seiten + 1) % 3; break;
  case 22: _e.fps = !_e.fps; break;
  case 23: _e.leistung = (_e.leistung + 1) % 3; break;
  case 30: _e.aot = !_e.aot; break;
  }
  _e.Speichern();
  [tableView reloadRowsAtIndexPaths:@[ip] withRowAnimation:UITableViewRowAnimationNone];
}

// Menü-Taste schließt die Einstellungen und startet das Spiel
- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event
{
  for (UIPress* p in presses)
  {
    if (p.type == UIPressTypeMenu)
    {
      _e.Speichern();
      [self dismissViewControllerAnimated:YES completion:self.fertig];
      return;
    }
  }
  [super pressesBegan:presses withEvent:event];
}
@end

// ---------------------------------------------------------------------------------------------
// Startbild: Cover, Spielname, 3-Sekunden-Balken. A / OK öffnet die Einstellungen.
@interface StartBild : UIView
@property(strong, nonatomic) UIView* balken;
@end

@implementation StartBild
- (instancetype)initWithFrame:(CGRect)r
{
  self = [super initWithFrame:r];
  self.backgroundColor = [UIColor colorWithWhite:0.06 alpha:1];
  const CGFloat w = r.size.width, h = r.size.height;

  UIImage* cover = [UIImage imageNamed:@"cover.png"] ?: [UIImage imageWithContentsOfFile:
      [[NSBundle mainBundle] pathForResource:@"cover" ofType:@"png"]];
  const CGFloat ch = h * 0.62, cw = cover ? ch * cover.size.width / cover.size.height : 0;
  const CGFloat x0 = w * 0.14;
  if (cover)
  {
    UIImageView* iv = [[UIImageView alloc] initWithFrame:CGRectMake(x0, (h - ch) / 2, cw, ch)];
    iv.image = cover;
    iv.layer.cornerRadius = 10;
    iv.layer.masksToBounds = YES;
    [self addSubview:iv];
  }
  const CGFloat tx = x0 + cw + (cover ? 90 : 0);
  UILabel* name = [[UILabel alloc] initWithFrame:CGRectMake(tx, h / 2 - 120, w - tx - x0, 140)];
  name.text = SpielName();
  name.textColor = UIColor.whiteColor;
  name.font = [UIFont systemFontOfSize:76 weight:UIFontWeightBold];
  name.adjustsFontSizeToFitWidth = YES;
  name.minimumScaleFactor = 0.5;
  [self addSubview:name];

  // Balken läuft in 3 s leer
  UIView* spur = [[UIView alloc] initWithFrame:CGRectMake(tx, h / 2 + 40, 520, 6)];
  spur.backgroundColor = [UIColor colorWithWhite:1 alpha:0.14];
  spur.layer.cornerRadius = 3;
  [self addSubview:spur];
  _balken = [[UIView alloc] initWithFrame:spur.frame];
  _balken.backgroundColor = UIColor.whiteColor;
  _balken.layer.cornerRadius = 3;
  [self addSubview:_balken];

  // Tastenkappe + Beschriftung
  UILabel* kappe = [[UILabel alloc] initWithFrame:CGRectMake(tx, h / 2 + 96, 128, 56)];
  kappe.text = @"A / OK";
  kappe.textAlignment = NSTextAlignmentCenter;
  kappe.textColor = UIColor.whiteColor;
  kappe.font = [UIFont monospacedSystemFontOfSize:26 weight:UIFontWeightSemibold];
  kappe.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.5].CGColor;
  kappe.layer.borderWidth = 2;
  kappe.layer.cornerRadius = 12;
  [self addSubview:kappe];
  UILabel* einst = [[UILabel alloc] initWithFrame:CGRectMake(tx + 152, h / 2 + 96, 600, 56)];
  einst.text = @"Settings";
  einst.textColor = [UIColor colorWithWhite:1 alpha:0.75];
  einst.font = [UIFont systemFontOfSize:34 weight:UIFontWeightMedium];
  [self addSubview:einst];
  return self;
}
@end

// ---------------------------------------------------------------------------------------------
@interface MetalView : UIView
@end
@implementation MetalView
+ (Class)layerClass
{
  return [CAMetalLayer class];
}
@end

// ---------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------
// Leistungsanzeige

static NSString* Thermik()
{
  switch (NSProcessInfo.processInfo.thermalState)
  {
  case NSProcessInfoThermalStateNominal: return @"normal";
  case NSProcessInfoThermalStateFair: return @"elevated";
  case NSProcessInfoThermalStateSerious: return @"high (throttled)";
  case NSProcessInfoThermalStateCritical: return @"critical";
  }
  return @"?";
}

static NSString* Controllerzeilen()
{
  NSMutableString* t = [NSMutableString string];
  int n = 0;
  for (GCController* c in GCController.controllers)
  {
    if (!c.extendedGamepad)
      continue;
    ++n;
    NSString* akku = @"";
    if (@available(tvOS 14.0, *))
      if (c.battery && c.battery.batteryState != GCDeviceBatteryStateUnknown)
        akku = [NSString stringWithFormat:@"  Battery %.0f %%%@", c.battery.batteryLevel * 100,
                                          c.battery.batteryState == GCDeviceBatteryStateCharging ? @" (charging)" : @""];
    [t appendFormat:@"\n  %d: %@%@", n, c.vendorName ?: @"Controller", akku];
  }
  return n ? t : @"\n  none";
}

static void LeistungAktualisieren(UILabel* links, UILabel* rechts, double start)
{
  auto& system = Core::System::GetInstance();
  if (Core::GetState(system) != Core::State::Running)
    return;
  static double l_emu = -1, l_wall = 0, l_idle = 0;
  static std::map<std::string, double> l_zeit;
  static u64 l_aot = 0, l_runs = 0, l_warten = 0, l_warten_n = 0, l_vertex = 0, l_shader = 0, l_shader_n = 0,
             l_pipe = 0, l_pipe_n = 0, l_drawable = 0, l_r33 = 0, l_r50 = 0;
  const double tps = system.GetSystemTimers().GetTicksPerSecond();
  const double emu = system.GetCoreTiming().GetTicks() / tps;
  const double idle = system.GetCoreTiming().GetIdleTicks() / tps;
  const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();

  // Rechenzeit je Thread (Namen wie in Dolphin: „CPU thread“, „Video thread“)
  std::map<std::string, double> zeit;
  thread_act_array_t liste;
  mach_msg_type_number_t n = 0;
  if (task_threads(mach_task_self(), &liste, &n) == KERN_SUCCESS)
  {
    for (mach_msg_type_number_t i = 0; i < n; ++i)
    {
      char name[64] = {};
      if (pthread_t pt = pthread_from_mach_thread_np(liste[i]))
        pthread_getname_np(pt, name, sizeof(name));
      if (!name[0])
        snprintf(name, sizeof(name), "%s", liste[i] == pthread_mach_thread_np(pthread_self()) ?
                                               "main thread" : "unnamed");
      thread_basic_info_data_t info;
      mach_msg_type_number_t cnt = THREAD_BASIC_INFO_COUNT;
      if (thread_info(liste[i], THREAD_BASIC_INFO, (thread_info_t)&info, &cnt) == KERN_SUCCESS)
        zeit[name] += info.user_time.seconds + info.user_time.microseconds / 1e6 + info.system_time.seconds +
                      info.system_time.microseconds / 1e6;
      mach_port_deallocate(mach_task_self(), liste[i]);
    }
    vm_deallocate(mach_task_self(), (vm_address_t)liste, n * sizeof(thread_t));
  }
  const u64 bild_max = WiiRecompZaehler::bild_max_ns.exchange(0, std::memory_order_relaxed);

  if (l_emu >= 0 && emu > l_emu && wall > l_wall)
  {
    const double sek = wall - l_wall;
    auto last = [&](const std::string& name) { return 100.0 * (zeit[name] - l_zeit[name]) / sek; };
    auto msps = [&](u64 jetzt, u64 vorher) { return (jetzt - vorher) / 1e6 / sek; };
    auto prosek = [&](u64 jetzt, u64 vorher) { return (jetzt - vorher) / sek; };
    const double tempo = 100.0 * (emu - l_emu) / sek;
    // Tempo, das 95 % der Sekunden seit Spielstart erreicht oder übertroffen haben (Verteilung in 1-%-Schritten)
    static std::array<u32, 201> l_vert{};
    static u32 l_vert_n = 0;
    ++l_vert[std::clamp(int(tempo + 0.5), 0, 200)];
    ++l_vert_n;
    int tempo95 = 0;
    for (u32 b = 200, summe = 0;; --b)
    {
      summe += l_vert[b];
      if (summe * 100 >= l_vert_n * 95 || b == 0)
      {
        tempo95 = int(b);
        break;
      }
    }
    const double leer = 100.0 * (idle - l_idle) / (emu - l_emu);
    auto& pm = system.GetPerfMetrics();
    const auto st = WiiRecomp::Statistik();
    const u64 runs = WiiRecomp::g_runs - l_runs, aot = WiiRecomp::g_aot_runs - l_aot;

    if (!rechts)
    {
      // kurz: wie bisher
      NSString* aot_zeile = st.aktiv ? [NSString stringWithFormat:@" AOT blocks %llu of %llu   AOT entries %.0f %%",
                                                                  (unsigned long long)st.bloecke_aot,
                                                                  (unsigned long long)(st.bloecke_aot + st.bloecke_ohne),
                                                                  runs ? 100.0 * aot / runs : 0.0] :
                                       @" AOT off";
      links.text = [NSString
          stringWithFormat:@" Speed %.0f %%   95%% test: %d%%   skipped %.0f %%\n CPU thread %.0f %%   Video thread %.0f %%\n%@\n"
                           @" Waiting for GPU %.0f ms/s (%.0f×)   Vertex loading %.0f ms/s",
                           tempo, tempo95, leer, last("CPU thread"), last("Video thread"), aot_zeile,
                           msps(WiiRecompZaehler::gpu_warten_ns, l_warten),
                           prosek(WiiRecompZaehler::gpu_warten_anzahl, l_warten_n),
                           msps(WiiRecompZaehler::vertex_ns, l_vertex)];
      if (const unsigned w = g_dolphin_warnungen.load())
        links.text = [links.text stringByAppendingFormat:@"\n Dolphin warnings %u", w];
    }
    else
    {
      // Threads nach Last
      double gesamt = 0;
      std::vector<std::pair<double, std::string>> last_liste;
      for (const auto& [name, t] : zeit)
      {
        const double p = 100.0 * (t - l_zeit[name]) / sek;
        gesamt += p;
        last_liste.push_back({p, name});
      }
      std::sort(last_liste.rbegin(), last_liste.rend());
      NSMutableString* threads = [NSMutableString string];
      for (size_t i = 0; i < last_liste.size() && i < 8; ++i)
        if (last_liste[i].first >= 0.5)
          [threads appendFormat:@"\n  %-22s %5.1f %%", last_liste[i].second.substr(0, 22).c_str(), last_liste[i].first];

      // Speicher
      task_vm_info_data_t vm;
      mach_msg_type_number_t vm_n = TASK_VM_INFO_COUNT;
      double belegt = 0;
      if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &vm_n) == KERN_SUCCESS)
        belegt = vm.phys_footprint / 1048576.0;
      const double frei = os_proc_available_memory() / 1048576.0;

      // Auflösung
      int efb_b = 0, efb_h = 0, aus_b = 0, aus_h = 0;
      if (g_framebuffer_manager)
        efb_b = g_framebuffer_manager->GetEFBWidth(), efb_h = g_framebuffer_manager->GetEFBHeight();
      if (g_presenter)
        aus_b = g_presenter->GetBackbufferWidth(), aus_h = g_presenter->GetBackbufferHeight();

      const auto& f = g_stats.last_frame;
      const double fps = pm.GetFPS(), vps = pm.GetVPS();
      const double laufzeit = CACurrentMediaTime() - start;
      NSString* seed = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"WRSeed"] ?: @"–";
      NSString* bausatz = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"WRBausatz"] ?: @"–";

      links.text = [NSString stringWithFormat:
          @" GAME\n"
          @"  %@ (%s)\n"
          @"  Seed %@   Kit %@\n"
          @"  Running %02d:%02d:%02d\n"
          @"\n SPEED\n"
          @"  Speed           %6.1f %%\n"
          @"  95%% test: %d%%\n"
          @"  Max speed       %6.1f %%   (unlimited)\n"
          @"  Idle            %6.1f %%   (skipped)\n"
          @"  Frames/s        %6.1f\n"
          @"  VBlanks/s       %6.1f\n"
          @"  Longest frame   %6.1f ms\n"
          @"  Stutter >33 ms  %6.0f /s   total %llu\n"
          @"  Stutter >50 ms  %6.0f /s   total %llu\n"
          @"\n CPU (%ld cores)\n"
          @"  Process         %6.1f %%   (100 %% = 1 core)\n"
          @"  CPU thread      %6.1f %%\n"
          @"  Video thread    %6.1f %%%@\n"
          @"\n PRECOMPILED CODE\n"
          @"  %@\n"
          @"  Entries/s       %10.0f\n"
          @"  of these AOT    %6.1f %%\n"
          @"  Interpreter/s   %10.0f",
          SpielName(), SConfig::GetInstance().GetGameID().c_str(), seed, bausatz,
          (int)laufzeit / 3600, (int)laufzeit / 60 % 60, (int)laufzeit % 60,
          tempo, tempo95, pm.GetMaxSpeed() * 100, leer, fps, vps, bild_max / 1e6,
          prosek(WiiRecompZaehler::ruckler_33, l_r33), (unsigned long long)WiiRecompZaehler::ruckler_33.load(),
          prosek(WiiRecompZaehler::ruckler_50, l_r50), (unsigned long long)WiiRecompZaehler::ruckler_50.load(),
          (long)NSProcessInfo.processInfo.activeProcessorCount, gesamt, last("CPU thread"), last("Video thread"),
          threads,
          st.aktiv ? [NSString stringWithFormat:@"Blocks %llu of %llu (%.1f %%)", (unsigned long long)st.bloecke_aot,
                                                (unsigned long long)(st.bloecke_aot + st.bloecke_ohne),
                                                st.bloecke_aot + st.bloecke_ohne ?
                                                    100.0 * st.bloecke_aot / (st.bloecke_aot + st.bloecke_ohne) : 0.0] :
                     @"off",
          runs / sek, runs ? 100.0 * aot / runs : 0.0, (runs - aot) / sek];

      rechts.text = [NSString stringWithFormat:
          @" GRAPHICS (last frame)\n"
          @"  Draw calls      %8u\n"
          @"  Triangles       %8u\n"
          @"  Vertices        %8u\n"
          @"  Primitives      %8u\n"
          @"  Shader changes  %8u\n"
          @"  Display lists   %8u\n"
          @"  EFB read/write  %5u / %u\n"
          @"  Data stream     %6.1f MB/s   (vertex %.1f, index %.1f, uniform %.1f)\n"
          @"  Resolution      %d×%d internal, %d×%d output\n"
          @"\n GPU AND SHADERS\n"
          @"  Waiting for GPU %6.0f ms/s   (%.0f×/s)\n"
          @"  Vertex loading  %6.0f ms/s\n"
          @"  Get drawable    %6.0f ms/s   (display)\n"
          @"  Shaders built   %5.0f /s   %5.0f ms/s   total %llu\n"
          @"  Pipelines       %6.0f /s   %5.0f ms/s   total %llu\n"
          @"  Shaders active  %6u pixel, %u vertex\n"
          @"  Textures        %6u active, %u uploaded\n"
          @"\n SYSTEM\n"
          @"  Memory          %6.0f MB used, %.0f MB free\n"
          @"  Temperature     %@%@\n"
          @"  Display         %ld Hz\n"
          @"  Controller%@",
          f.num_draw_calls, f.num_triangles_drawn, f.num_vertices_loaded, f.num_prims, f.num_shader_changes,
          f.num_dlists_called, f.num_efb_peeks, f.num_efb_pokes,
          (f.bytes_vertex_streamed + f.bytes_index_streamed + f.bytes_uniform_streamed) * fps / 1048576.0,
          f.bytes_vertex_streamed * fps / 1048576.0, f.bytes_index_streamed * fps / 1048576.0,
          f.bytes_uniform_streamed * fps / 1048576.0, efb_b, efb_h, aus_b, aus_h,
          msps(WiiRecompZaehler::gpu_warten_ns, l_warten), prosek(WiiRecompZaehler::gpu_warten_anzahl, l_warten_n),
          msps(WiiRecompZaehler::vertex_ns, l_vertex), msps(WiiRecompZaehler::drawable_ns, l_drawable),
          prosek(WiiRecompZaehler::shader_anzahl, l_shader_n), msps(WiiRecompZaehler::shader_ns, l_shader),
          (unsigned long long)WiiRecompZaehler::shader_anzahl.load(),
          prosek(WiiRecompZaehler::pipeline_anzahl, l_pipe_n), msps(WiiRecompZaehler::pipeline_ns, l_pipe),
          (unsigned long long)WiiRecompZaehler::pipeline_anzahl.load(), g_stats.num_pixel_shaders_alive,
          g_stats.num_vertex_shaders_alive, g_stats.num_textures_alive, g_stats.num_textures_uploaded, belegt, frei,
          Thermik(), NSProcessInfo.processInfo.lowPowerModeEnabled ? @", low power mode on" : @"",
          (long)UIScreen.mainScreen.maximumFramesPerSecond, Controllerzeilen()];
    }
  }
  l_emu = emu, l_wall = wall, l_idle = idle, l_zeit = zeit;
  l_aot = WiiRecomp::g_aot_runs, l_runs = WiiRecomp::g_runs;
  l_warten = WiiRecompZaehler::gpu_warten_ns, l_warten_n = WiiRecompZaehler::gpu_warten_anzahl;
  l_vertex = WiiRecompZaehler::vertex_ns, l_drawable = WiiRecompZaehler::drawable_ns;
  l_shader = WiiRecompZaehler::shader_ns, l_shader_n = WiiRecompZaehler::shader_anzahl;
  l_pipe = WiiRecompZaehler::pipeline_ns, l_pipe_n = WiiRecompZaehler::pipeline_anzahl;
  l_r33 = WiiRecompZaehler::ruckler_33, l_r50 = WiiRecompZaehler::ruckler_50;
}

// Seed: mitgelieferte Pipeline-Liste (<Spiel-ID>.uidcache im Bundle) in Dolphins UID-Cache übernehmen,
// damit beim Start alle bekannten Pipelines vorkompiliert werden. Fehlende Einträge werden angehängt.
static void PipelinesZusammenfuehren()
{
  NSString* bundle = NSBundle.mainBundle.bundlePath;
  for (NSString* f in [NSFileManager.defaultManager contentsOfDirectoryAtPath:bundle error:nil])
  {
    if (![f hasSuffix:@".uidcache"])
      continue;
    constexpr size_t kopf = 8, satz = sizeof(VideoCommon::SerializedGXPipelineUid);
    std::string quelle;
    File::ReadFileToString([bundle stringByAppendingPathComponent:f].UTF8String, quelle);
    if (quelle.size() < kopf || (quelle.size() - kopf) % satz != 0)
      continue;
    const std::string ziel = File::GetUserPath(D_CACHE_IDX) + f.UTF8String;
    File::CreateFullPath(ziel);
    std::string vorhanden;
    if (!File::ReadFileToString(ziel, vorhanden) || vorhanden.size() < kopf ||
        vorhanden.compare(0, kopf, quelle, 0, kopf) != 0 || (vorhanden.size() - kopf) % satz != 0)
    {
      File::WriteStringToFile(ziel, quelle);  // kein oder anderer Cache: Liste übernehmen
      continue;
    }
    std::set<std::string> bekannt;
    for (size_t i = kopf; i < vorhanden.size(); i += satz)
      bekannt.insert(vorhanden.substr(i, satz));
    std::string neu;
    for (size_t i = kopf; i < quelle.size(); i += satz)
      if (!bekannt.contains(quelle.substr(i, satz)))
        neu += quelle.substr(i, satz);
    if (!neu.empty())
      File::WriteStringToFile(ziel, vorhanden + neu);
  }
}

// Wiimote n verbunden, solange Controller n da ist – auch für Controller, die erst im Spiel dazukommen
static void WiimotesAbgleichen()
{
  auto& system = Core::System::GetInstance();
  if (Core::GetState(system) != Core::State::Running || !system.IsWii())
    return;
  int anzahl = 0;
  for (GCController* c in GCController.controllers)
    anzahl += c.extendedGamepad ? 1 : 0;
  anzahl = std::clamp(anzahl, 1, 4);  // Wiimote 1 bleibt immer verbunden
  if (Einstellungen::Laden().steuerung == STEUERUNG_DOLPHINBAR)
    anzahl = 1;
  const Core::CPUThreadGuard guard(system);
  if (const auto bt = WiiUtils::GetBluetoothEmuDevice())
  {
    for (int i = 0; i < 4; ++i)
    {
      const auto wm = bt->AccessWiimoteByIndex(i);
      if (wm && wm->IsConnected() != (i < anzahl))
        wm->Activate(i < anzahl);
    }
  }
}

#if !TARGET_OS_TV
// Touch-Steuerung: GameCube-Controller auf dem Bildschirm. Stick links (setzt sich unter den Daumen), A/B/X/Y rechts,
// L/Z oben, R (Driften) links, Start oben in der Mitte, Steuerkreuz links. Icons halb durchsichtig; ohne Icons Kreise mit Buchstaben.
using ciface::GCController::TouchTaste;
@interface TouchSteuerung : UIView
@end
@implementation TouchSteuerung
{
  NSMutableArray<UIView*>* _tasten;  // tag = TouchTaste
  UIView* _basis;
  UIView* _knopf;
  UITouch* _stickTouch;
  CGPoint _mitte;
  NSMapTable<UITouch*, UIView*>* _belegt;
  UIImpactFeedbackGenerator* _haptik;
  CMMotionManager* _bewegung;  // gesetzt = Lenken durch Neigen statt Stick
}
static constexpr CGFloat RUHE = 0.4, GEDRUECKT = 0.85, STICK_RADIUS = 60;

- (UIView*)taste:(TouchTaste)t bild:(NSString*)bild text:(NSString*)text groesse:(CGFloat)g
{
  UIView* v;
  if (UIImage* b = TastenBild(bild, g))
    v = [[UIImageView alloc] initWithImage:b];
  else
  {
    UILabel* l = [[UILabel alloc] initWithFrame:CGRectMake(0, 0, g, g)];
    l.text = text;
    l.textAlignment = NSTextAlignmentCenter;
    l.textColor = UIColor.whiteColor;
    l.font = [UIFont systemFontOfSize:g * 0.4 weight:UIFontWeightBold];
    l.layer.borderColor = UIColor.whiteColor.CGColor;
    l.layer.borderWidth = 2;
    l.layer.cornerRadius = g / 2;
    v = l;
  }
  v.tag = t;
  v.alpha = RUHE;
  v.userInteractionEnabled = NO;
  [self addSubview:v];
  [_tasten addObject:v];
  return v;
}

- (instancetype)initWithFrame:(CGRect)frame neigen:(bool)neigen
{
  self = [super initWithFrame:frame];
  self.multipleTouchEnabled = YES;
  if (neigen)
    [self neigenStarten];
  _tasten = [NSMutableArray array];
  _belegt = [NSMapTable strongToWeakObjectsMapTable];
  _haptik = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
  using namespace ciface::GCController;
  _basis = [[UIView alloc] initWithFrame:CGRectMake(0, 0, STICK_RADIUS * 2, STICK_RADIUS * 2)];
  _basis.layer.cornerRadius = STICK_RADIUS;
  _basis.layer.borderWidth = 3;
  _basis.layer.borderColor = UIColor.whiteColor.CGColor;
  _basis.alpha = RUHE;
  _basis.userInteractionEnabled = NO;
  [self addSubview:_basis];
  if (UIImage* b = TastenBild(@"stick", 64))
    _knopf = [[UIImageView alloc] initWithImage:b];
  else
  {
    _knopf = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 56, 56)];
    _knopf.layer.cornerRadius = 28;
    _knopf.backgroundColor = UIColor.whiteColor;
  }
  _knopf.alpha = RUHE;
  _knopf.userInteractionEnabled = NO;
  [self addSubview:_knopf];
  [self taste:TOUCH_A bild:@"cross" text:@"A" groesse:76];
  [self taste:TOUCH_B bild:@"circle" text:@"B" groesse:56];
  [self taste:TOUCH_X bild:@"square" text:@"X" groesse:56];
  [self taste:TOUCH_Y bild:@"triangle" text:@"Y" groesse:56];
  [self taste:TOUCH_L bild:@"l2" text:@"L" groesse:52];
  // R = Driften: links, beim Neigen groß unter dem linken Daumen
  [self taste:TOUCH_R bild:@"r2" text:@"R" groesse:neigen ? 76 : 52];
  [self taste:TOUCH_Z bild:@"r1" text:@"Z" groesse:52];
  [self taste:TOUCH_START bild:@"options" text:@"▶︎" groesse:44];
  [self taste:TOUCH_HOCH bild:@"up" text:@"↑" groesse:42];
  [self taste:TOUCH_RUNTER bild:@"down" text:@"↓" groesse:42];
  [self taste:TOUCH_LINKS bild:@"left" text:@"←" groesse:42];
  [self taste:TOUCH_RECHTS bild:@"right" text:@"→" groesse:42];
  return self;
}

// Lenken wie ein Lenkrad: Drehung um die Achse senkrecht zum Bildschirm. Schwerkraft in Bildschirm-Richtungen
// umrechnen (Querformat links/rechts), 30° = voller Einschlag, 3° tote Zone
- (void)neigenStarten
{
  _bewegung = [CMMotionManager new];
  if (!_bewegung.deviceMotionAvailable)
  {
    _bewegung = nil;
    return;
  }
  _bewegung.deviceMotionUpdateInterval = 1.0 / 60;
  __weak TouchSteuerung* schwach = self;
  [_bewegung startDeviceMotionUpdatesToQueue:NSOperationQueue.mainQueue
                                 withHandler:^(CMDeviceMotion* m, NSError*) {
                                   if (m)
                                     [schwach neigen:m.gravity];
                                 }];
}

- (void)neigen:(CMAcceleration)g
{
  const bool links = self.window.windowScene.interfaceOrientation == UIInterfaceOrientationLandscapeLeft;
  // Querformat links: rechts = +y, unten = +x des Geräts; Querformat rechts umgekehrt
  const double rechts = links ? g.y : -g.y, unten = links ? g.x : -g.x;
  double winkel = std::atan2(rechts, unten) * 180 / M_PI;
  constexpr double tot = 3, voll = 30;
  winkel = std::abs(winkel) < tot ? 0 : winkel - std::copysign(tot, winkel);
  const float x = float(std::clamp(winkel / (voll - tot), -1.0, 1.0));
  ciface::GCController::TouchSetzen(ciface::GCController::TOUCH_STICK_X, x);
}

- (void)dealloc
{
  [_bewegung stopDeviceMotionUpdates];
}

- (UIView*)mit:(TouchTaste)t
{
  for (UIView* v in _tasten)
    if (v.tag == t)
      return v;
  return nil;
}

- (CGPoint)stickRuhe
{
  const UIEdgeInsets s = self.safeAreaInsets;
  return CGPointMake(s.left + 150, self.bounds.size.height - s.bottom - 100);
}

- (void)layoutSubviews
{
  [super layoutSubviews];
  using namespace ciface::GCController;
  const CGFloat w = self.bounds.size.width, h = self.bounds.size.height;
  const UIEdgeInsets s = self.safeAreaInsets;
  const CGPoint a = CGPointMake(w - s.right - 110, h - s.bottom - 100);
  [self mit:TOUCH_A].center = a;
  [self mit:TOUCH_B].center = CGPointMake(a.x - 78, a.y + 38);
  [self mit:TOUCH_X].center = CGPointMake(a.x + 72, a.y - 12);
  [self mit:TOUCH_Y].center = CGPointMake(a.x - 14, a.y - 76);
  [self mit:TOUCH_L].center = CGPointMake(s.left + 60, s.top + 40);
  [self mit:TOUCH_R].center = _bewegung ? CGPointMake(s.left + 130, h - s.bottom - 80) : CGPointMake(s.left + 140, s.top + 40);
  [self mit:TOUCH_Z].center = CGPointMake(w - s.right - 140, s.top + 40);
  [self mit:TOUCH_START].center = CGPointMake(w / 2, s.top + 30);
  const CGPoint kreuz = CGPointMake(s.left + 70, h / 2 - 20);
  [self mit:TOUCH_HOCH].center = CGPointMake(kreuz.x, kreuz.y - 40);
  [self mit:TOUCH_RUNTER].center = CGPointMake(kreuz.x, kreuz.y + 40);
  [self mit:TOUCH_LINKS].center = CGPointMake(kreuz.x - 40, kreuz.y);
  [self mit:TOUCH_RECHTS].center = CGPointMake(kreuz.x + 40, kreuz.y);
  if (!_stickTouch)
    _basis.center = _knopf.center = [self stickRuhe];
  _basis.hidden = _knopf.hidden = _bewegung != nil;
}

// Taste unter dem Finger (etwas großzügiger als das Icon)
- (UIView*)tasteBei:(CGPoint)p
{
  for (UIView* v in _tasten)
    if (CGRectContainsPoint(CGRectInset(v.frame, -10, -10), p))
      return v;
  return nil;
}

- (void)druecken:(UIView*)v
{
  ciface::GCController::TouchSetzen(TouchTaste(v.tag), 1.f);
  v.alpha = GEDRUECKT;
  [_haptik impactOccurred];
}

- (void)loslassen:(UIView*)v
{
  ciface::GCController::TouchSetzen(TouchTaste(v.tag), 0.f);
  v.alpha = RUHE;
}

- (void)stick:(CGPoint)p
{
  CGFloat dx = (p.x - _mitte.x) / STICK_RADIUS, dy = (p.y - _mitte.y) / STICK_RADIUS;
  const CGFloat laenge = std::hypot(dx, dy);
  if (laenge > 1)
    dx /= laenge, dy /= laenge;
  ciface::GCController::TouchSetzen(ciface::GCController::TOUCH_STICK_X, float(dx));
  ciface::GCController::TouchSetzen(ciface::GCController::TOUCH_STICK_Y, float(-dy));
  _knopf.center = CGPointMake(_mitte.x + dx * STICK_RADIUS, _mitte.y + dy * STICK_RADIUS);
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event
{
  for (UITouch* t in touches)
  {
    const CGPoint p = [t locationInView:self];
    if (UIView* v = [self tasteBei:p])
    {
      [_belegt setObject:v forKey:t];
      [self druecken:v];
    }
    else if (!_bewegung && !_stickTouch && p.x < self.bounds.size.width / 2)
    {
      _stickTouch = t;
      _mitte = p;
      _basis.center = p;
      _basis.alpha = _knopf.alpha = GEDRUECKT;
      [self stick:p];
    }
  }
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event
{
  for (UITouch* t in touches)
  {
    const CGPoint p = [t locationInView:self];
    if (t == _stickTouch)
    {
      [self stick:p];
      continue;
    }
    // Finger rutscht auf eine andere Taste (z. B. von A nach B)
    UIView* alt = [_belegt objectForKey:t];
    UIView* neu = [self tasteBei:p];
    if (alt == neu)
      continue;
    if (alt)
      [self loslassen:alt];
    if (neu)
    {
      [_belegt setObject:neu forKey:t];
      [self druecken:neu];
    }
    else
      [_belegt removeObjectForKey:t];
  }
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event
{
  for (UITouch* t in touches)
  {
    if (t == _stickTouch)
    {
      _stickTouch = nil;
      ciface::GCController::TouchSetzen(ciface::GCController::TOUCH_STICK_X, 0.f);
      ciface::GCController::TouchSetzen(ciface::GCController::TOUCH_STICK_Y, 0.f);
      _basis.center = _knopf.center = [self stickRuhe];
      _basis.alpha = _knopf.alpha = RUHE;
    }
    else if (UIView* v = [_belegt objectForKey:t])
    {
      [self loslassen:v];
      [_belegt removeObjectForKey:t];
    }
  }
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event
{
  [self touchesEnded:touches withEvent:event];
}
@end
#endif

@interface SpielController : GCEventViewController
@end

@implementation SpielController
{
  CADisplayLink* _link;
  bool _gestartet;
  UILabel* _leistung;
  StartBild* _start;
  NSTimer* _warten;
  NSTimer* _pad;
}

#if !TARGET_OS_TV
- (BOOL)prefersPointerLocked
{
  return YES;
}
#endif

- (void)loadView
{
  MetalView* v = [[MetalView alloc] initWithFrame:UIScreen.mainScreen.bounds];
  v.backgroundColor = UIColor.blackColor;
  v.contentScaleFactor = UIScreen.mainScreen.nativeScale;
  self.view = v;
}

- (void)viewDidAppear:(BOOL)animated
{
  [super viewDidAppear:animated];
  if (_gestartet || _start || self.presentedViewController)
    return;
  _start = [[StartBild alloc] initWithFrame:self.view.bounds];
  [self.view addSubview:_start];
#if !TARGET_OS_TV
  // iPhone/iPad: Antippen öffnet die Einstellungen (wie A auf dem Controller)
  [_start addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(startbildAngetippt)]];
#endif
  CGRect ziel = _start.balken.frame;
  ziel.size.width = 0;
  [UIView animateWithDuration:3.0 delay:0 options:UIViewAnimationOptionCurveLinear
                   animations:^{ self->_start.balken.frame = ziel; } completion:nil];
  __weak SpielController* schwach = self;
  _warten = [NSTimer scheduledTimerWithTimeInterval:3.0 repeats:NO block:^(NSTimer*) {
    [schwach startbildSchliessen:NO];
  }];
  // A auf einem Gamepad (zusätzlich zur Select-Taste der Fernbedienung)
  _pad = [NSTimer scheduledTimerWithTimeInterval:0.05 repeats:YES block:^(NSTimer*) {
    for (GCController* g in GCController.controllers)
      if (g.extendedGamepad.buttonA.pressed || g.microGamepad.buttonA.pressed)
        [schwach startbildSchliessen:YES];
  }];
}

- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event
{
  for (UIPress* p in presses)
  {
    if (_start && (p.type == UIPressTypeSelect || p.type == UIPressTypePlayPause))
    {
      [self startbildSchliessen:YES];
      return;
    }
  }
  [super pressesBegan:presses withEvent:event];
}

- (void)startbildAngetippt
{
  [self startbildSchliessen:YES];
}

- (void)startbildSchliessen:(BOOL)einstellungen
{
  if (!_start)
    return;
  [_warten invalidate];
  [_pad invalidate];
  [_start removeFromSuperview];
  _start = nil;
  if (!einstellungen)
  {
    [self spielStarten];
    return;
  }
  EinstellungenController* e = [EinstellungenController new];
  __weak SpielController* schwach = self;
  e.fertig = ^{ [schwach spielStarten]; };
  UINavigationController* nav = [[UINavigationController alloc] initWithRootViewController:e];
  [self presentViewController:nav animated:YES completion:nil];
}

- (void)spielStarten
{
  if (_gestartet)
    return;
  _gestartet = true;
  self.controllerUserInteractionEnabled = NO;
  const Einstellungen einst = Einstellungen::Laden();

  CAMetalLayer* layer = (CAMetalLayer*)self.view.layer;
  layer.drawableSize = CGSizeMake(self.view.bounds.size.width * self.view.contentScaleFactor,
                                  self.view.bounds.size.height * self.view.contentScaleFactor);

  // Benutzerordner: tvOS erlaubt nur Caches dauerhaft-ähnlich (kann vom System geleert werden)
  NSString* caches =
      NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES).firstObject;
  const std::string user_dir = std::string(caches.UTF8String) + "/Dolphin";
  // Spiel: zuerst Documents (einmalig per AFC aufgespielt), sonst im Bundle
  NSString* spiel = SpielPfad();

  WindowSystemInfo wsi;
  wsi.type = WindowSystemType::MacOS;  // Metal-Backend: CAMetalLayer als Zeichenfläche
  wsi.render_surface = (__bridge void*)layer;
  wsi.render_surface_scale = self.view.contentScaleFactor;

  const bool touch = !TARGET_OS_TV && einst.eingabe == 1 && einst.steuerung == STEUERUNG_GC;
  SchreibeBelegung(user_dir, einst.steuerung, touch);
#if !TARGET_OS_TV
  if (touch)
  {
    TouchSteuerung* t = [[TouchSteuerung alloc] initWithFrame:self.view.bounds neigen:einst.lenkung == 1];
    t.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [self.view addSubview:t];
    if (_leistung)
      [self.view bringSubviewToFront:_leistung];
  }
#endif
  MiisWiederherstellen();
  Common::RegisterMsgAlertHandler(DolphinMeldung);
  WiimoteReal::NetzBrueckeSetzen(einst.steuerung == STEUERUNG_ECHT ? std::string(einst.bruecke.UTF8String) : "");
  UICommon::SetUserDirectory(user_dir);
  UICommon::Init();
  // Grundeinstellungen für WiiRecomp auf tvOS
  Config::SetBase(Config::MAIN_CPU_CORE, PowerPC::CPUCore::CachedInterpreter);
  Config::SetBase(Config::MAIN_CPU_THREAD, true);
  Config::SetBase(Config::MAIN_GFX_BACKEND, std::string("Metal"));
  Config::SetBase(Config::MAIN_FASTMEM, false);
  Config::SetBase(Config::MAIN_FASTMEM_ARENA, false);
  // Spieler n = n-ter Controller: GameCube-Steuerung belegt alle vier GameCube-Anschlüsse, die
  // Wiimote-Steuerungen keinen (sonst steuert Controller 1 zugleich Wiimote 1 und GameCube-Pad 1)
  for (int i = 0; i < 4; ++i)
    Config::SetBase(Config::GetInfoForSIDevice(i), einst.steuerung == STEUERUNG_GC ?
                                                       SerialInterface::SIDEVICE_GC_CONTROLLER :
                                                       SerialInterface::SIDEVICE_NONE);
  Config::SetBase(Config::GFX_EFB_SCALE, int(einst.aufloesung));
  Config::SetBase(Config::GFX_ASPECT_RATIO,
                  einst.seiten == 1 ? AspectMode::ForceWide : einst.seiten == 2 ? AspectMode::ForceStandard : AspectMode::Auto);
  Config::SetBase(Config::GFX_SHOW_FPS, einst.fps);
  // gespeicherte Shader vor Spielbeginn laden (weniger Ruckler); Ubershader sind dem Apple TV zu schwer
  Config::SetBase(Config::GFX_WAIT_FOR_SHADERS_BEFORE_STARTING, true);
  [UIApplication sharedApplication].idleTimerDisabled = YES;
  UICommon::InitControllers(wsi);

  if (!spiel)
  {
    NSLog(@"WeeComp: Spiel fehlt im Bundle");
    return;
  }
  setenv("WIIRECOMP_AOT", einst.aot ? "1" : "0", 1);
  // Seed: Umgebungsvariablen für die Laufzeit (z. B. WIIRECOMP_THP, WIIRECOMP_STILLSTAND)
  NSDictionary* umgebung = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"WRUmgebung"];
  if ([umgebung isKindOfClass:NSDictionary.class])
    for (NSString* k in umgebung)
      if ([k hasPrefix:@"WIIRECOMP_"] && [umgebung[k] isKindOfClass:NSString.class])
        setenv(k.UTF8String, [umgebung[k] UTF8String], 1);
  PipelinesZusammenfuehren();
  auto boot = BootParameters::GenerateFromFile(std::string(spiel.UTF8String));
  if (!BootManager::BootCore(Core::System::GetInstance(), std::move(boot), wsi))
  {
    NSLog(@"WiiRecomp: Start fehlgeschlagen");
    return;
  }
  if (einst.steuerung == STEUERUNG_NUNCHUK || einst.steuerung == STEUERUNG_SEITLICH)
  {
    // nach dem Start und bei jedem Verbinden/Trennen eines Controllers (Dolphin übernimmt ihn kurz danach)
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ WiimotesAbgleichen(); });
    for (NSNotificationName n in @[GCControllerDidConnectNotification, GCControllerDidDisconnectNotification])
      [NSNotificationCenter.defaultCenter addObserverForName:n object:nil queue:NSOperationQueue.mainQueue
                                                 usingBlock:^(NSNotification*) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(),
                       ^{ WiimotesAbgleichen(); });
      }];
  }

  // Testlauf: Documents/start.sav nach dem Start laden
  NSString* docs =
      NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
  NSString* stand = [docs stringByAppendingPathComponent:@"start.sav"];
  if ([[NSFileManager defaultManager] fileExistsAtPath:stand])
  {
    const std::string pfad = stand.UTF8String;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
      NSLog(@"WiiRecomp: lade Spielstand %s", pfad.c_str());
      Core::QueueHostJob([pfad](Core::System& system) { State::LoadAs(system, pfad); });
    });
  }
  // Leistungsanzeige: kurz (4 Zeilen) oder ausführlich (zwei Spalten mit allen Messwerten), jede Sekunde neu
  if (einst.leistung)
  {
    const bool voll = einst.leistung >= 2;
    UIFont* schrift = [UIFont monospacedDigitSystemFontOfSize:voll ? 20 : 28 weight:UIFontWeightSemibold];
    auto spalte = [&](CGRect r) {
      UILabel* l = [[UILabel alloc] initWithFrame:r];
      l.numberOfLines = 0;
      l.font = schrift;
      l.textColor = UIColor.whiteColor;
      l.backgroundColor = [UIColor colorWithWhite:0 alpha:voll ? 0.62 : 0.55];
      l.layer.cornerRadius = 12;
      l.clipsToBounds = YES;
      [self.view addSubview:l];
      return l;
    };
    UILabel* links = spalte(voll ? CGRectMake(40, 30, 900, 1020) : CGRectMake(60, 40, 1100, 190));
    UILabel* rechts = voll ? spalte(CGRectMake(980, 30, 900, 1020)) : nil;
    _leistung = links;
    const double start = CACurrentMediaTime();
    [NSTimer scheduledTimerWithTimeInterval:1.0 repeats:YES block:^(NSTimer*) {
      LeistungAktualisieren(links, rechts, start);
    }];
  }

  _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick)];
  [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)tick
{
  Core::HostDispatchJobs(Core::System::GetInstance());
}
@end

// ---------------------------------------------------------------------------------------------
// tvOS 27: Fenster über den Szenen-Lebenszyklus (ohne UIScene beendet UIKit die App beim Start)
@interface SzenenDelegate : UIResponder <UIWindowSceneDelegate>
@property(strong, nonatomic) UIWindow* window;
@end

@implementation SzenenDelegate
- (void)scene:(UIScene*)scene
    willConnectToSession:(UISceneSession*)session
                 options:(UISceneConnectionOptions*)options
{
  if (![scene isKindOfClass:[UIWindowScene class]])
    return;
  self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
  self.window.rootViewController = [SpielController new];
  [self.window makeKeyAndVisible];
}
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation AppDelegate
- (BOOL)application:(UIApplication*)application
    didFinishLaunchingWithOptions:(NSDictionary*)launchOptions
{
  return YES;
}

- (UISceneConfiguration*)application:(UIApplication*)application
    configurationForConnectingSceneSession:(UISceneSession*)session
                                   options:(UISceneConnectionOptions*)options
{
  UISceneConfiguration* c = [[UISceneConfiguration alloc] initWithName:@"Standard" sessionRole:session.role];
  c.delegateClass = [SzenenDelegate class];
  return c;
}
@end

int main(int argc, char* argv[])
{
  @autoreleasepool
  {
    return UIApplicationMain(argc, argv, nil, NSStringFromClass([AppDelegate class]));
  }
}
