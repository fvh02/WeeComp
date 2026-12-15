// WiiRecomp: Layout-Animationen einzelner Elemente anhalten (siehe Stillstand.cpp)
#pragma once

namespace Core
{
class CPUThreadGuard;
class System;
}  // namespace Core

namespace WiiRecomp::Stillstand
{
void HLE_PaneAnimate(const Core::CPUThreadGuard& guard);
// WIIRECOMP_STILLSTAND=<Adresse von nw4r::lyt::Pane::Animate>:<Name>,<Name>,...
// WIIRECOMP_STILLSTAND_LOG=1 listet die Namen aller animierten Elemente
void Patch(Core::System& system);
}  // namespace WiiRecomp::Stillstand
