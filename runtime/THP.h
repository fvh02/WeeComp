// WiiRecomp: THPVideoDecode nativ (siehe THP.cpp)
#pragma once

namespace Core
{
class CPUThreadGuard;
class System;
}  // namespace Core

namespace WiiRecomp::THP
{
void HLE_VideoDecode(const Core::CPUThreadGuard& guard);
void HLE_VideoDecodeCheck(const Core::CPUThreadGuard& guard);
// Sucht THPVideoDecode im Speicher und hängt den Ersatz ein (WIIRECOMP_THP=0 aus, =pruef vergleichen, =stand Standbild)
void Patch(Core::System& system);
}  // namespace WiiRecomp::THP
