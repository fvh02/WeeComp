// WiiRecomp: nw4r::lyt::Pane::Animate für ausgewählte Elemente überspringen (samt Kindern), z. B.
// animierte Hintergrundstreifen. Alle anderen laufen weiter: der Haken führt den ersten Befehl
// (stwu r1,-0x20(r1)) selbst aus und springt hinter ihn.
#include "Core/WiiRecomp/Stillstand.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include "Common/CommonTypes.h"
#include "Core/Core.h"
#include "Core/HLE/HLE.h"
#include "Core/HW/Memmap.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"

namespace WiiRecomp::Stillstand
{
namespace
{
constexpr u32 kNameOffset = 0xBC;  // Pane::mName[17]
u32 s_addr = 0;
s32 s_stwu = 0;  // Verschiebung aus dem ersten Befehl
std::set<std::string> s_namen;
bool s_log = false;
std::set<std::string> s_gesehen;

std::string Name(Memory::MemoryManager& memory, u32 pane)
{
  const u8* p = memory.GetPointerForRange(pane + kNameOffset, 17);
  if (!p)
    return {};
  return std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 16));
}
}  // namespace

void HLE_PaneAnimate(const Core::CPUThreadGuard& guard)
{
  auto& system = guard.GetSystem();
  auto& ppc = system.GetPPCState();
  auto& memory = system.GetMemory();
  const u32 pane = ppc.gpr[3];
  if (s_log || !s_namen.empty())
  {
    const std::string name = Name(memory, pane);
    if (s_log && s_gesehen.insert(name).second)
      std::fprintf(stderr, "Stillstand: Element \"%s\"\n", name.c_str());
    if (s_namen.count(name))
    {
      ppc.npc = LR(ppc);
      return;
    }
  }
  // stwu r1, d(r1)
  const u32 sp = ppc.gpr[1];
  memory.Write_U32(sp, sp + u32(s_stwu));
  ppc.gpr[1] = sp + u32(s_stwu);
  ppc.npc = s_addr + 4;
}

void Patch(Core::System& system)
{
  const char* env = std::getenv("WIIRECOMP_STILLSTAND");
  s_log = std::getenv("WIIRECOMP_STILLSTAND_LOG") != nullptr;
  if (!env || !*env)
    return;
  const std::string s(env);
  const size_t doppel = s.find(':');
  s_addr = u32(std::strtoul(s.substr(0, doppel).c_str(), nullptr, 16));
  s_namen.clear();
  if (doppel != std::string::npos)
  {
    for (size_t a = doppel + 1; a <= s.size();)
    {
      size_t e = s.find(',', a);
      if (e == std::string::npos)
        e = s.size();
      if (e > a)
        s_namen.insert(s.substr(a, e - a));
      a = e + 1;
    }
  }
  auto& memory = system.GetMemory();
  const u32 first = memory.Read_U32(s_addr);
  // nur einhängen, wenn der Funktionsanfang wie erwartet stwu r1,-x(r1) ist
  if ((first & 0xFFFF0000u) != 0x94210000u)
  {
    std::fprintf(stderr, "Stillstand: %08x ist kein Funktionsanfang (%08x)\n", s_addr, first);
    return;
  }
  s_stwu = s16(first & 0xFFFF);
  HLE::Patch(system, s_addr, "PaneAnimate");
  std::fprintf(stderr, "Stillstand: %08x, %zu Elemente\n", s_addr, s_namen.size());
}
}  // namespace WiiRecomp::Stillstand
