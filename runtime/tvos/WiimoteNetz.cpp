// Echte Wiimotes über eine Bluetooth-Brücke im Netz, siehe WiimoteNetz.h
#include "Core/WiiRecomp/tvos/WiimoteNetz.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <mutex>
#include <sstream>

#include "Common/Logging/Log.h"

namespace WiimoteReal
{
namespace
{
std::mutex s_host_mutex;
std::string s_host;

std::string Host()
{
  std::lock_guard lk(s_host_mutex);
  return s_host;
}

// UDP-Socket, verbunden mit host:port. -1 wenn der Name nicht auflösbar ist.
int Verbinden(const std::string& host, int port)
{
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  addrinfo* res = nullptr;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res)
    return -1;
  int s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (s >= 0 && connect(s, res->ai_addr, res->ai_addrlen) != 0)
  {
    close(s);
    s = -1;
  }
  freeaddrinfo(res);
  return s;
}

// Wartet bis zu ms Millisekunden auf ein Paket
int Empfangen(int s, char* buf, size_t len, int ms)
{
  pollfd p{.fd = s, .events = POLLIN};
  if (poll(&p, 1, ms) <= 0)
    return -1;
  return int(recv(s, buf, len, 0));
}

bool IstNachricht(const u8* buf, int len, const char* text)
{
  const size_t n = strlen(text);
  return len == int(n) && memcmp(buf, text, n) == 0;
}
}  // namespace

void NetzBrueckeSetzen(const std::string& host)
{
  std::lock_guard lk(s_host_mutex);
  s_host = host;
}

WiimoteNetz::WiimoteNetz(std::string host, int platz) : m_host(std::move(host)), m_platz(platz)
{
  if (pipe(m_wecker) != 0)
    m_wecker[0] = m_wecker[1] = -1;
  for (int fd : m_wecker)
    if (fd >= 0)
      fcntl(fd, F_SETFL, O_NONBLOCK);
}

WiimoteNetz::~WiimoteNetz()
{
  Shutdown();
  for (int fd : m_wecker)
    if (fd >= 0)
      close(fd);
}

std::string WiimoteNetz::GetId() const
{
  return "netz:" + m_host + ":" + std::to_string(m_platz);
}

bool WiimoteNetz::ConnectInternal()
{
  if (IsConnected())
    return true;
  m_sock = Verbinden(m_host, NETZ_PLATZPORT + m_platz);
  if (m_sock < 0)
    return false;
  char antwort[16];
  for (int versuch = 0; versuch < 3; ++versuch)
  {
    send(m_sock, "WBAN", 4, 0);
    const int n = Empfangen(m_sock, antwort, sizeof(antwort), 300);
    if (n == 4 && memcmp(antwort, "WBJA", 4) == 0)
    {
      m_verbunden = true;
      NOTICE_LOG_FMT(WIIMOTE, "Wiimote über Brücke {} verbunden", GetId());
      return true;
    }
  }
  close(m_sock);
  m_sock = -1;
  return false;
}

void WiimoteNetz::DisconnectInternal()
{
  if (m_sock >= 0)
  {
    send(m_sock, "WBAB", 4, 0);
    close(m_sock);
    m_sock = -1;
  }
  m_verbunden = false;
}

bool WiimoteNetz::IsConnected() const
{
  return m_verbunden;
}

void WiimoteNetz::IOWakeup()
{
  const u8 x = 1;
  if (m_wecker[1] >= 0)
    write(m_wecker[1], &x, 1);
}

int WiimoteNetz::IORead(u8* buf)
{
  pollfd p[2]{{.fd = m_wecker[0], .events = POLLIN}, {.fd = m_sock, .events = POLLIN}};
  while (poll(p, 2, -1) < 0)
  {
    if (errno != EINTR)
      return 0;
  }
  if (p[0].revents)
  {
    u8 leer[16];
    while (read(m_wecker[0], leer, sizeof(leer)) > 0)
    {
    }
    return -1;
  }
  const int n = int(recv(m_sock, buf, MAX_PAYLOAD, 0));
  if (n <= 0 || IstNachricht(buf, n, "WBWEG"))
  {
    m_verbunden = false;
    return 0;
  }
  if (IstNachricht(buf, n, "WBJA"))
    return -1;
  return n;
}

int WiimoteNetz::IOWrite(u8 const* buf, size_t len)
{
  const int n = int(send(m_sock, buf, len, 0));
  return n < 0 ? 0 : n;
}

WiimoteScannerNetz::~WiimoteScannerNetz()
{
  if (m_sock >= 0)
    close(m_sock);
}

// Fragt die Brücke nach belegten Plätzen und meldet neue Wiimotes. Läuft etwa zweimal pro Sekunde
// auf dem Suchthread von Dolphin.
WiimoteScannerBackend::FindResults WiimoteScannerNetz::FindAttachedWiimotes()
{
  FindResults ergebnis;
  const std::string host = Host();
  if (host.empty())
    return ergebnis;

  // Name nur alle 10 s neu auflösen (mDNS kann dauern)
  static std::string aufgeloest;
  static auto zuletzt = std::chrono::steady_clock::time_point{};
  const auto jetzt = std::chrono::steady_clock::now();
  if (m_sock < 0 || aufgeloest != host || jetzt - zuletzt > std::chrono::seconds(10))
  {
    if (m_sock >= 0)
      close(m_sock);
    m_sock = Verbinden(host, NETZ_STEUERPORT);
    aufgeloest = host;
    zuletzt = jetzt;
    if (m_sock < 0)
      return ergebnis;
  }

  send(m_sock, "WBHALLO", 7, 0);
  char buf[128];
  const int n = Empfangen(m_sock, buf, sizeof(buf) - 1, 200);
  if (n < 7 || memcmp(buf, "WBLISTE", 7) != 0)
    return ergebnis;
  buf[n] = 0;

  std::istringstream liste(buf + 7);
  int platz;
  while (liste >> platz)
  {
    if (platz < 0 || platz > 3)
      continue;
    auto w = std::make_unique<WiimoteNetz>(host, platz);
    if (IsNewWiimote(w->GetId()))
      ergebnis.wii_remotes.push_back(std::move(w));
  }
  return ergebnis;
}
}  // namespace WiimoteReal
