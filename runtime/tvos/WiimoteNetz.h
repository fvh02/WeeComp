// Echte Wiimotes über eine Bluetooth-Brücke im Netz (werkzeuge/wiibruecke).
// Die Brücke koppelt die Wiimote per Bluetooth und reicht die HID-Berichte des Interrupt-Kanals
// unverändert per UDP weiter, so wie IOLinux sie direkt vom L2CAP-Socket liest.
//
// Protokoll (UDP):
//   Steuerport 47100:   App → "WBHALLO"          Brücke → "WBLISTE 0 2"  (belegte Plätze)
//   Platz n, 47110 + n: App → "WBAN"             Brücke → "WBJA"         (Ziel für Berichte setzen)
//                       App → "WBAB"                                      (abmelden)
//                       Brücke → "WBWEG"                                  (Wiimote getrennt)
//                       sonst: rohe Berichte (0xA1 … von der Wiimote, 0xA2 … zur Wiimote)
#pragma once

#include <atomic>
#include <string>

#include "Core/HW/WiimoteReal/WiimoteReal.h"

namespace WiimoteReal
{
constexpr int NETZ_STEUERPORT = 47100;
constexpr int NETZ_PLATZPORT = 47110;

// Rechnername oder Adresse der Brücke, z. B. "wiibruecke.local"
void NetzBrueckeSetzen(const std::string& host);

class WiimoteNetz final : public Wiimote
{
public:
  WiimoteNetz(std::string host, int platz);
  ~WiimoteNetz() override;

  std::string GetId() const override;

protected:
  bool ConnectInternal() override;
  void DisconnectInternal() override;
  bool IsConnected() const override;
  void IOWakeup() override;
  int IORead(u8* buf) override;
  int IOWrite(u8 const* buf, size_t len) override;

private:
  const std::string m_host;
  const int m_platz;
  int m_sock{-1};
  int m_wecker[2]{-1, -1};
  std::atomic<bool> m_verbunden{false};
};

class WiimoteScannerNetz final : public WiimoteScannerBackend
{
public:
  WiimoteScannerNetz() = default;
  ~WiimoteScannerNetz() override;

  FindResults FindAttachedWiimotes() override;
  void Update() override {}
  void RequestStopSearching() override {}

private:
  int m_sock{-1};
};
}  // namespace WiimoteReal
